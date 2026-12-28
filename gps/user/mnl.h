/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * What mnltest (the test) and gpsmnl (the receiver of the location service) share: the interface of MediaTek's libmnl.so,
 * its configuration, and the start code. Include it once, after bionic.h.
 */
#ifndef _GPS_USER_MNL_H
#define _GPS_USER_MNL_H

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

static uint8_t g_init_cfg[MNL_INIT_CFG_SIZE];
static uint8_t g_driver_cfg[MNL_DRIVER_CFG_SIZE];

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

static void build_configs(int fd_l1, int fd_l5, int debug)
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
	put_u32(g_driver_cfg, 0xc8, debug); /* MNL debug prints */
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

#if !__STDC_HOSTED__
int main(int argc, char **argv);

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

#endif /* _GPS_USER_MNL_H */
