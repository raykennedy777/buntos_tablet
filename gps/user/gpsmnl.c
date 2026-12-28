// SPDX-License-Identifier: GPL-2.0-only
/*
 * The receiver of the location service: runs MediaTek's libmnl.so on /dev/gpsdl0 and writes its NMEA to stdout.
 * It has power from the start of this program to its end. gps/service/tb375fc-gps starts and ends it.
 *
 * It ends when stdin closes, so also when the service dies. It never writes a position anywhere else.
 * Exit status: 0 stdin closed, 10 the driver ended the link (before a system sleep), 11 the device does not open,
 * 12 libmnl.so does not load, 13 it does not start. "gpsmnl check" loads libmnl.so without the device.
 */
#include "bionic.h"
#include "mnl.h"

enum { E_LINK = 10, E_OPEN, E_LIB, E_RUN };

static int cb_none(void)
{
	return 0;
}

static int cb_nmea(const char *buf, uint32_t len)
{
	size_t done = 0, n = 0;

	while (buf && n < len && buf[n])
		n++;
	while (done < n) {
		ssize_t w = write(1, buf + done, n - done);

		if (w <= 0)
			break;
		done += (size_t)w;
	}
	return 0;
}

int main(int argc, char **argv)
{
	static struct mnl_sys_funcs funcs;
	struct pollfd in = { .fd = 0, .events = POLLIN };
	fn_sys_reg_t sys_reg;
	fn_mnl_run_t run;
	fn_mnl_stop_t stop;
	fn_set_dbg_t set_dbg;
	fn_set_ofl_t set_ofl;
	int i, fd, ret = 0;
	void *lib;

	(void)argv;
	lib = dlopen(LIBMNL_PATH, RTLD_NOW);
	if (!lib)
		_exit(E_LIB);
	sys_reg = (fn_sys_reg_t)dlsym(lib, "mtk_gps_sys_function_register");
	run = (fn_mnl_run_t)dlsym(lib, "mtk_gps_mnl_run");
	stop = (fn_mnl_stop_t)dlsym(lib, "mtk_gps_mnl_stop");
	set_dbg = (fn_set_dbg_t)dlsym(lib, "mtk_gps_set_debug_type");
	set_ofl = (fn_set_ofl_t)dlsym(lib, "mtk_gps_set_ofl_mode");
	if (!sys_reg || !run || !stop)
		_exit(E_LIB);

	for (i = 0; i < MNL_SYS_FUNCS_SLOTS; i++)
		funcs.fn[i] = (void *)cb_none;
	funcs.fn[1] = (void *)cb_nmea;
	if (sys_reg(&funcs))
		_exit(E_LIB);
	if (set_dbg)
		set_dbg(0);
	if (set_ofl)
		set_ofl(0);
	if (argc > 1)
		_exit(0);

	fd = open(GPS_DEV_L1, O_RDWR);
	if (fd < 0)
		_exit(E_OPEN);
	ioctl(fd, 11, 0);	/* clock flag and frequency, as the stock daemon asks for them */
	ioctl(fd, 30, 0);
	build_configs(fd, -1, 0);
	if (run(g_init_cfg, g_driver_cfg) != 18)
		_exit(E_RUN);

	/* Nothing is ever sent to stdin: any event is its end */
	while (poll(&in, 1, 1000) == 0) {
		if (ioctl(fd, 13, 0) < 0) {
			ret = E_LINK;
			break;
		}
	}
	stop();		/* writes the satellite data for the next start */
	sleep(1);
	close(fd);
	_exit(ret);
}
