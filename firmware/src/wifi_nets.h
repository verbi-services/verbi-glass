// Wi-Fi: joins the networks of keys/wifi.txt in their order; the first one in range wins (put a phone
// hotspot first). A lost network gets a while to come back before the next one is tried.
#pragma once
#include <Arduino.h>

namespace wifinets {
void begin();
bool service();   // call on every pass of the net task. true: online
}
