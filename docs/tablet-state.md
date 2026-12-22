# Changes made to the tablet

BuntOS starts from slot B, with the dev start-up image and kernel
`7.2.12-tb375fc-1`. Slot A is Android 16; its data is erased and it has not been
started since the install.

| Change | Undo |
|---|---|
| `/etc/modprobe.d/zz-gpu-full-speed.conf`: `soft_max_mhz=0` removes the 542 MHz GPU limit | Delete the file, restart |
| `/etc/ssh/sshd_config.d/10-keys-only.conf`: key login only | Delete the file, restart `ssh` |
| `/etc/systemd/system/buntos-usb-sshd.service.d/10-port.conf`: USB SSH on port 2222 | Delete the file, `systemctl daemon-reload`, restart the service |
| Temporary install key in root's `authorized_keys` | Remove the line; ends root access through the Legion |
| Mac key in `/home/ray/.ssh/authorized_keys` | Remove the line |
| `systemd-timesyncd` 262-1 (clock sync) | `apt remove` |
| Dropbox in `~/.dropbox-dist`, user service `dropbox.service`, CLI `~/.local/bin/dropbox` | Disable the service, delete the files |
| `ardia` nightly, `wordcraft`, `deckcraft`, `gridcraft`, `mesa-vulkan-drivers`, `fonts-liberation`, `xdg-utils` | `apt remove` |
| Default browser `ardia.desktop` in `~/.config/mimeapps.list` | Edit the file |

Not done: `buntos-bootconf init`; tests of sound, Bluetooth and the pen; change
to the release start-up image.

The original partitions are in `~/xiaoxin-tablet-system-backup` on the Mac. That
folder holds private device data and stays out of this repo.
