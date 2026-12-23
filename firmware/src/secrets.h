// The secrets are compiled in from ../keys/ by inject_secrets.py, so they never sit in a source file:
//   VERBI_KEY                   the Verbi API key                         (verbi.cpp)
//   WIFI_COUNT, WIFI_SSID_n...  the Wi-Fi networks                        (wifi_nets.cpp)
//   TR_URL, TR_AUTH             where translation requests go, and as who (translate.cpp); both empty
//                               when there is no translation key: captions are then shown as heard
//   MIRROR_TOKEN                optional: the prism mirror's token        (boards/tglass/prism_mirror.cpp)
#pragma once
#if !defined(VERBI_KEY) || !defined(WIFI_COUNT) || !defined(OPENROUTER_KEY)
#error "secrets missing: inject_secrets.py compiles them in from ../keys/"
#endif
