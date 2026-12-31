# A new account

What the first user has and a new account did not get, with a decision for each point. Checked on 2027-01-01 with empty
home folders. The rule: a value that belongs to everyone has a place in the system or a default in the source. A home
folder gets a file only where a program has no other place.

- **State:** **installed** on 2027-01-01 at 09:46, after a yes from the user. The programs count from the next login. Left: a look at the real screen after it.
- **Patches** in `patches/to-apply/`: "Helium and Chromium start with the window buttons", "automatic brightness is on for a new account", "start values that suit a new account", "a new account has three workspaces", "the automatic workspace dots stay for 3 seconds".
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
| Workspaces | One | Three, but the menu bar shows nothing until another one than the first is in use, see below |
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

- **Rule:** the menu bar shows the dots when another workspace than the first is shown, when a window is on one that is not shown, or when the person chose the number in Settings. So one accidental swipe shows an empty desktop **and** the dots: a click on the first one goes back, and so does a click on the app in the Dock.
- **Back on the first one** the dots stay for 3 seconds (the user, 2027-01-01), so that the person sees the bright dot move there. `COOLDOWN` in `shell/src/workspaces.rs`.
- **A minimized window** counts for no workspace: it comes back on the one that is shown.
- **Where:** `workspaces_in_use` in `comp/src/workspaces.rs`, D-Bus `GetWorkspacesInUse` and `WorkspacesInUseChanged`, the look `automatic` ("When in Use") of the GSettings key `menu-bar-workspaces`. "Dots" shows them always.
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
- The session script with an empty home: the switch of the automatic brightness is written one time, and "off" stays off.
- `install.sh system` two times and `undo-system` in a copy of the present files: all files are as before.
- **Not tested:** the buttons of Firefox with a real pointer and in a background window; the compositor part on the screen.

## Branch `up105b` (the installed desktop)

The session script and its helper are in `greeter/data/root/usr/libexec/buntos/` there, not in `image/mkosi.extra/`, and
`tools/package/files.list` needs the line `buntos-desktop /usr/libexec/buntos/browser-buttons`. A ready branch is on the
tablet: `~/buntos-build/new-user/up`, `new-user-up105b`.
