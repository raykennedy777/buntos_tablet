# Location for apps, with the user's permission: design

State: **draft for review by the user (2026-12-29). Nothing is built or installed.** The receiver itself has the all clear ([gps.md](../issues/gps.md)).

## Decided by the user

- Use the standard Linux parts (GeoClue and the desktop portal), so that apps work without changes. Close their gap: normal apps must ask too.
- Location is on at first, but no app gets a position before the user allows it.
- GPS has no switch of its own. It has power only while an allowed app asks for a position.
- Wi-Fi lookup and the guess from the internet address are off at first.

## The gap (read in the source, not tried)

| Door for apps | What it does with a normal, not sandboxed app |
|---|---|
| Portal `org.freedesktop.portal.Location` (1.22.1, `location.c`, `get_location_permissions`) | Gives the exact position without a question |
| GeoClue `org.freedesktop.GeoClue2` (2.8.2, `gclue-service-client.c`, `handle_post_agent_check_auth`) | Never asks the agent (`system_app`). Only the agent's `MaxAccuracyLevel` of 0 stops such an app |

Flatpak apps are asked at both doors. The tablet has none now, and `geoclue-2.0` is not installed.

## Parts

```
app ─┬─ portal ──┐
     └───────────┴─ GeoClue ──(may this app?)── agent in bunt-shell ── question, icon, permission store
                       │ Unix socket, only while an allowed app asks
                    gps reader ── /dev/gpsdl0 (off without a client)
```

1. **GPS reader, new.** A system service with a socket (`/run/tb375fc-gps/nmea.sock`). systemd starts it when GeoClue connects. It opens `/dev/gpsdl0`, runs the stock `libmnl.so` as
   `gps/user/mnltest.c` does now, and writes NMEA to the socket.
   - It closes GPS 30 s after the last client left. A page that asks again soon then gets a position in about 2 s, not after a cold start.
   - After a sleep the driver ends the link (`-EPIPE`): the reader opens the device again if GeoClue is still connected.
   - Own user, no network, no other device, a read-only root folder. Only GeoClue may open the socket (group `geoclue`, 0660).
   - Its saved satellite data holds the last position: a folder with mode 0700, never in a log. The log has counts only.
   - `libmnl.so` is a vendor file: it comes from the tablet's own vendor partition at the install, never from git.
2. **GeoClue from Debian, with a small patch.**
   - Ask the agent for every app: take out the exception for `system_app`.
   - Ask again when the agent lets stopped apps go on. Today it starts them without a question, so a withdrawn permission would come back.
   - Wait longer than the usual 25 s of D-Bus for the user's answer.
   - Settings: only `network-nmea` with our socket. `wifi`, `ip`, `3g`, `cdma`, `modem-gps` and `static-source` off. No app is allowed in advance (Debian allows Firefox and some others).
   - The service gets no network as long as Wi-Fi lookup is off. So nothing can be sent, whatever its settings say. It also cannot take a false position from a device in the local network.
3. **Portal from Debian, with a small patch.** It gives GeoClue the name of the real app, not `xdg-desktop-portal`, and leaves the question to the agent. So there is one question with one look, for both doors.
4. **Agent in `bunt-shell`, new.** The only place that decides.
   - It reads and writes the standard permission store (table `location`), so other tools see the same answers.
   - It shows the question and the icon, and follows the master switch (`org.gnome.system.location enabled`).
5. **Settings page "Privacy", new,** and a tile in the Control Center for the master switch.

## What the user sees

- **Question:** "Allow *Maps* to use your location?" with **Allow once**, **Allow while open**, **Don't allow**.
  - *Once* ends when the last window of the app closes. *While open* and *Don't allow* are remembered.
  - No question on the lock screen: the app gets no position there. No answer means no, and is not remembered.
  - A browser asks for itself first, and then per website. The two questions are different, and both stay.
- **Icon in the menu bar** while GeoClue is in use. A click names the apps that were allowed since it came on, and opens the Settings page. GeoClue does not say which app stopped first, so the list
  can name an app some time longer than it asks.
- **Settings › Privacy › Location:** the master switch, each app with its answer, and the switch "Improve location with Wi-Fi", with the text that it sends nearby networks to BeaconDB. That switch needs an
  administrator, because it counts for all users.
- **Master switch off:** running apps lose the position at once, GPS goes off, and no app can ask.

## The name of an app

- The portal takes the name from the systemd unit of the app (`app-<name>-<number>.scope`). Helium and T3 Code start in such a unit. Apps that `bunt-shell` starts do not: it must put each one in its own unit.
- An app can also give its own name (`org.freedesktop.host.portal.Registry`, or `DesktopId` in GeoClue). The unit counts first.
- **No name:** the question says "An app that the system cannot name", and offers only *once* and *no*.

## Limits

- **Normal apps are not isolated from each other.** A malicious app can take another name, or write "allowed" into the permission store. The question protects against honest apps that ask too much. It is a real
  barrier only for Flatpak apps.
- **A normal app can find the place without this service,** for example by asking the internet itself which address it has.
- **An update from Debian can bring the unpatched GeoClue back, and then every normal app is allowed without a question.** So the agent checks at its start, and after each package update, that our version runs.
  If not, it sets `MaxAccuracyLevel` to 0: no location, and a message. An unpatched portal is harmless: the question then comes without a name.
- Indoors GPS is slow or finds nothing. The first position took 201 s outdoors from a cold start.

## Order of work

| Step | Result | Needs |
|---|---|---|
| 1 | GPS reader, tested with invented NMEA and then with the test modules | A yes for each load of the modules |
| 2 | GeoClue and portal with patches, tested in the build chroot with a fake agent and a fake reader | Nothing on the tablet |
| 3 | Agent, question, icon, units for apps, Settings page; tested in a hidden test session | The desktop build |
| 4 | Installed on the tablet, a real map in Helium and Firefox outdoors | The kernel with patch `0002` from the Mac, a yes for the install and the restart |
| 5, later | Approximate position | See question 1 |

**Tests that must pass before step 4 counts as done:** each answer at both doors; an app without a name; permission withdrawn while the app runs; master switch off while GPS is on; a sleep with a map open; GPS off
within 35 s after the last app; the lock screen; an unpatched GeoClue gives no position; no network packet from GeoClue with Wi-Fi lookup off; idle current as before.

## Questions for the user

1. **Approximate position.** GeoClue does not start GPS for an approximate request, so a third change must round the exact position, for example to 2 km. Proposal: leave it out at first, and add it in step 5.
2. **Allow while open.** Linux does not tell a window in front from one behind. So an app in the background keeps the position until it closes, and the icon shows it. Proposal: accept this.
3. **Upstream.** This could be useful for buntOS itself. Proposal: decide after it works here. Nothing goes upstream without the user's word.
