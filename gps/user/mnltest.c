// SPDX-License-Identifier: GPL-2.0-only
/*
 * Standalone harness to drive MediaTek's libmnl.so against /dev/gpsdl0
 * without Android services (no binder, HIDL, sensors, or RIL).
 *
 * Purpose:
 *   1. Have libmnl.so run MVCD DSP RAM firmware download over /dev/gpsdl0
 *      (proving full bidirectional DMA + DSP_RAMCODE_READY).
 *   2. Capture NMEA ($GPGGA/$GPRMC/$GPGSV/$GNGSV) and MNL debug output
 *      to verify whether the TB375FC receives GNSS satellite signals.
 *
 * Usage (inside staged bionic root):
 *   /system/bin/mnltest [seconds]        (default: 20, 0 = dry-run dlopen only)
 */
#include "bionic.h"

#define LIBMNL_PATH	"/vendor/lib64/mt6897/libmnl.so"
#define GPS_DEV_L1	"/dev/gpsdl0"

/* Struct sizes verified against stock MT6897 libmnl.so & mnld */
#define MNL_INIT_CFG_SIZE	112	/* 0x70 */
#define MNL_DRIVER_CFG_SIZE	1092	/* 0x444 */
#define MNL_SYS_FUNCS_SLOTS	24	/* 0xc0 bytes */

struct mnl_sys_funcs {
	void *fn[MNL_SYS_FUNCS_SLOTS];
};

typedef int (*fn_sys_reg_t)(struct mnl_sys_funcs *);
typedef int (*fn_mnl_run_t)(const void *init_cfg, const void *driver_cfg);
typedef int (*fn_mnl_stop_t)(void);
typedef int (*fn_set_dbg_t)(int type);
typedef int (*fn_set_ofl_t)(int mode);
typedef int (*fn_xml_param_t)(const char *path);

static fn_mnl_run_t p_mnl_run;
static fn_mnl_stop_t p_mnl_stop;

static uint8_t g_init_cfg[MNL_INIT_CFG_SIZE];
static uint8_t g_driver_cfg[MNL_DRIVER_CFG_SIZE];

static volatile int g_secs;
static volatile int g_nmea_count;
static volatile int g_sentence_count;
static volatile int g_gsv_count;
static volatile int g_dbg_count;
static volatile int g_log_lines;

static void outf(const char *fmt, ...)
{
	char buf[768];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n > 0) {
		if ((size_t)n >= sizeof(buf))
			n = sizeof(buf) - 1;
		write(1, buf, (size_t)n);
	}
}

static void put_u8(uint8_t *base, size_t off, uint8_t v)
{
	base[off] = v;
}

static void put_u16(uint8_t *base, size_t off, uint16_t v)
{
	base[off + 0] = (uint8_t)(v & 0xff);
	base[off + 1] = (uint8_t)((v >> 8) & 0xff);
}

static void put_u32(uint8_t *base, size_t off, uint32_t v)
{
	base[off + 0] = (uint8_t)(v & 0xff);
	base[off + 1] = (uint8_t)((v >> 8) & 0xff);
	base[off + 2] = (uint8_t)((v >> 16) & 0xff);
	base[off + 3] = (uint8_t)((v >> 24) & 0xff);
}

static void put_str(uint8_t *base, size_t off, size_t maxlen, const char *s)
{
	size_t n = strlen(s);

	if (n >= maxlen)
		n = maxlen - 1;
	memcpy(base + off, s, n);
	base[off + n] = '\0';
}

/* Callbacks registered via mtk_gps_sys_function_register() */
static int cb_stub_zero(void)
{
	return 0;
}

static int cb_gps_mnl_status(int type)
{
	outf("[MNL_CB] status type=%d\n", type);
	return 0;
}

static int str_has(const char *s, const char *sub)
{
	size_t i, j;

	for (i = 0; s[i]; i++) {
		for (j = 0; sub[j] && s[i + j] == sub[j]; j++)
			;
		if (!sub[j])
			return 1;
	}
	return 0;
}

