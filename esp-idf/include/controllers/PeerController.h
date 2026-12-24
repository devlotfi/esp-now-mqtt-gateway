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
#include "PeerUtils.h"
#include "preferences/Peer.h"
#include "preferences/EspNow.h"
#include "Lookup.h"
#include "EspNow.h"

class PeerController
{
public:
  static void peers(AsyncWebServerRequest *request)
  {
    PeerData *peerData = loadPeerData();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonObject root = response->getRoot().to<JsonObject>();
    auto list = root["peers"].to<ArduinoJson::JsonArray>();

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];
      auto peerJson = list.add<ArduinoJson::JsonObject>();
      peerJson["id"] = peer.id;
      peerJson["name"] = peer.name;
      char macStr[MAC_SIZE_STRING];
      macBytesToString(peer.mac, macStr);
      peerJson["mac"] = macStr;
      char lmkStr[ESP_NOW_KEY_SIZE_STRING];
      keyBytesToHex(peer.lmk, lmkStr);
      peerJson["lmk"] = lmkStr;
    }

    response->setLength();
    request->send(response);
  }

  static void addPeer(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    if (!json["name"].is<const char *>() ||
        !json["mac"].is<const char *>() ||
        !json["lmk"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }
    const char *name = json["name"];
    const char *macStr = json["mac"];
    const char *lmkStr = json["lmk"];
    if (!isValidEspNowKey(lmkStr) || !isUnicastMacAddress(macStr))
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }

    PeerData *peerData = loadPeerData();
    Peer peer{};
    strlcpy(peer.name, name, NAME_SIZE);
    uuid(peer.id);
    macStringToBytes(macStr, peer.mac);
    keyHexToBytes(lmkStr, peer.lmk);

    bool exists = macInUse(peer.mac);
    for (size_t i = 0; i < peerData->peerCount; i++)
      exists |= strcmp(peerData->peerList[i].name, peer.name) == 0;
    if (exists)
    {
      request->send(403, "application/json", "{\"error\":\"EXISTS\"}");
      return;
    }
    if (peerData->peerCount >= PEER_LIST_SIZE || !hasFreeEncryptedSlot())
    {
      request->send(500, "application/json", "{\"error\":\"MAX_PEERS_REACHED\"}");
      return;
    }
    if (!registerPeer(peer.mac, peer.lmk, loadEspNowData()->channel))
    {
      request->send(500, "application/json", "{\"error\":\"ESP_NOW_ERROR\"}");
      return;
    }

    peerData->peerList[peerData->peerCount++] = peer;
    savePeerData(peerData);
    topicSet.init(peerData);
    topicToMacsMap.init(peerData);
    request->send(200);
  }

  static void deletePeer(AsyncWebServerRequest *request)
  {
    String id = request->pathArg(0);
    PeerData *peerData = loadPeerData();

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      if (id != peerData->peerList[i].id)
        continue;

      Peer removed = peerData->peerList[i];
      esp_now_del_peer(removed.mac);
      for (size_t j = i; j + 1 < peerData->peerCount; j++)
        peerData->peerList[j] = peerData->peerList[j + 1];
      peerData->peerCount--;

      savePeerData(peerData);
      topicSet.init(peerData);
      topicToMacsMap.init(peerData);
      for (size_t j = 0; j < removed.topicCount; j++)
        unsubscribeIfUnused(removed.topicList[j]);

      request->send(200);
      return;
    }
    request->send(404, "application/json", "{\"error\":\"NOT_FOUND\"}");
  }

  static void topics(AsyncWebServerRequest *request)
  {
    String idStr = request->pathArg(0);
    const char *id = idStr.c_str();

    bool found = false;
    PeerData *peerData = loadPeerData();
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonObject root = response->getRoot().to<JsonObject>();

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];
      if (strcmp(peer.id, id) == 0)
      {
        found = true;
        auto topicList = root["topicList"].to<ArduinoJson::JsonArray>();

        for (size_t j = 0; j < peer.topicCount; j++)
        {
          auto &topic = peer.topicList[j];
          topicList.add(topic);
        }
        break;
      }
    }

    if (found)
    {
      response->setLength();
      request->send(response);
    }
    else
    {
      delete response;
      request->send(404, "application/json", "{\"error\":\"NOT_FOUND\"}");
    }
  }

  static void addTopic(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    String idStr = request->pathArg(0);
    const char *id = idStr.c_str();

    if (!json["topic"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }
    const char *topic = json["topic"].as<const char *>();

    PeerData *peerData = loadPeerData();
    bool found = false;

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];
      if (strcmp(peer.id, id) == 0)
      {
        found = true;

        if (peer.topicCount >= TOPIC_LIST_SIZE)
        {
          request->send(500, "application/json", "{\"error\":\"MAX_TOPICS_REACHED\"}");
          return;
        }

        for (size_t j = 0; j < peer.topicCount; j++)
        {
          if (strcmp(peer.topicList[j], topic) == 0)
          {
            request->send(403, "application/json", "{\"error\":\"EXISTS\"}");
            return;
          }
        }

        strlcpy(peer.topicList[peer.topicCount], topic, TOPIC_SIZE - 1);
        peer.topicCount++;
        esp_mqtt_client_subscribe(mqttClient, topic, 1);
        break;
      }
    }

    if (found)
    {
      savePeerData(peerData);
      topicSet.init(peerData);
      topicToMacsMap.init(peerData);
      request->send(200);
    }
    else
    {
      request->send(404, "application/json", "{\"error\":\"NOT_FOUND\"}");
    }
  }

  static void deleteTopic(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    String idStr = request->pathArg(0);
    const char *id = idStr.c_str();

    if (!json["topic"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }
    const char *topic = json["topic"].as<const char *>();

    PeerData *peerData = loadPeerData();
    bool peerFound = false;
    bool topicFound = false;

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];
      if (strcmp(peer.id, id) == 0)
      {
        peerFound = true;

        for (size_t j = 0; j < peer.topicCount; j++)
        {
          if (strcmp(peer.topicList[j], topic) == 0)
          {
            topicFound = true;
            for (size_t k = j; k < (size_t)peer.topicCount - 1; k++)
            {
              memcpy(peer.topicList[k], peer.topicList[k + 1], TOPIC_SIZE);
            }
            peer.topicCount--;
            break;
          }
        }
        break;
      }
    }

    if (!peerFound || !topicFound)
    {
      request->send(404, "application/json", "{\"error\":\"NOT_FOUND\"}");
      return;
    }

    // if no subscribers unsubscribe
    savePeerData(peerData);
    topicSet.init(peerData);
    topicToMacsMap.init(peerData);
    unsubscribeIfUnused(topic);
    request->send(200);
  }
};