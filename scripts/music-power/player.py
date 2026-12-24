#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A media player for tests: the name org.mpris.MediaPlayer2.<argument> on the session bus, always "Playing". No sound."""
import sys

from gi.repository import Gio, GLib

XML = """<node><interface name="org.mpris.MediaPlayer2"><property name="Identity" type="s" access="read"/></interface>
<interface name="org.mpris.MediaPlayer2.Player"><property name="PlaybackStatus" type="s" access="read"/>
<property name="Metadata" type="a{sv}" access="read"/><method name="Pause"/><method name="PlayPause"/></interface></node>"""
VALUES = {
    "Identity": GLib.Variant("s", "powertest"),
    "PlaybackStatus": GLib.Variant("s", "Playing"),
    "Metadata": GLib.Variant("a{sv}", {"xesam:title": GLib.Variant("s", "power test")}),
}


def bus_ready(bus, _name):
    for interface in Gio.DBusNodeInfo.new_for_xml(XML).interfaces:
        bus.register_object(
            "/org/mpris/MediaPlayer2", interface,
            lambda *a: a[-1].return_value(None), lambda *a: VALUES[a[4]], None)


Gio.bus_own_name(Gio.BusType.SESSION, "org.mpris.MediaPlayer2." + (sys.argv[1] if sys.argv[1:] else "powertest"), Gio.BusNameOwnerFlags.NONE, bus_ready, None, None)
GLib.MainLoop().run()