static void one_line(const char *line)
{
	if (line[0] == '$') {
		g_sentence_count++;
		if (str_has(line, "GSV"))
			g_gsv_count++;
		outf("[NMEA t=%d] %s\n", g_secs, line);
		return;
	}

	g_log_lines++;
	if (g_log_lines <= 200 ||
	    str_has(line, "BotUrV2") || str_has(line, "DSP") ||
	    str_has(line, "MVCD") || str_has(line, "ChipID") ||
	    str_has(line, "RAM") || str_has(line, "fail") ||
	    str_has(line, "error") || str_has(line, "Error"))
		outf("[MNL] %s\n", line);
}

/* One buffer can hold a whole epoch: GGA, GSA, GSV and more, one per line */
static int cb_nmea_to_app(const char *buf, uint32_t len)
{
	char tmp[256];
	uint32_t i, n = 0;

	if (!buf || !len)
		return 0;

	g_nmea_count++;
	for (i = 0; i < len && buf[i]; i++) {
		if (buf[i] != '\r' && buf[i] != '\n') {
			if (n < sizeof(tmp) - 1)
				tmp[n++] = buf[i];
			continue;
		}
		tmp[n] = '\0';
		if (n)
			one_line(tmp);
		n = 0;
	}
	tmp[n] = '\0';
	if (n)
		one_line(tmp);
	return 0;
}

static int cb_nmea_to_mnld(const char *buf, uint32_t len)
{
	char tmp[256];
	uint32_t n;

	if (!buf || !len)
		return 0;

	n = len < sizeof(tmp) - 1 ? len : sizeof(tmp) - 1;
	memcpy(tmp, buf, n);
	tmp[n] = '\0';
	while (n > 0 && (tmp[n - 1] == '\r' || tmp[n - 1] == '\n'))
		tmp[--n] = '\0';

	outf("[MNLD] %s\n", tmp);
	return 0;
}

static int cb_dbg_log(const char *buf, uint32_t len)
{
	char tmp[256];
	uint32_t n;

	if (!buf || !len)
		return 0;

	g_dbg_count++;
	/* Print first 120 debug lines and any BotUrV2/MVCD/error lines */
	n = len < sizeof(tmp) - 1 ? len : sizeof(tmp) - 1;
	memcpy(tmp, buf, n);
	tmp[n] = '\0';
	while (n > 0 && (tmp[n - 1] == '\r' || tmp[n - 1] == '\n'))
		tmp[--n] = '\0';

	if (g_dbg_count <= 120)
		outf("[DBG#%d] %s\n", g_dbg_count, tmp);
	return 0;
}

