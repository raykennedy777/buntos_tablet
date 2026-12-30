# Which keyboard could replace the on-screen keyboard?

**State (2026-12-28):** parked by the user after the research. Nothing is installed or changed. When it goes on, start with a trial of **Stevia** ([steps](#steps-of-the-trial)). **cosmic-osk** is the one to watch. Pull requests 5 and 6 repair the present keyboard and stay open until then.

**Wish of the user:** a mature project, no own keyboard to maintain. The user types English (US) only: `fcitx5` has just `keyboard-us`.

## What the present keyboard is

`bunt-keyboard` comes from upstream buntOS, so upstream maintains it, and we carry only our repairs. The keyboard, the shell part and the compositor part are about 7900 lines. It also sits
**inside** the lock screen and the login screen (`keyboard/src/embed.rs`). A program of its own cannot draw above a locked session here, so these two keep it at first.

## Candidates

Versions are those of Debian forky. "Demands" is read from the binary or the source.

| | State | For | Against | Demands |
|---|---|---|---|---|
| **Stevia** (`phosh-osk-stevia` 0.59.0) | Default of Phosh, a release every one to two months | Word completion and correction, accents, emoji, terminal layout with Ctrl and Alt, move the cursor with the space bar, about 60 layouts | Made for phones: wide keys on a tablet. GTK 3 | `input-method-v2`, `virtual-keyboard-v1`, layer shell, `ext-data-control`, `wlr-foreign-toplevel`, `zphoc_device_state_v1` |
| **cosmic-osk** (1.12.0, not in Debian) | System76, first release in September 2026 | Rust, for a compositor on Smithay like ours. Looks like a PC keyboard: sticky Ctrl/Alt, function row and number pad as options, docked or floating, also on the lock screen | Four months old. No word completion or emoji found in its source. A large build (libcosmic) | An EI server in the compositor with a private D-Bus interface, `cosmic-session-lock-layer-v1` |
| **Squeekboard** (1.43.1) | Phosh replaced it with Stevia. No new upstream version in Debian since November 2024 | Runs in a wlroots session as it is | No completion, stretched phone layout | `input-method-v2`, `virtual-keyboard-v1`, layer shell |
| **plasma-keyboard** (6.7.4) | KDE, active | Good for KDE | 184 new packages. Made for KWin: `input-method-v1` and `fake-input` | Not offered by `bunt-comp` |
| **wvkbd** (0.15) | Small and stable | One small program | No completion, does not come up by itself, only its phone layout is in the package | `virtual-keyboard-v1`, layer shell |

Not looked at in depth: Onboard (made for X11 first), Fcitx 5 Osk (its README says: tested only on KWin), Maliit (no keyboard package in forky). GNOME's keyboard is a part of GNOME Shell.

## Facts for a trial of Stevia

- **It does not start here as it is.** It ends after 5 s with "Failed to find all Wayland globals". Seen in a headless sway, which lacks only `zphoc_device_state_v1`. All eight protocols in
  `pos_wayland_has_wl_protcols` (`src/pos-wayland.c`) are a must.
- `bunt-comp` lacks `zphoc_device_state_v1`, and gives the window list only to the shell. Stevia uses them only to see a hardware keyboard and to stay away from some apps. So a small patch of
  Stevia that makes the two optional is enough for a trial, without a new compositor.
- **Only one input method at a time** (Smithay gives a second one `unavailable`). `input-method` in `/etc/buntos/comp.toml` names the program, now `fcitx5`. Stevia in its place means no Korean, Chinese or Japanese through
  `fcitx5`. Way back: the old line and a new login.
- Still to do after a good trial: turn the present keyboard off in the shell, show Stevia only in touch mode and after a tap (`comp/src/osk.rs` knows both), make room for it above the Dock, and check T3 Code, Helium and Foot.
- Stevia as unpacked packages with its libraries, its source and that of cosmic-osk: `~/buntos-build/osk-research`.

## Steps of the trial

Not started. Each step can end it.

1. Look again at both candidates: a newer Stevia, and completion, emoji or a Debian package for cosmic-osk.
2. Patch Stevia so that `zphoc_device_state_v1` and the window list are optional, and build it.
3. Show it in a hidden session at the size of the tablet. The user judges the look and the width of the keys from a picture.
4. With a yes from the user: Stevia in place of `fcitx5` in `comp.toml`, the present keyboard off, and a new login. Undo: the old line and a new login.
5. If it is good, do the work that is left (above). Pull requests 5 and 6 are closed since 2026-12-30, their patches stay readable there. The lock and login screens still use the present keyboard then, so decide first if its repairs are worth it there.

## Sources

[Phosh moves to Stevia](https://postmarketos.org/edge/2025/06/03/switch-to-p-o-s/), [Stevia in Debian](https://tracker.debian.org/pkg/phosh-osk-stevia), [cosmic-osk](https://github.com/pop-os/cosmic-osk),
[COSMIC 1.9](https://www.phoronix.com/news/COSMIC-Epoch-1.9-Released), [Plasma Keyboard](https://invent.kde.org/plasma/plasma-keyboard)
