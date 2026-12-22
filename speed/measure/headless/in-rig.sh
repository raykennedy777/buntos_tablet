#!/bin/sh
# Run a command in a headless sway (config: sway.conf; start it with WLR_BACKENDS=headless WLR_RENDER_DRM_DEVICE=/dev/dri/renderD128),
# with its own session bus, own settings folder and no system bus. RIG_DISPLAY=<wayland socket>. The screen of the user stays free.
R=$(mktemp -d /tmp/rig.XXXX); mkdir -p $R/config $R/data $R/state
cp -r ~/.config/dconf ~/.config/buntos ~/.config/gtk-4.0 $R/config/ 2>/dev/null
for d in applications icons flatpak fonts; do [ -e ~/.local/share/$d ] && ln -s ~/.local/share/$d $R/data/$d; done
export WAYLAND_DISPLAY=${RIG_DISPLAY:-wayland-2} XDG_CONFIG_HOME=$R/config XDG_DATA_HOME=$R/data XDG_STATE_HOME=$R/state \
 DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent GSK_RENDERER=${GSK_RENDERER:-gl} LANG=en_US.UTF-8 XCURSOR_SIZE=24 XCURSOR_THEME=Adwaita XDG_CURRENT_DESKTOP=buntOS:GNOME \
 XDG_DATA_DIRS=$HOME/.local/share/flatpak/exports/share:/var/lib/flatpak/exports/share:/usr/local/share:/usr/share \
 BN=org.buntos.Compositor BI=org.buntos.Compositor1 BP=/org/buntos/Compositor
mkdir -p $R/config/gtk-4.0; [ -n "$CSS" ] && printf "%s" "$CSS" >> $R/config/gtk-4.0/gtk.css
unset DISPLAY
dbus-run-session "$@"; rm -rf "$R"