static void build_configs(int fd_l1, int fd_l5)
{
	memset(g_init_cfg, 0, sizeof(g_init_cfg));
	memset(g_driver_cfg, 0, sizeof(g_driver_cfg));

	/*
	 * MTK_GPS_INIT_CFG (112 bytes), matching stock MT6897 mnld values:
	 *   +0x00: if_type = 1 (char/UART)
	 *   +0x10: pps_duty = 100
	 *   +0x13: u1ClockType = 0xFE (CO-TMS)
	 *   +0x14: hw_Clock_Drift = 2000
	 *   +0x18: hw_Clock_Freq = 52000000 (52 MHz)
	 *   +0x1c: if_link_spd = 115200
	 *   +0x20: u4FixInterval = 1000 ms
	 *   +0x24: Int_LNA_Config = 0
	 *   +0x28: u4LinkSpd = 921600
	 *   +0x38: GNSSOPMode = 6 (GP+GL+GA+BD)
	 *   +0x4c: 1
	 *   +0x5b: 5
	 *   +0x68: MNL_init_mode = 0 (AP mode, not offload)
	 */
	put_u32(g_init_cfg, 0x00, 1);
	put_u16(g_init_cfg, 0x10, 100);
	put_u8(g_init_cfg,  0x13, 0xfe);
	put_u16(g_init_cfg, 0x14, 2000);
	put_u32(g_init_cfg, 0x18, 52000000U);
	put_u32(g_init_cfg, 0x1c, 115200U);
	put_u32(g_init_cfg, 0x20, 1000U);
	put_u8(g_init_cfg,  0x24, 0);
	put_u32(g_init_cfg, 0x28, 921600U);
	put_u32(g_init_cfg, 0x38, 6U);
	put_u32(g_init_cfg, 0x4c, 1U);
	put_u8(g_init_cfg,  0x5b, 5);
	put_u32(g_init_cfg, 0x68, 0U);

	/*
	 * MTK_GPS_DRIVER_CFG (1092 bytes), matching stock MT6897 mnld layout:
	 *   +0x10:  gps_dsp_fd (already opened /dev/gpsdl0 by mnld)
	 *   +0x14:  gps_dsp_l5_fd (/dev/gpsdl1 or -1 when L1Only=1)
	 *   +0x28:  hal version string
	 *   +0x46:  mnld version string
	 *   +0xd4:  nv_file_name
	 *   +0xf2:  ofl nv_file_name
	 *   +0x110: dbg_file_dir
	 *   +0x190: l5_port (empty when L1Only=1)
	 *   +0x1ae: aux/bee port ("none")
	 *   +0x1cc: nmea_port ("UseCallback")
	 *   +0x1ea: dsp_port ("/dev/gpsdl0")
	 *   +0x208: storage_dir
	 *   +0x406: mnl_cfg_dir ("/vendor/etc/")
	 *   +0x424: mnl_cfg_data_dir ("/data/vendor/gps/")
	 */
	put_u32(g_driver_cfg, 0x10, (uint32_t)fd_l1);
	put_u32(g_driver_cfg, 0x14, (uint32_t)fd_l5);
	put_u32(g_driver_cfg, 0xc8, 1U); /* enable MNL debug prints */
	put_str(g_driver_cfg, 0x28,  30, "1.0");
	put_str(g_driver_cfg, 0x46,  30, "MTK_MNLD_14_1.00");
	put_str(g_driver_cfg, 0xd4,  30, "/data/vendor/gps/mtkgps.dat");
	put_str(g_driver_cfg, 0xf2,  30, "/data/vendor/gps/mtkgps_ofl.dat");
	put_str(g_driver_cfg, 0x110, 128, "/data/vendor/gps/");
	put_str(g_driver_cfg, 0x190, 30, "");
	put_str(g_driver_cfg, 0x1ae, 30, "none");
	put_str(g_driver_cfg, 0x1cc, 30, "UseCallback");
	put_str(g_driver_cfg, 0x1ea, 30, GPS_DEV_L1);
	put_str(g_driver_cfg, 0x208, 30, "/data/vendor/gps/");
	put_str(g_driver_cfg, 0x406, 30, "/vendor/etc/");
	put_str(g_driver_cfg, 0x424, 30, "/data/vendor/gps/");
}

