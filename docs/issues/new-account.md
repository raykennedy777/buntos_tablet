# A new account

What the first user has and a new account did not get, with a decision for each point. Checked on 2027-01-01 with empty
home folders. The rule: a value that belongs to everyone has a place in the system or a default in the source. A home
folder gets a file only where a program has no other place.

- **State:** **installed** on 2027-01-01 at 09:46, after a yes from the user. In use since the login at 12:54. Patch 0013 (the workspace dots hide for everybody) is installed and in use since 13:43; the user: "perfect, working as expected".
- **Patches** in `patches/to-apply/`: "Helium and Chromium start with the window buttons", "automatic brightness is on for a new account", "start values that suit a new account", "a new account has three workspaces", "the automatic workspace dots stay for 3 seconds", "the workspaces are in the menu bar only while they are in use" (0013).
- **Install and undo:** `scripts/all-accounts/install.sh` (root), see [tablet-state.md](../tablet-state.md).

## For everyone

| Point | Before, in a new account | Now |
|---|---|---|
| Coloured window buttons, GTK 3 and 4 | Good: the session script writes both `gtk.css` files | As before |
| Buttons of T3 Code | Good (`GTK_MODULES` in the session script) | As before |
| Buttons of Foot | The coloured ones are the built-in default of `buntos-foot` | As before |
| Buttons of Helium and Chromium | Grey: "Use GTK" is off in a new profile | `/usr/libexec/buntos/browser-buttons` turns it on one time at the login. A look that the person chose stays |
| Buttons of Firefox | Firefox draws its own, grey, for the first user too | Style sheet `tb375fc-window-buttons.css` next to Firefox, loaded by `tb375fc-location.cfg` |
| Screen off, sleep on battery | Never | After 2 and 5 minutes (`comp/src/idle.rs`). "Never" that a person chose stays |
| Automatic brightness | Off | On. The session script writes the switch one time, only while `~/.config/buntos` does not exist |
| Swipes with three fingers | Switch apps, Apps, minimize | Workspaces, overview, drop-down terminal |
| Drop-down terminal ("Agent Terminal") | Starts `claude` in `~/Projects` | A plain shell in the home folder |
| Workspaces | One | Three, shown as dots, but only while another one than the first is in use, see below |
| Files stays loaded | The timer was for all, its `files-ready.service` only in one home folder | `/etc/systemd/user/files-ready.service` and `/usr/local/share/dbus-1/services/` |
| 60 Hz in the power mode "saver" | Only the first user | `/usr/local/bin/saver-rate` and its user service, not for the login screen |
| Videos open in mpv, in hardware | Only the first user | `/etc/mpv/mpv.conf`, `/etc/xdg/mimeapps.list` |
| Helium decodes video in hardware | Only the first user | `/usr/local/share/applications/helium.desktop` with the graphics device |
| Camera in apps | Fails for a standard account: no access to `/dev/dma_heap/system` | The udev rule has `uaccess`, as `source` has since d3189034. No device groups |

## Private choice, stays with the person

Apps in the Dock (Firefox stays there and stays the default browser: it comes with the system), speed of mouse and
trackpad, the Back key as Escape, keys for screenshots and workspaces, layout of the Control Center, volume, languages
and input methods (the setup asks), tools in the `PATH`, cloud folders, the access of AI agents.

## Not changed, with the reason

- **Hardware video, graphics, sound:** the person at the screen has access without device groups. Do not add groups.
- **Power menu by a long press** fails for a standard account: `power_key_report` belongs to the group `input`. Known cost of "no groups".
- **Early start of the user manager** at boot: a speed gain for one account, it costs memory for each more.
- **`~/.config/gtk-4.0/chromium.css`** of the first user: not needed since the packages have patch `0016`.
- **Login keyring:** belongs to the work in [fingerprint-first.md](../research/fingerprint-first.md).

## Workspaces that a beginner does not notice

The user wants one workspace to begin with, because new people lose their apps on another one, but the feature on for
those who know it.

