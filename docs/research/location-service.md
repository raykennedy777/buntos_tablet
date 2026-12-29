# Location for apps, with the user's permission: design

State: **step 1 (browsers) is tested, step 2 (GPS reader) is built and installed, with location off (2026-12-29).** **It gave Firefox a real position outdoors.** Step 3: the question, the switch and the icon are built and tested in a hidden session (`patches/0145`), and **installed on 2026-12-29 with kernel `-22`,** which has the GPS driver. **Step 3b: the Location page in Settings and the menu with the name of each app and tab are built, tested on the Mac (`patches/0147`) and installed (2026-12-29 20:16); the user confirms that they work, with Google Maps in Firefox.** Google Maps asks only after a press on its location button. The receiver itself has the all clear ([gps.md](../issues/gps.md)).

## Decided by the user

- GeoClue and the portal come from Debian **without patches**: no own version of them to maintain. The [gap](#the-gap-read-in-the-source-not-tried) for normal apps stays, and is accepted.
- An app that is allowed keeps the position until it closes, also in the background. The icon shows it.
- **The master switch is off at first, because a GPS lock is extremely slow:** 201 s and 450 s from a cold start outdoors, and nothing indoors. If an app asks while it is off, the user gets a question and can turn it on there ([below](#a-request-while-location-is-off)).
- GPS has no switch of its own. It has power only while an app asks for a position and the master switch is on.
- **GPS is the only source for now (2026-12-29).** Wi-Fi lookup and the guess from the internet address stay off. See [faster positions](#faster-positions-not-now).
- **Upstream:** all of this work goes to buntOS later, after GPS and the NPU are done, in batches that are planned separately. Few, reviewed pull requests; none before that plan.

## The gap (read in the source, not tried)

| Door for apps | What it does with a normal, not sandboxed app |
|---|---|
| Portal `org.freedesktop.portal.Location` (1.22.1, `location.c`, `get_location_permissions`) | Gives the exact position without a question |
| GeoClue `org.freedesktop.GeoClue2` (2.8.2, `gclue-service-client.c`, `handle_post_agent_check_auth`) | Never asks the agent (`system_app`). Only the agent's `MaxAccuracyLevel` of 0 stops such an app |

Flatpak apps are asked at both doors. The tablet has none now.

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

1. **GPS reader, built: [`gps/service/`](../../gps/service/tb375fc-gps).** A system service with a socket (`/run/tb375fc-gps.sock`). systemd starts it when GeoClue connects. It starts and ends the receiver
   `gpsmnl`, which runs the stock `libmnl.so` on `/dev/gpsdl0`, and passes on only good positions.
   - The desktop talks to it over D-Bus: `org.buntos.Location1`, described at the top of the program. Only the user in front can change something.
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
5. **Settings page "Location", new,** and a tile in the Control Center for the master switch.
6. **Who uses the location, new: `gps/service/tb375fc-location-apps`,** a system service (`org.buntos.LocationApps1`). GeoClue does not tell it, so the service watches the calls of the apps to GeoClue on the system bus: only
   start, stop and the name of the app, never a position. It starts before GeoClue and ends 30 s after it. A user sees only their own apps.
7. **The tabs of Firefox, new: `/usr/lib/firefox-esr/tb375fc-location.cfg`** (AutoConfig). It writes title and website of each tab that uses the location to `$XDG_RUNTIME_DIR/buntos-location/<pid>.json`, and deletes the
   file when Firefox ends. A private tab gives neither title nor website. AutoConfig needs its sandbox off (`general.config.sandbox_enabled`), so only root may change that file.

## A request while location is off

The usual switch (`org.gnome.system.location enabled`, or `MaxAccuracyLevel` 0) refuses a request inside the portal or GeoClue, and tells nobody. So that key stays on, and **our reader is the switch**:

1. An app asks. GeoClue connects to the reader's socket. So the reader knows that somebody wants a position.
2. Location is off: GPS stays without power, and the reader sends nothing. It tells `bunt-shell`.
3. The user sees: "An app or website wants to use your location. Location is off." with **Only This Time**, **Turn On Location** and **Not Now**. No button is the default, so typing in another app cannot answer.
4. *Only this time* and *Turn on*: GPS starts, and the waiting request gets its position. *Only this time* ends 30 s after the last app is done, together with GPS. Else a page that asks twice would bring the question twice.
5. *Not now*: the app gets no answer and gives up by itself. No new question for 10 minutes, and none at all for an app that keeps asking; the icon shows a crossed-out sign, and a click on it turns location on.

- The reader must keep the connection open after *Not now*. If it closes it, GeoClue connects again every 5 s.
- GeoClue is the only source of positions, and has no other source than the reader. So "off" is safe for normal apps too.
- GeoClue keeps the last position while it runs (until 60 s without a client). Turning location off restarts it, so that no app gets an old one.
- The question cannot name the app. In a browser it comes just after the browser's own question for the website, so it is clear there.
- On the lock screen there is no question before the user unlocks.

## Browsers

Tested on 2026-12-29 with `gps/location-test/` (GeoClue 2.8.2, an invented position, hidden browsers with empty profiles, all other network refused and noted):

| | Firefox 153.8 ESR | Helium 0.23.4.1 (Chromium 159) |
|---|---|---|
| As installed, position there at once | **Works** (0.2 s), also for a website that asks for low accuracy | **No location at all.** It wants Google's service, and Helium blocks that address |
| As installed, position after 13 s | Fails after 5 s, and asks `location.services.mozilla.com` | - |
| With settings | **Works**, position after 13 s: `geo.provider.geoclue.mls_fallback_timeout_ms` = 600000 (installed: 3600000, because 450 s was near the limit). An empty `geo.provider.network.url` alone does not help | **Crashes** with `LocationProviderManager:LocationProviderManagerMode/PlatformOnly`, before it asks the portal. Debian's Chromium 156 does the same |

- **Helium has to wait for a newer Chromium.** Its code for the portal in version 159 was rewritten since. The new code is in Canary 162.0.8245, not in stable 159, beta 161 or dev 162.0.8222. Probably 159 talks to D-Bus
  from the wrong thread; not proven. The code for the portal is off by default in each version: with `--enable-features=LocationProviderManager:LocationProviderManagerMode/PlatformOnly` it is on.
- **Canary with that setting does not crash, and asks the portal** (`TEST=chromium.py gps/location-test/apps.sh`, 2026-12-29): two pages made two portal sessions, and GeoClue had one user, `xdg-desktop-portal`. No page got a position
  in 6 s; why is not looked into. So the menu shows such a browser as "An app", not by its name and without tabs. A later step can name it: the path of a portal session holds the bus name of the app.
- **Helium will still get nothing for a website that does not ask for high accuracy.** Chromium then asks for "city", and GeoClue does not start GPS for it (tested without a browser: level 8 gives the position, level 4
  nothing, also through the portal). No setting for it is known. This would be a useful change in GeoClue itself, for everyone.
- **The portal needs `org.gnome.system.location enabled` on**, else it refuses at once ("Location services disabled"). Firefox does not use the portal, and works with both values.
- **A cold start took 201 s and 450 s,** and many websites give up earlier. The second time includes a possible walk outdoors. A second try soon after works, because GPS then needs only seconds. Orbit data from the internet would make the cold start much shorter; the download does
  not contain the position. Decide after the first tests with the real receiver.
- GeoClue takes the accuracy from the HDOP, and says 0 m for a good one. So the reader writes an HDOP that fits the receiver's own value (2 to 11 m outdoors). GeoClue knows only steps: up to 7 m becomes "3 m", more
  becomes "50 m". (With a limit of 15 m the first positions outdoors said "3 m" and were up to 19 m from the later ones, if the tablet did not move.)
- GeoClue can give an old position to a second app while a first one waits (seen once). So the reader restarts it when location goes off (tested with an invented position: nothing old comes after it).
- Firefox also asks `location.services.mozilla.com` once at each start, without any page that asks for a position. That is not part of this work.

## What the user sees

- **Icon in the menu bar** while GPS is on, for every app. A click opens a menu with the switch, a row for each app, and "Stop Now" after *Only This Time*. Firefox has a row for each tab: the title, cut to the width of the menu, and the website below.
- **Tile "Location" in the Control Center:** the master switch. It is not in the default layout, because most computers have no GPS: add it with the edit mode.
- **Without a GPS driver** (`Available` is false) there is no tile, no icon and no question.
- **Settings › Location:** the master switch, who uses the location now, and the apps with access. A Flatpak app has a switch that takes its permission back. Every other app has no permission that can be taken back, so it comes into the list after
  its first use, with the time. A text on the page says so. If Wi-Fi lookup comes later, the switch "Improve location with Wi-Fi" goes there too, with the text that it sends nearby networks to BeaconDB. That switch needs an administrator, because it counts for all users.
- **Master switch off:** GPS goes off at once, and no app gets a position.

## Faster positions, not now

The user decided on 2026-12-29 to stay with GPS only. For a later try:

- **Orbit data from the internet** should make a cold start much shorter. Not tested, and not known if `libmnl.so` accepts it here. It does not help indoors.
- **Wi-Fi lookup with BeaconDB:** one request on 2026-12-29 with 9 networks (20 seen; hidden, `_nomap` and locally administered ones left out) got "Not found". That is one place only.
- **Before Wi-Fi lookup goes on, the switch needs more work:** the reader controls only GPS, so GeoClue would give a position from Wi-Fi while location is "off".

## Limits

- A normal app gets the position without a question while the master switch is on. A malicious one could also turn the switch on itself.
- A permission that is withdrawn from a running Flatpak app counts from its next request.
- No approximate position: GeoClue does not start GPS for such a request.
- Indoors GPS finds nothing: no satellite in 360 s right at a window (2026-12-29, one window). Outdoors the first satellite came after 28 s and the first position after 201 s, from a cold start.

## Order of work

| Step | Result | Needs |
|---|---|---|
| 1 | **Done (2026-12-29):** Firefox works with one setting, Helium not before a newer Chromium ([results](#browsers)) | - |
| 2 | GPS reader with the switch. **Built, 17 tests with an invented receiver are good** (`gps/service/test.py`), the vendor library loads in the sandbox. Installed on 2026-12-29. With the real receiver indoors: "once" starts GPS, off about 30 s after the app, back by itself after a kill, off with the switch. Firefox brings the state `asking`, and still waits after 5 s. **Outdoors (`gps/location-test/outdoor.sh`, 13:43 to 14:03) Firefox got its first position after 450 s, then one each second for 709 s; each within 20 m of the first one.** | - |
| 3 | Agent, question, icon, tile: **built, and good in a hidden session** with the real shell, GeoClue and reader, and an invented receiver (`gps/location-test/desktop.sh`, 18 checks, 40 s, 2026-12-29). Open: a real Flatpak app and the lock screen are not tested | The desktop build |
| 3b | Settings page, names of apps and tabs: **built, and good in a machine of its own** in the build VM (`gps/location-test/apps.sh`, 2026-12-29): `apps.py` (apps, tabs, private windows), `screen.py` (menu and page, with pictures), `question.py` (the question and its answers). The Flatpak app there is only an entry in the permission store. **Installed on 2026-12-29 20:16** (`scripts/install-location.sh`); on the tablet the new service names a test app of the real GeoClue. The user confirms it with Google Maps in Firefox | - |
| 4 | Installed, a real map in Helium and Firefox outdoors | The kernel with patch `0002` from the Mac, a yes for the install and the restart |

**Tests that must pass before step 4 counts as done:** a website in both browsers, a Flatpak app with each answer; each answer to the question while location is off, and no second question within 10 minutes;
switch off while GPS is on, and no old position after it; a sleep with a map open; GPS off within 35 s after the last app; no network packet from GeoClue, and no request of a browser to an online location service,
with Wi-Fi lookup off; idle current as before.
