# Fingerprint reader of the TB375FC

State, limits and open problems: [`docs/issues/fingerprint.md`](../docs/issues/fingerprint.md).

```
login / lock screen ─ socket ─ fpd ─ fphal ─ stock Goodix HAL ─ gf_tee.ko, isee-ffa.ko ─ secure world ─ sensor
```

| Path | Content |
|---|---|
| `kernel/hw` | Live device tree overlay and the 3.0 V supply. Ours. |
| `kernel/ffa` | `arm_ffa` of Linux 7.2.12, built as modules |
| `kernel/isee` | TEE driver from [MT6895-isee](https://github.com/rubens-mt6895-mainline/MT6895-isee), with the port from [tb375fc-deepin25-port](https://github.com/Hewuliu/tb375fc-deepin25-port) |
| `kernel/gf` | Sensor driver from [Lenovo's kernel modules](https://github.com/lenovo-mt8792-devs/android_kernel_lenovo_mt8792-modules), without the display hooks |
| `user/fphal.c` | Runs the stock HAL; commands on stdin, events on stdout |
| `user/shim.c` | Gives the Android programs what Android would: properties, log, a silent binder |
| `user/gkhat.c` | Gets the token from the stock Gatekeeper that a new finger needs |
| [`keyring/`](keyring/README.md) | A finger at the login screen also opens the login keyring. Its own tests and installer; `install.sh` leaves it out |
| `host/fpd` | The service. Its head lists the requests and who can make them |
| `host/setup`, `host/teei` | Load the modules, fill the chroot, start the TEE daemon. After two failed boots, `setup` stops trying |
| `host/greetd.pam` | One finger match on the login screen counts as one password |
| `runtime/make.sh` | Collects the stock files from slot A |

Load order: `ffa-core`, `ffa-module`, `tb375fc_fp_hw`, `isee-ffa`, `gf_tee`.

## Build and install

```bash
fingerprint/runtime/make.sh                # first time only
fingerprint/build.sh
python3 fingerprint/test-fpd.py; python3 fingerprint/test-fpd.py admin
sudo fingerprint/install.sh ~/buntos-build/teeiroot
```

`install.sh` and `runtime/make.sh` were rewritten after the first install. The output of
`make.sh` was compared with the working files; `install.sh` has not run in this form.

Restart the tablet, then `sudo tb375fc-fp enroll`. `tb375fc-fp` alone shows the
other commands. For the log of the HAL, set `FPD_DEBUG=1` in the service.
