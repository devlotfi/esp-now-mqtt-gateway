#pragma once

#include <WiFi.h>
#include <ETH.h>
#include "esp_sntp.h"
#include "preferences/Network.h"
#include "preferences/Timezone.h"
#include "Mqtt.h"
#include "Led.h"
#include "Vars.h"
#include "Utils.h"

static void onTimeSync(struct timeval *tv)
{
  ntpSynced = true;
  printCurrentTime();
}

void WiFiEvent(arduino_event_id_t event)
{
  switch (event)
  {
  case ARDUINO_EVENT_ETH_START:
    Serial.println("ETH: Started");
    ETH.setHostname("esp32-ethernet");
    break;

  case ARDUINO_EVENT_ETH_CONNECTED:
    Serial.println("ETH: Link up");
    break;

  case ARDUINO_EVENT_ETH_GOT_IP:
    Serial.print("ETH: IP -> ");
    Serial.println(ETH.localIP());
    ethernetConnected = true;
    sntp_set_time_sync_notification_cb(onTimeSync);
    configTzTime(loadTimezoneData()->timezonePosix, "pool.ntp.org");
    if (!mqttStarted)
    {
      startMqtt();
      mqttStarted = true;
    }
    updateLed();
    break;

  case ARDUINO_EVENT_ETH_DISCONNECTED:
  case ARDUINO_EVENT_ETH_STOP:
    Serial.println("ETH: Down");
    ethernetConnected = false;
    updateLed();
    break;

  default:
    break;
  }
}

void beginEthernet()
{
  ETH.begin(ETH_PHY_W5500, 1, WIZNET_CS_PIN, WIZNET_INT_PIN, WIZNET_RESET_PIN, SPI2_HOST,
            WIZNET_SCLK_PIN, WIZNET_MISO_PIN, WIZNET_MOSI_PIN);

  NetworkData *n = loadNetworkData();
  if (n->ipAssignment == IPAssignment::STATIC)
    ETH.config(IPAddress(n->ip), IPAddress(n->gateway), IPAddress(n->subnet), IPAddress(n->dns));
}

void setupNetwork()
{
  Network.onEvent(WiFiEvent);
  beginEthernet();
}