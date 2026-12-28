# Location for apps, with the user's permission: design

State: **third draft (2026-12-29). Nothing is built or installed.** The receiver itself has the all clear ([gps.md](../issues/gps.md)).

## Decided by the user

- GeoClue and the portal come from Debian **without patches**: no own version of them to maintain. The [gap](#the-gap-read-in-the-source-not-tried) for normal apps stays, and is accepted.
- An app that is allowed keeps the position until it closes, also in the background. The icon shows it.
- **The master switch is off at first.** If an app asks while it is off, the user gets a question and can turn it on there ([below](#a-request-while-location-is-off)).
- GPS has no switch of its own. It has power only while an app asks for a position and the master switch is on.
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
| Website in Helium or Firefox | The browser, for each website. Most use is expected here |
| Flatpak app | The system, for each app |
| Other normal app from Debian | Nobody for this app by name. While location is off, the system asks for each use |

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
4. **Agent in `bunt-shell`, new and small.** GeoClue gives no position without one. It lets every normal app pass, answers for Flatpak apps from the permission store (table `location`), and shows the
   icon while GPS is on.
5. **Settings page "Privacy", new,** and a tile in the Control Center for the master switch.

## A request while location is off

The usual switch (`org.gnome.system.location enabled`, or `MaxAccuracyLevel` 0) refuses a request inside the portal or GeoClue, and tells nobody. So that key stays on, and **our reader is the switch**:

1. An app asks. GeoClue connects to the reader's socket. So the reader knows that somebody wants a position.
2. Location is off: GPS stays without power, and the reader sends nothing. It tells `bunt-shell`.
3. The user sees: "An app or website wants to use your location. Location is off." with **Only this time**, **Turn on** and **Not now**.
4. *Only this time* and *Turn on*: GPS starts, and the waiting request gets its position. *Only this time* ends when GeoClue closes the connection, so when the last app is done.
5. *Not now*: the app gets no answer and gives up by itself. No new question for 10 minutes; the icon shows a crossed-out sign, and a click on it turns location on.

- The reader must keep the connection open after *Not now*. If it closes it, GeoClue connects again every 5 s.
- GeoClue is the only source of positions, and has no other source than the reader. So "off" is safe for normal apps too.
- GeoClue keeps the last position while it runs (until 60 s without a client). Turning location off restarts it, so that no app gets an old one.
- The question cannot name the app. In a browser it comes just after the browser's own question for the website, so it is clear there.
- On the lock screen there is no question before the user unlocks.

## Browsers

Read in the current source of both (2026-12-29), **not tried with the installed versions**:

| | Helium (Chromium) | Firefox |
|---|---|---|
| Uses GeoClue by itself | No. The portal provider is built in, but Linux uses the network provider at first | Yes |
| Asks an online service by itself | Yes, a network provider (Google in Chromium). What Helium does is not known | Yes, when no position came within 5 s |
| Setting | `--enable-features=LocationProviderManager:LocationProviderManagerMode/PlatformOnly` | An empty `geo.provider.network.url` |
| Accuracy that it asks for | Exact only if the website asks for high accuracy, else "city" | Always exact |

- **Consequence 1:** without these settings, "Wi-Fi lookup off" does not hold inside the browsers. The settings are part of this work.
- **Consequence 2:** GeoClue does not start GPS for a "city" request. So in Helium a website that does not ask for high accuracy gets nothing. No setting for it is known. This would be a useful change in GeoClue
  itself, for everyone.
- **Consequence 3:** a cold start took 201 s, and many websites give up earlier. A second try soon after works, because GPS then needs only seconds. Orbit data from the internet would make the cold start much
  shorter; the download does not contain the position. Decide after the first tests.

## What the user sees

- **Icon in the menu bar** while GPS is on, for every app. A click opens the Settings page. It has no name of the app: GeoClue does not tell it for normal apps.
- **Settings › Privacy › Location:** the master switch, the Flatpak apps with their answers, and the switch "Improve location with Wi-Fi", with the text that it sends nearby networks to BeaconDB. That switch
  needs an administrator, because it counts for all users.
- **Master switch off:** GPS goes off at once, and no app gets a position.

## Limits

- A normal app gets the position without a question while the master switch is on. A malicious one could also turn the switch on itself.
- A permission that is withdrawn from a running Flatpak app counts from its next request.
- No approximate position: GeoClue does not start GPS for such a request.
- Indoors GPS is slow or finds nothing. The first position took 201 s outdoors from a cold start.

## Order of work

| Step | Result | Needs |
|---|---|---|
| 1 | **Do the browsers work at all?** GeoClue with our settings and an invented position on the socket, a test page in Helium and Firefox | A yes for the install of `geoclue-2.0` |
| 2 | GPS reader with the switch, tested with invented NMEA and then with the test modules | A yes for each load of the modules |
| 3 | Agent, question, icon, tile and Settings page, tested in a hidden test session | The desktop build |
| 4 | Installed, a real map in Helium and Firefox outdoors | The kernel with patch `0002` from the Mac, a yes for the install and the restart |

**Tests that must pass before step 4 counts as done:** a website in both browsers, a Flatpak app with each answer; each answer to the question while location is off, and no second question within 10 minutes;
switch off while GPS is on, and no old position after it; a sleep with a map open; GPS off within 35 s after the last app; no network packet from GeoClue, and no request of a browser to an online location service,
with Wi-Fi lookup off; idle current as before.
