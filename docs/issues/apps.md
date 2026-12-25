# App issues

## Ardia ignores touch

- **State:** closed on 2026-12-22. Helium replaces Ardia.
- **Cause:** Ardia's Linux window code (gpui) reads only the pointer and the
  keyboard. Checked in the source of v0.2.53-nightly.5.
- **Helium 0.23.4.1:** reports 10 touch points, and draws pages with the Mali
  GPU. No person has confirmed a tap yet.

## T3 Code does not stay open when it is started over SSH

- **Cause:** `systemd-run --user gio launch …` ends the app when `gio` exits.
- **Use:** `systemd-run --user --unit=t3code-desktop "/opt/T3 Code (Nightly)/t3code"`.

## `sudo` fails in T3 Code after an update

- **Seen:** `The "no new privileges" flag is set`, in each thread, also with the right password.
- **Cause:** the updater starts the new T3 Code from inside the old one, with this flag. All
  programs that T3 Code starts inherit it. Check: `grep NoNewPrivs /proc/self/status` gives 1.
- **Use:** quit T3 Code completely and open it from the Dock. Confirmed on 2026-12-23.

## T3 Code refuses to link the tablet

- **State:** solved on 2026-12-22. The Mac is linked with full access.
- **Seen:** "plain http, which would send the link's credentials unencrypted", for
  the Wi-Fi address and for the Tailscale number `100.x`.
- **Cause:** over plain `http`, T3 Code accepts only the same machine, a name that
  ends in `.ts.net`, or a Tailscale IPv6 address (`isTailnetHost` in its source).
- **Use:** `http://xiaoxin-pad.<tailnet>.ts.net:3773`. `tailscale status --json`
  shows the full name.

## Browser trade-offs

- **Firefox (Debian package):** currently the best option for video on battery.
  Uses `buntos-tb375fc-vaapi` via system `libavcodec63` for hardware VP9 decode
  (set `media.av1.enabled = false` in `about:config` so YouTube serves VP9).
  WebRender on `panthor` is predictable on Wayland; JS is slower on heavy SPAs.
- **State (2026-12-25):** Firefox is the default browser. Debian's `chromium` 156 and Helium 0.23.4.1 are installed, both with hardware video. Helium gets its updates from its own apt source since 2026-12-25.
- **Helium (`helium-bin`):** faster V8/JS, 10-point touch, Mali GPU
  rendering, and 120 Hz via `wp_presentation`. Hardware video:
  [kernel.md](kernel.md#video-decode-in-chromium-and-helium).
- **Other options worth checking:**
  - **GNOME Web / Epiphany (WebKitGTK):** native GTK4, good touch gestures,
    lower RAM, and GStreamer may talk to the kernel V4L2 decoder directly; weak
    extension support and slower on heavy web apps.
  - **Zen Browser (Gecko):** compact vertical-tab UI suited to 12.7", same
    WebRender engine, though ARM64 VA-API via system `libavcodec63` needs
    verification.
