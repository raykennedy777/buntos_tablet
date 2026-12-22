# App issues

## Ardia ignores touch

- **State:** open. The user has a keyboard and mouse for now.
- **Seen:** no tap works in Ardia's setup. A mouse works.
- **Cause:** Ardia's Linux window code (gpui) reads only the pointer and the
  keyboard. Checked in the source of v0.2.53-nightly.5.
- **Options:** (1) a compositor change that sends touch as mouse events to apps
  without touch support; (2) Firefox as the default browser. The user has not
  chosen.

## T3 Code refuses to link the tablet

- **State:** solved on 2026-12-22. The Mac is linked with full access.
- **Seen:** "plain http, which would send the link's credentials unencrypted", for
  the Wi-Fi address and for the Tailscale number `100.x`.
- **Cause:** over plain `http`, T3 Code accepts only the same machine, a name that
  ends in `.ts.net`, or a Tailscale IPv6 address (`isTailnetHost` in its source).
- **Use:** `http://xiaoxin-pad.<tailnet>.ts.net:3773`. `tailscale status --json`
  shows the full name.
