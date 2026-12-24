#pragma once

#include <Arduino.h>
#include <AsyncTCP.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include "Properties.h"
#include "Vars.h"
#include "Utils.h"
#include "preferences/EspNow.h"
#include "preferences/SleepyPeer.h"
#include "Lookup.h"
#include "EspNow.h"
#include "PeerUtils.h"
#include "SleepyInbox.h"

class SleepyPeerController
{
public:
  static void sleepyPeers(AsyncWebServerRequest *request)
  {
    SleepyPeerData *sleepyPeerData = loadSleepyPeerData();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonObject root = response->getRoot().to<JsonObject>();
    auto list = root["sleepyPeers"].to<ArduinoJson::JsonArray>();

    for (size_t i = 0; i < sleepyPeerData->sleepyPeerCount; i++)
    {
      auto &sleepyPeer = sleepyPeerData->sleepyPeerList[i];
      auto sleepyPeerJson = list.add<ArduinoJson::JsonObject>();
      sleepyPeerJson["id"] = sleepyPeer.id;
      sleepyPeerJson["name"] = sleepyPeer.name;
      char macStr[MAC_SIZE_STRING];
      macBytesToString(sleepyPeer.mac, macStr);
      sleepyPeerJson["mac"] = macStr;
      char lmkStr[ESP_NOW_KEY_SIZE_STRING];
      keyBytesToHex(sleepyPeer.lmk, lmkStr);
      sleepyPeerJson["lmk"] = lmkStr;
      sleepyPeerJson["commandTopic"] = sleepyPeer.commandTopic;
      sleepyPeerJson["dataTopic"] = sleepyPeer.dataTopic;
    }

    response->setLength();
    request->send(response);
  }

  static void addSleepyPeer(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    if (!json["name"].is<const char *>() ||
        !json["mac"].is<const char *>() ||
        !json["lmk"].is<const char *>() ||
        !json["commandTopic"].is<const char *>() ||
        !json["dataTopic"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }
    const char *name = json["name"];
    const char *macStr = json["mac"];
    const char *lmkStr = json["lmk"];
    const char *commandTopic = json["commandTopic"];
    const char *dataTopic = json["dataTopic"];
    if (!isValidEspNowKey(lmkStr) || !isUnicastMacAddress(macStr) ||
        strlen(commandTopic) >= TOPIC_SIZE || strlen(dataTopic) >= TOPIC_SIZE)
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }

    SleepyPeerData *data = loadSleepyPeerData();
    SleepyPeer peer{};
    strlcpy(peer.name, name, NAME_SIZE);
    uuid(peer.id);
    macStringToBytes(macStr, peer.mac);
    keyHexToBytes(lmkStr, peer.lmk);
    strlcpy(peer.commandTopic, commandTopic, TOPIC_SIZE);
    strlcpy(peer.dataTopic, dataTopic, TOPIC_SIZE);

    bool exists = macInUse(peer.mac);
    for (size_t i = 0; i < data->sleepyPeerCount; i++)
      exists |= strcmp(data->sleepyPeerList[i].name, peer.name) == 0;
    if (exists)
    {
      request->send(403, "application/json", "{\"error\":\"EXISTS\"}");
      return;
    }
    if (data->sleepyPeerCount >= SLEEPY_PEER_LIST_SIZE || !hasFreeEncryptedSlot())
    {
      request->send(500, "application/json", "{\"error\":\"MAX_PEERS_REACHED\"}");
      return;
    }
    if (!registerPeer(peer.mac, peer.lmk, loadEspNowData()->channel))
    {
      request->send(500, "application/json", "{\"error\":\"ESP_NOW_ERROR\"}");
      return;
    }

    data->sleepyPeerList[data->sleepyPeerCount++] = peer;
    saveSleepyPeerData(data);
    sleepyInbox.add(peer.mac);
    if (mqttClient && mqttConnected)
      esp_mqtt_client_subscribe(mqttClient, peer.commandTopic, 1);
    request->send(200);
  }

  static void deleteSleepyPeer(AsyncWebServerRequest *request)
  {
    String id = request->pathArg(0);
    SleepyPeerData *data = loadSleepyPeerData();

    for (size_t i = 0; i < data->sleepyPeerCount; i++)
    {
      if (id != data->sleepyPeerList[i].id)
        continue;

      SleepyPeer removed = data->sleepyPeerList[i];
      esp_now_del_peer(removed.mac);
      for (size_t j = i; j + 1 < data->sleepyPeerCount; j++)
        data->sleepyPeerList[j] = data->sleepyPeerList[j + 1];
      data->sleepyPeerCount--;

      saveSleepyPeerData(data);
      sleepyInbox.remove(removed.mac);
      unsubscribeIfUnused(removed.commandTopic);
      request->send(200);
      return;
    }
    request->send(404, "application/json", "{\"error\":\"NOT_FOUND\"}");
  }
};