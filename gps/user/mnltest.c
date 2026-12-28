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
#include "mnl.h"

static fn_mnl_run_t p_mnl_run;
static fn_mnl_stop_t p_mnl_stop;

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
		build_configs(-1, -1, 1);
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

	build_configs(fd_l1, -1, 1);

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
