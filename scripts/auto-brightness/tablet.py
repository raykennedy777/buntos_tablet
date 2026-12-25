#!/usr/bin/python3
"""Test of the auto-brightness service on the tablet, as ray over SSH, with the tablet lock (scripts/tablet-lock.sh).

  tablet.py glow              what the sensor sees of the screen's own light (needs poll_ms=1000, see below)
  tablet.py fade <service>    the real backlight follows a simulated light; every change is recorded
  tablet.py dark <service>    12 times: make the screen dark in the middle of a fade, as the compositor does
  tablet.py live <service> <seconds>   the real sensor; CPU time and memory
  tablet.py watch <seconds>   only look: panel power, brightness, light

It uses its own settings folder and puts the brightness of before back. The installed service must be off.
For the root part: echo 1000 >/sys/module/tb375fc_scp/parameters/poll_ms (5000 is the default).
"""
import glob, os, random, signal, subprocess, sys, tempfile, time

BL = "/sys/class/backlight/backlight/"
ALS = next(os.path.dirname(n) for n in glob.glob("/sys/bus/iio/devices/*/name") if open(n).read().strip() == "tb375fc-als")
SESSION = subprocess.run(["busctl", "get-property", "org.freedesktop.login1", "/org/freedesktop/login1/user/self",
                          "org.freedesktop.login1.User", "Display"], capture_output=True, text=True).stdout.split()[-1].strip('"')


def number(path):
    with open(path) as f:
        return int(f.read())


def brightness(level=None):
    if level is not None:
        subprocess.run(["busctl", "call", "org.freedesktop.login1", SESSION, "org.freedesktop.login1.Session",
                        "SetBrightness", "ssu", "backlight", "backlight", str(level)], check=True)
    return number(BL + "brightness")


def light():
    return number(ALS + "/in_illuminance_raw")


class Service:
    def __init__(self, path, lux=None):
        self.home = tempfile.TemporaryDirectory()
        os.makedirs(self.home.name + "/.config/buntos")
        with open(self.home.name + "/.config/buntos/auto-brightness", "w") as f:
            f.write("0\n")
        env = dict(os.environ, HOME=self.home.name)
        if lux is not None:
            env["LIGHT_SENSOR"] = self.home.name
            self.lux(lux)
        self.process = subprocess.Popen([path], env=env)

    def lux(self, value):
        with open(self.home.name + "/new", "w") as f:
            f.write(str(value))
        os.replace(self.home.name + "/new", self.home.name + "/in_illuminance_raw")

    def cost(self):
        stat = open(f"/proc/{self.process.pid}/stat").read().rsplit(")", 1)[1].split()
        rss = next(line.split()[1] for line in open(f"/proc/{self.process.pid}/status") if line.startswith("VmRSS"))
        return (int(stat[11]) + int(stat[12])) / os.sysconf("SC_CLK_TCK"), int(rss) // 1024

    def stop(self):
        self.process.send_signal(signal.SIGTERM)
        self.process.wait()
        self.home.cleanup()


def record(seconds, until=None, first=False):
    """Changes of the brightness: (seconds, level)"""
    start, last, out = time.monotonic(), brightness(), []
    while time.monotonic() - start < seconds and (until is None or last != until):
        now = brightness()
        if now != last:
            out.append((round(time.monotonic() - start, 2), now))
            last = now
            if first:
                break
        time.sleep(0.002)
    return out


def main():
    what = sys.argv[1]
    before = brightness()
    print(f"brightness before: {before}, light {light()}, poll_ms {number('/sys/module/tb375fc_scp/parameters/poll_ms')}")
    service = None
    try:
        if what == "glow":
            for level in (1, 41, 100, 41, 1, 100, before):
                brightness(level)
                time.sleep(3.5)
                print(level, [light() for _ in range(4) if not time.sleep(1)], flush=True)
        elif what == "watch":
            for _ in range(int(sys.argv[2])):
                print(time.strftime("%T"), "bl_power", number(BL + "bl_power"), "brightness", brightness(), "light", light(), flush=True)
                time.sleep(1)
        elif what == "fade":
            service = Service(sys.argv[2], 28)
            print("start", record(9))
            for lux, level in ((1000, 78), (0, 5), (30, 41), (3000, 90), (100, 54)):
                service.lux(lux)
                changes = record(14, level)
                levels = [level for _, level in changes]
                jumps = [abs(a - b) for a, b in zip(levels, levels[1:])]
                print(f"{lux} lux: {levels[0] if levels else '-'} to {brightness()} (want {level}), first change after "
                      f"{changes[0][0] if changes else '-'} s, last {changes[-1][0] if changes else '-'} s, {len(changes)} changes, "
                      f"largest step {max(jumps, default=0)}", flush=True)
            brightness(30)
            time.sleep(4)
            service.lux(5)
            time.sleep(10)
            low = brightness()
            service.lux(100)
            time.sleep(6)
            print(f"slider to 30 at 100 lux; at 5 lux {low}; back at 100 lux {brightness()}")
            print("curve", open(service.home.name + "/.config/buntos/auto-brightness-curve").read().strip())
            print("CPU s, MB:", service.cost())
        elif what == "dark":
            service, lost = Service(sys.argv[2], 1000), 0
            time.sleep(8)
            for _ in range(12):
                start = brightness()
                service.lux(30 if start > 60 else 3000)
                if not record(9, first=True):
                    print("no fade")
                    continue
                time.sleep(random.uniform(0, 0.25))
                level = brightness()
                brightness(0)
                time.sleep(0.3)
                lost += brightness() != 0
                brightness(level)
                time.sleep(0.5)
            print(f"lit again by the service: {lost} of 12")
        elif what == "live":
            service = Service(sys.argv[2])
            time.sleep(8)
            first = service.cost()
            changes = record(int(sys.argv[3]))
            last = service.cost()
            print(f"light {light()}, brightness {brightness()}, changes {changes}; "
                  f"{1000 * (last[0] - first[0]) / int(sys.argv[3]):.2f} ms CPU a second, {last[1]} MB")
    finally:
        if service:
            service.stop()
        brightness(before)
        print("brightness after:", brightness())


main()
