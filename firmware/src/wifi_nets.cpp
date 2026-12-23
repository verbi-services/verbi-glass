#include "wifi_nets.h"
#include "config.h"
#include "secrets.h"
#include <WiFi.h>

namespace {
struct WifiNet { const char *ssid, *password; };
const WifiNet kNets[] = {
    {WIFI_SSID_0, WIFI_PASSWORD_0},
#if WIFI_COUNT > 1
    {WIFI_SSID_1, WIFI_PASSWORD_1},
#endif
#if WIFI_COUNT > 2
    {WIFI_SSID_2, WIFI_PASSWORD_2},
#endif
};
const int kNetCount = sizeof(kNets) / sizeof(kNets[0]);
bool gWasOnline = false;
int gNet = -1;              // the network being joined / joined, index into kNets
uint32_t gJoinAt = 0;
}   // namespace

namespace wifinets {

void begin()
{
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        Serial.printf("WIFI disconnected reason=%u\n", (unsigned)info.wifi_sta_disconnected.reason);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.mode(WIFI_STA);
}

bool service()
{
    const bool online = WiFi.status() == WL_CONNECTED;
    if (online != gWasOnline) {
        Serial.printf("WIFI %s %s rssi=%d\n", online ? WiFi.localIP().toString().c_str() : "down",
                      gNet >= 0 ? kNets[gNet].ssid : "", online ? (int)WiFi.RSSI() : 0);
        gWasOnline = online;
        gJoinAt = millis();   // lost: give the same network its own reconnect a while first
    }
    if (!online && (gNet < 0 || millis() - gJoinAt > kJoinTryMs)) {   // the next network in keys/wifi.txt order
        gNet = (gNet + 1) % kNetCount;
        WiFi.disconnect();
        WiFi.begin(kNets[gNet].ssid, kNets[gNet].password);
        gJoinAt = millis();
        Serial.printf("WIFI joining %s\n", kNets[gNet].ssid);
    }
    return online;
}

}   // namespace wifinets
