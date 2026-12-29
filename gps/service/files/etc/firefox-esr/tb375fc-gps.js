// GPS can need minutes for its first position. Without this, Firefox gives up after 5 s and asks an online service
pref("geo.provider.geoclue.mls_fallback_timeout_ms", 3600000);