- **Rule:** the menu bar shows the dots when another workspace than the first is shown, or when a window is on one that is not shown. This is the same for everybody (the user, 2027-01-01). So one accidental swipe shows an empty desktop **and** the dots: a click on the first one goes back, and so does a click on the app in the Dock.
- **Back on the first one** the dots stay for 3 seconds (the user, 2027-01-01), so that the person sees the bright dot move there. `COOLDOWN` in `shell/src/workspaces.rs`.
- **A minimized window** counts for no workspace: it comes back on the one that is shown.
- **Where:** `workspaces_in_use` in `comp/src/workspaces.rs`, D-Bus `GetWorkspacesInUse` and `WorkspacesInUseChanged`, GSettings `menu-bar-workspaces` (`dots`, the default, or `numbers`: only the look) and `menu-bar-workspaces-always` (off): "Always Show in Menu Bar" in Settings › Desktop & Dock.
- **Trap of the first version (installed 09:46):** "Dots" also meant "always", and a saved number of workspaces counted as use. The first user had both from 2026-12-27, so the dots never went away for them. Look and time are two settings since patch 0013.
- **The overview** shows its row of workspaces from two on, also for a new account: the person asked for that view, and it teaches that there are more. The Window menu has "Move to Workspace n" for the same reason.
- **All or nothing** (the user, 2027-01-01): once the dots show, there is one for each workspace, also for an empty one. Three is the number for a new account.

## Limits

- **Automatic brightness, accounts from before:** an account that has `~/.config/buntos` and the switch off stays off. Nothing tells whether the person turned it off or never saw it.
- **Existing accounts that never chose** their swipes, times or workspaces get the new values with the next login. The first user chose theirs, but not the command of the terminal: so `claude` and `~/Projects` are saved as their choice since the install.
- **Helium** must not run at the moment of the login, or the next login does it.
- **An update of Helium** can change its starter: run `install.sh system` again.

## Tested

- All tests on the installed state, together with the window gestures: 481 of `bunt-comp`, 197 of `bunt-shell`, 116 of `bunt-settings`, 6 of `browser-buttons`, `tools/package/test.sh` on `up105b` (104).
- Real programs with an empty home on a `sway` without a screen: Files, Text Editor, T3 Code, Helium and Firefox show the coloured buttons. Helium, Firefox and Files again with the installed files.
- The real shell with a stand-in for the compositor (`~/buntos-build/new-user/shellrig/run.sh`): no dots at first, all dots after a swipe or with a window elsewhere, none after the way back.
- Patch 0013: the same shell with `dots` and 3 workspaces saved, as the first user has them: no dots at first, all after a swipe, still there 2 s after the way back, gone at 3.5 s. Numbers do the same. The switch keeps both. Tests: 201 of `bunt-shell`, 117 of `bunt-settings`, 482 of `bunt-comp`.
- **Trap:** the tests of `bunt-settings` hang now and then (1 of 6 runs): `a_point_is_chosen_by_what_it_undoes` and `a_replaced_accounts_file_is_seen_once_each_time` wait for each other if they start at the same moment. Run them again.
- The session script with an empty home: the switch of the automatic brightness is written one time, and "off" stays off.
- `install.sh system` two times and `undo-system` in a copy of the present files: all files are as before.
- **Not tested:** the buttons of Firefox with a real pointer and in a background window; the first login of a new account on the real screen.

## Branch `up105b` (the installed desktop)

The session script and its helper are in `greeter/data/root/usr/libexec/buntos/` there, not in `image/mkosi.extra/`, and
`tools/package/files.list` needs the line `buntos-desktop /usr/libexec/buntos/browser-buttons`. A ready branch is on the
tablet: `~/buntos-build/new-user/up`, `hide-105`. It has all that is installed, also the two screen fixes (0158, 0159) and the
new login screen. The Mac branch `job/screen-buffers-105` lacks that line of `files.list`: take `hide-105`, or add it.
Patch 0010 was made on `up105b`: on `tablet`, all patches apply with `git am -3`.