int main(int argc, char **argv)
{
	int secs = 20;
	void *h;
	fn_sys_reg_t p_sys_reg;
	fn_set_dbg_t p_set_dbg;
	fn_set_ofl_t p_set_ofl;
	fn_xml_param_t p_xml;
	struct mnl_sys_funcs funcs;
	int i, ret, fd_l1 = -1, clk_flag, pfreq;

	if (argc >= 2)
		secs = atoi(argv[1]);

	mkdir("/data", 0755);
	mkdir("/data/vendor", 0755);
	mkdir("/data/vendor/gps", 0755);

	outf("[MNLTEST] dlopen %s (secs=%d)\n", LIBMNL_PATH, secs);
	h = dlopen(LIBMNL_PATH, RTLD_NOW);
	if (!h) {
		outf("[MNLTEST] dlopen failed: %s\n", dlerror() ? dlerror() : "unknown");
		return 1;
	}

	p_sys_reg = (fn_sys_reg_t)dlsym(h, "mtk_gps_sys_function_register");
	p_mnl_run = (fn_mnl_run_t)dlsym(h, "mtk_gps_mnl_run");
	p_mnl_stop = (fn_mnl_stop_t)dlsym(h, "mtk_gps_mnl_stop");
	p_set_dbg = (fn_set_dbg_t)dlsym(h, "mtk_gps_set_debug_type");
	p_set_ofl = (fn_set_ofl_t)dlsym(h, "mtk_gps_set_ofl_mode");
	p_xml = (fn_xml_param_t)dlsym(h, "mtk_gps_get_MNL_Config_XML_param");

	outf("[MNLTEST] syms: reg=%p run=%p stop=%p dbg=%p ofl=%p xml=%p\n",
	     (void *)p_sys_reg, (void *)p_mnl_run, (void *)p_mnl_stop,
	     (void *)p_set_dbg, (void *)p_set_ofl, (void *)p_xml);
	if (!p_sys_reg || !p_mnl_run || !p_mnl_stop) {
		outf("[MNLTEST] missing required libmnl symbols\n");
		return 2;
	}

	memset(&funcs, 0, sizeof(funcs));
	for (i = 0; i < MNL_SYS_FUNCS_SLOTS; i++)
		funcs.fn[i] = (void *)cb_stub_zero;
	funcs.fn[0] = (void *)cb_gps_mnl_status;
	funcs.fn[1] = (void *)cb_nmea_to_app;
	funcs.fn[2] = (void *)cb_nmea_to_mnld;
	funcs.fn[12] = (void *)cb_dbg_log; /* +0x60 */

	ret = p_sys_reg(&funcs);
	outf("[MNLTEST] mtk_gps_sys_function_register -> %d\n", ret);
	if (ret != 0)
		return 3;

	if (p_set_dbg)
		p_set_dbg(1);
	if (p_set_ofl) {
		p_set_ofl(0);
		outf("[MNLTEST] mtk_gps_set_ofl_mode(0) done\n");
	}

	if (secs <= 0) {
		build_configs(-1, -1);
		outf("[MNLTEST] dry-run ok (secs=0, not opening %s)\n", GPS_DEV_L1);
		return 0;
	}

	fd_l1 = open(GPS_DEV_L1, O_RDWR);
	if (fd_l1 < 0) {
		outf("[MNLTEST] open(%s) failed: %d\n", GPS_DEV_L1, fd_l1);
		return 4;
	}
	clk_flag = ioctl(fd_l1, 11, 0);
	pfreq = ioctl(fd_l1, 30, 0);
	outf("[MNLTEST] opened %s fd=%d clk_flag=0x%x pfreq=%d\n",
	     GPS_DEV_L1, fd_l1, clk_flag, pfreq);

	build_configs(fd_l1, -1);

	outf("[MNLTEST] calling mtk_gps_mnl_run()...\n");
	ret = p_mnl_run(g_init_cfg, g_driver_cfg);
	outf("[MNLTEST] mtk_gps_mnl_run() returned %d (18=success)\n", ret);

	if (ret == 18) {
		for (i = 1; i <= secs; i++) {
			sleep(1);
			g_secs = i;
			/* The driver powers GPS off before a system sleep */
			if (ioctl(fd_l1, 13, 0) < 0) {
				outf("[MNLTEST] t=%ds the driver ended the link\n", i);
				break;
			}
			if (i % 5 == 0)
				outf("[MNLTEST] t=%ds sentences=%d gsv=%d mnl_logs=%d dbg=%d\n",
				     i, g_sentence_count, g_gsv_count, g_log_lines, g_dbg_count);
		}
	}

	outf("[MNLTEST] stopping (sentences=%d gsv=%d mnl_logs=%d dbg=%d run_ret=%d)\n",
	     g_sentence_count, g_gsv_count, g_log_lines, g_dbg_count, ret);
	p_mnl_stop();
	sleep(1);
	close(fd_l1);
	outf("[MNLTEST] closed %s and exited cleanly\n", GPS_DEV_L1);
	_exit(0);
}

#if !__STDC_HOSTED__
struct structors {
	void (**preinit)(void), (**init)(void), (**fini)(void);
	size_t n[3];
};
void __libc_init(void *, void (*)(void), int (*)(int, char **),
		 const struct structors *) __attribute__((noreturn));

__attribute__((used, noreturn)) static void start(void *raw)
{
	static const struct structors none;

	__libc_init(raw, 0, main, &none);
}
asm(".globl _start\n_start: mov x29, #0\nmov x30, #0\nmov x0, sp\nb start\n");
#endif
