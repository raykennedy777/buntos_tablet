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

## T3 Code refuses to link the tablet

- **State:** solved on 2026-12-22. The Mac is linked with full access.
- **Seen:** "plain http, which would send the link's credentials unencrypted", for
  the Wi-Fi address and for the Tailscale number `100.x`.
- **Cause:** over plain `http`, T3 Code accepts only the same machine, a name that
  ends in `.ts.net`, or a Tailscale IPv6 address (`isTailnetHost` in its source).
- **Use:** `http://xiaoxin-pad.<tailnet>.ts.net:3773`. `tailscale status --json`
  shows the full name.
