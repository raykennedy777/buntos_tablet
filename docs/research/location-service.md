# Location for apps, with the user's permission: design

State: **second draft (2026-12-29). Nothing is built or installed.** The receiver itself has the all clear ([gps.md](../issues/gps.md)).

## Decided by the user

- GeoClue and the portal come from Debian **without patches**: no own version of them to maintain. The [gap](#the-gap-read-in-the-source-not-tried) for normal apps stays, and is accepted.
- An app that is allowed keeps the position until it closes, also in the background. The icon shows it.
- GPS has no switch of its own. It has power only while an app asks for a position.
- Wi-Fi lookup and the guess from the internet address are off at first.
- **Upstream:** all of this work goes to buntOS later, after GPS and the NPU are done, in batches that are planned separately. Few, reviewed pull requests; none before that plan.

## The gap (read in the source, not tried)

| Door for apps | What it does with a normal, not sandboxed app |
|---|---|
| Portal `org.freedesktop.portal.Location` (1.22.1, `location.c`, `get_location_permissions`) | Gives the exact position without a question |
| GeoClue `org.freedesktop.GeoClue2` (2.8.2, `gclue-service-client.c`, `handle_post_agent_check_auth`) | Never asks the agent (`system_app`). Only the agent's `MaxAccuracyLevel` of 0 stops such an app |

Flatpak apps are asked at both doors. The tablet has none now, and `geoclue-2.0` is not installed.

**What this means without patches:**

| App | Who asks the user |
|---|---|
| Website in Helium or Firefox | The browser, for each website |
| Flatpak app | The system, for each app |
| Other normal app from Debian | Nobody. Only the master switch stops it, and the icon shows it |

A patch would ask for the last row too, but only honest apps would obey: a normal app can take another name. So the loss is small. If an app needs the question, install it as a Flatpak.

## Parts

```
app ─┬─ portal ──┐
     └───────────┴─ GeoClue ── agent in bunt-shell (master switch, icon)
                       │ Unix socket, only while an app asks
                    gps reader ── /dev/gpsdl0 (off without a client)
```

1. **GPS reader, new, the main part.** A system service with a socket (`/run/tb375fc-gps/nmea.sock`). systemd starts it when GeoClue connects. It opens `/dev/gpsdl0`, runs the stock
   `libmnl.so` as `gps/user/mnltest.c` does now, and writes NMEA to the socket.
   - It closes GPS 30 s after the last client left. A page that asks again soon then gets a position in about 2 s, not after a cold start.
   - After a sleep the driver ends the link (`-EPIPE`): the reader opens the device again if GeoClue is still connected.
   - Own user, no network, no other device, a read-only root folder. Only GeoClue may open the socket (group `geoclue`, 0660).
   - Its saved satellite data holds the last position: a folder with mode 0700, never in a log. The log has counts only.
   - `libmnl.so` is a vendor file: it comes from the tablet's own vendor partition at the install, never from git.
2. **GeoClue from Debian, only settings** in `/etc/geoclue/conf.d/`: our socket, `bunt-shell` as an agent, and `wifi`, `ip`, `3g`, `cdma`, `modem-gps` and `static-source` off. A systemd drop-in gives it no
   network while Wi-Fi lookup is off. So nothing can be sent, whatever its settings say, and no device in the local network can give it a false position.
3. **Portal from Debian, unchanged.** It asks for Flatpak apps with its own window.
4. **Agent in `bunt-shell`, new and small.** GeoClue gives no position without one. It passes on the master switch (`org.gnome.system.location enabled`) as `MaxAccuracyLevel`, answers for Flatpak apps from the
   permission store (table `location`), and shows the icon while `InUse` is true.
5. **Settings page "Privacy", new,** and a tile in the Control Center for the master switch.

## What the user sees

- **Icon in the menu bar** while GeoClue is in use, for every app. A click opens the Settings page. GeoClue does not tell the agent which normal app asks, so the icon has no name for it.
- **Settings › Privacy › Location:** the master switch, the Flatpak apps with their answers, and the switch "Improve location with Wi-Fi", with the text that it sends nearby networks to BeaconDB. That switch
  needs an administrator, because it counts for all users.
- **Master switch off:** running apps lose the position at once, GPS goes off, and no app gets a position. This works for normal apps too (`MaxAccuracyLevel` 0).

## Limits

- A normal app gets the position without a question while the master switch is on.
- A permission that is withdrawn from a running Flatpak app counts from its next request.
- No approximate position: GeoClue does not start GPS for such a request.
- Indoors GPS is slow or finds nothing. The first position took 201 s outdoors from a cold start.

## Order of work

| Step | Result | Needs |
|---|---|---|
| 1 | GPS reader, tested with invented NMEA and then with the test modules | A yes for each load of the modules |
| 2 | GeoClue with our settings and the reader, tested with its own demo agent | A yes for the install of `geoclue-2.0` |
| 3 | Agent, icon, tile and Settings page, tested in a hidden test session | The desktop build |
| 4 | Installed, a real map in Helium and Firefox outdoors | The kernel with patch `0002` from the Mac, a yes for the install and the restart |

**Tests that must pass before step 4 counts as done:** a website in both browsers, a Flatpak app with each answer; master switch off while GPS is on; a sleep with a map open; GPS off within 35 s after the last
app; no network packet from GeoClue with Wi-Fi lookup off; idle current as before.

## Question for the user

**The master switch at first: off or on?** "On" was chosen when every app would ask. Without patches it is the only protection from normal apps. Proposal: off at first, one tap to turn it on.
