C=$K/stage/opt/libcamera-0.8; A=$K/apps/usr/lib/aarch64-linux-gnu
# in-rig.sh links flatpak/ to the real one, and with it the real permissions. Here a private one
rm -f $XDG_DATA_HOME/flatpak; mkdir -p $XDG_DATA_HOME/flatpak
export LIBCAMERA_IPA_MODULE_PATH=$C/lib/libcamera/ipa LIBCAMERA_IPA_PROXY_PATH=$C/libexec/libcamera LIBCAMERA_IPA_CONFIG_PATH=$C/share/libcamera/ipa
export PIPEWIRE_RUNTIME_DIR=$XDG_RUNTIME_DIR SPA_PLUGIN_DIR=$K/spa GST_PLUGIN_PATH=$A/gstreamer-1.0 GST_REGISTRY=$XDG_RUNTIME_DIR/gst.reg
export XDG_DATA_DIRS=$K/apps/usr/share:$XDG_DATA_DIRS
mkdir -p $XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d
printf 'wireplumber.profiles = { main = { hardware.audio = disabled, hardware.bluetooth = disabled } }\n' >$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/x.conf
[ -n "$NOHIDE" ] || cp $T/hide.conf $XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/
LD_LIBRARY_PATH=$C/lib:$A pipewire >$T/pw.log 2>&1 & sleep .7; LD_LIBRARY_PATH=$C/lib:$A wireplumber >$T/wp.log 2>&1 & sleep 3
