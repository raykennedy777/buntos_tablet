# Spotlight launcher (Fuzzel)

Binds `⌘+Space` (`Super+Space`) to [Fuzzel](https://codeberg.org/dnkl/fuzzel)
while keeping the Dock button wired to `bunt-shell`'s touch-friendly app drawer.

`bunt-spotlight` reads BuntOS's `org.gnome.desktop.interface color-scheme`
setting on each open and picks `light.ini` or `dark.ini` (colors from upstream
`theme/tokens.css`), and toggles Fuzzel closed if pressed again while open.

## Setup on the tablet

1. Simulate and install `fuzzel` (Debian `forky`):
   ```sh
   sudo apt-get -s install fuzzel
   sudo apt-get install fuzzel
   ```
2. Install the script, themes, and `comp.toml` entry:
   ```sh
   sudo spotlight/install.sh install
   ```
   You can test the look right away from a terminal before rebuilding the
   compositor by running `bunt-spotlight`.
3. Apply `patches/to-apply/0009-comp-allow-an-external-command-for-the-launcher-shor.patch`
   to `bunt-comp`, rebuild it (`docs/build.md`), and install it with
   `sudo speed/install.sh comp <bunt-comp>`.
4. Log out and back in (note: closes open apps) so `bunt-comp` picks up both
   the new binary and `/etc/buntos/comp.toml`.

## Customise or undo

- Override colors per theme without touching `/usr/local` by creating
  `~/.config/fuzzel/light.ini` or `~/.config/fuzzel/dark.ini`.
- Remove everything: `sudo spotlight/install.sh undo`, then log out and back in.
  If `bunt-spotlight` is removed before `comp.toml` is edited, `bunt-comp`
  automatically falls back to `bunt-shell`'s app drawer.
