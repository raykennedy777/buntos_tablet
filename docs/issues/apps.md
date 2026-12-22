# App issues

## Ardia ignores touch

- **State:** open. The user has a keyboard and mouse for now.
- **Seen:** no tap works in Ardia's setup. A mouse works.
- **Cause:** Ardia's Linux window code (gpui) reads only the pointer and the
  keyboard. Checked in the source of v0.2.53-nightly.5.
- **Options:** (1) a compositor change that sends touch as mouse events to apps
  without touch support; (2) Firefox as the default browser. The user has not
  chosen.
