// GPS can need minutes for its first position. Without this, Firefox gives up after 5 s and asks an online service
pref("geo.provider.geoclue.mls_fallback_timeout_ms", 3600000);
// The tabs that use the location, for the desktop: /usr/lib/firefox-esr/tb375fc-location.cfg. It needs the parts of Firefox that the
// sandbox of such a file hides. The file belongs to root
pref("general.config.filename", "tb375fc-location.cfg");
pref("general.config.obscure_value", 0);
pref("general.config.sandbox_enabled", false);
