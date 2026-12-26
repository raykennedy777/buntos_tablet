# Not tested on this tablet

- **Sound:** a wired headset. Speakers, microphone and Bluetooth headphones work.
- **Bluetooth keyboard and mouse.**
- **Button of the pen.** It reports over Bluetooth, not at the touch driver (paired 2026-12-27). The device `Lenovo Tab Pen Plus Consumer Control` sends the scan codes `c0600`, `c0601` and `c0603`, most probably one press, two presses and hold (from the order of the test, not checked one by one). Linux gives all three as `KEY_UNKNOWN`, so they do nothing. A hwdb file can give each one a key. Bluetooth also gives the charge of the pen.
- **A picture of the rear camera.** It gives frames at 30 fps since kernel `-13`; nobody has judged a picture. The focus motor has no driver.
- **Deep sleep for more than 8 hours.**
- **MicroSD slot and vibration motor:** not in the device tree.
- **`buntos-bootconf init`** (automatic fallback to an older system).

## Security: the tablet runs the `dev` start-up image

- **State (2026-12-26):** open, and it stays so for now (user's decision). The kernel command line has `buntos.usbdebug=1`, `buntos.usbshell=1` and `buntos.telnet=1`.
- **Effect:** whoever connects a computer to the USB port gets a root shell without a password, also while the screen is locked. A charger that only gives power gets nothing.
- **Over the network:** SSH takes keys only.
- **Way out, small:** `systemctl mask --now buntos-usb-shell buntos-usb-sshd`. Cost: no rescue over USB if the desktop does not start. `telnet` listens only in the start-up phase and only on the USB network, when the start-up image finds no system.
- **Way out, complete:** the release image (`boot-release.img`, [build.md](../build.md), "Start-up images"). It was never started on this tablet, only in QEMU.
- **Limit of both:** the bootloader is unlocked, so a person with the tablet in hand and time can start another system. **The disk is not encrypted** (checked on 2026-12-26), so the files can be read then.
