#pragma once

#include <Arduino.h>
#include <AsyncTCP.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include <stdarg.h>
#include "Properties.h"
#include "Vars.h"
#include "Utils.h"
#include "Validation.h"
#include "Crypto.h"
#include "preferences/Auth.h"
#include "preferences/Network.h"
#include "preferences/Timezone.h"
#include "preferences/Grafana.h"
#include "preferences/Mqtt.h"
#include "preferences/Notifications.h"
#include "preferences/EspNow.h"
#include "preferences/Peer.h"
#include "preferences/SleepyPeer.h"

/*
Backup format (all sections optional on import, at least one required):

{
  "version": 1,
  "auth":          { "passwordSalt": "<32 hex>", "passwordHash": "<64 hex>" },
  "network":       { "ipAssignment": "DHCP" | "STATIC", "staticConfig": { ip, gateway, subnet, dns } },
  "timezone":      { "isSet": bool, "timezonePosix": "...", "iana": "..." },
  "grafana":       { "isSet": bool, "url": "...", "instanceId": "...", "apiKey": "..." },
  "mqtt":          { "isSet": bool, "url", "clientId", "useAuth", "username", "password",
                     "useSleepyPeerDiscovery", "discoveryRequestTopic", "discoveryResponseTopic" },
  "notifications": { "isSet": bool, "apiUrl": "...", "apiSecret": "..." },
  "espNow":        { "mac": "AA:BB:..", "channel": 1, "pmk": "<32 hex, optional>" },
  "peers":         [ { "id", "name", "mac", "lmk", "topics": [ ... ] } ],
  "sleepyPeers":   [ { "id", "name", "mac", "lmk", "commandTopic", "dataTopic" } ]
}

Import is all-or-nothing: everything is validated into staging buffers first,
nothing is written to NVS unless the whole document is valid. After a
successful import the device reboots so ESP-NOW peers, MQTT subscriptions,
network and timezone are re-initialised from the new config.
*/

class BackupController
{
public:
  static constexpr int BACKUP_VERSION = 1;

  // ------------------------------------------------------------------
  // GET /api/backup
  // ------------------------------------------------------------------
  static void exportConfig(AsyncWebServerRequest *request)
  {
    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonObject root = response->getRoot().to<JsonObject>();
    root["version"] = BACKUP_VERSION;

    // auth
    {
      AuthData *d = loadAuthData();
      auto o = root["auth"].to<JsonObject>();
      char salt[PASSWORD_SALT_SIZE * 2 + 1];
      char hash[PASSWORD_HASH_SIZE * 2 + 1];
      bytesToHex(d->passwordSalt, PASSWORD_SALT_SIZE, salt);
      bytesToHex(d->passwordHash, PASSWORD_HASH_SIZE, hash);
      o["passwordSalt"] = salt;
      o["passwordHash"] = hash;
    }

    // network
    {
      NetworkData *d = loadNetworkData();
      auto o = root["network"].to<JsonObject>();
      o["ipAssignment"] = d->ipAssignment.to_string();
      if (d->ipAssignment == IPAssignment::STATIC)
      {
        auto sc = o["staticConfig"].to<JsonObject>();
        sc["ip"] = IPAddress(d->ip).toString();
        sc["gateway"] = IPAddress(d->gateway).toString();
        sc["subnet"] = IPAddress(d->subnet).toString();
        sc["dns"] = IPAddress(d->dns).toString();
      }
    }

    // timezone
    {
      TimezoneData *d = loadTimezoneData();
      auto o = root["timezone"].to<JsonObject>();
      o["isSet"] = d->isSet;
      if (d->isSet)
      {
        o["timezonePosix"] = d->timezonePosix;
        o["iana"] = d->iana;
      }
    }

    // grafana
    {
      GrafanaData *d = loadGrafanaData();
      auto o = root["grafana"].to<JsonObject>();
      o["isSet"] = d->isSet;
      if (d->isSet)
      {
        o["url"] = d->url;
        o["instanceId"] = d->instanceId;
        o["apiKey"] = d->apiKey;
      }
    }

    // mqtt
    {
      MqttData *d = loadMqttData();
      auto o = root["mqtt"].to<JsonObject>();
      o["isSet"] = d->isSet;
      if (d->isSet)
      {
        o["url"] = d->url;
        o["clientId"] = d->clientId;
        o["useAuth"] = d->useAuth;
        if (d->useAuth)
        {
          o["username"] = d->username;
          o["password"] = d->password;
        }
        o["useSleepyPeerDiscovery"] = d->useSleepyPeerDiscovery;
        if (d->useSleepyPeerDiscovery)
        {
          o["discoveryRequestTopic"] = d->discoveryRequestTopic;
          o["discoveryResponseTopic"] = d->discoveryResponseTopic;
        }
      }
    }

    // notifications
    {
      NotificationsData *d = loadNotificationsData();
      auto o = root["notifications"].to<JsonObject>();
      o["isSet"] = d->isSet;
      if (d->isSet)
      {
        o["apiUrl"] = d->apiUrl;
        o["apiSecret"] = d->apiSecret;
      }
    }

    // esp-now
    {
      EspNowData *d = loadEspNowData();
      auto o = root["espNow"].to<JsonObject>();
      char macStr[MAC_SIZE_STRING];
      macBytesToString(d->mac, macStr);
      o["mac"] = macStr;
      o["channel"] = d->channel;
      if (d->pmkSet)
      {
        char pmkStr[ESP_NOW_KEY_SIZE_STRING];
        keyBytesToHex(d->pmk, pmkStr);
        o["pmk"] = pmkStr;
      }
    }

    // peers
    {
      PeerData *d = loadPeerData();
      auto arr = root["peers"].to<JsonArray>();
      for (size_t i = 0; i < d->peerCount; i++)
      {
        auto &p = d->peerList[i];
        auto o = arr.add<JsonObject>();
        o["id"] = p.id;
        o["name"] = p.name;
        char macStr[MAC_SIZE_STRING];
        macBytesToString(p.mac, macStr);
        o["mac"] = macStr;
        char lmkStr[ESP_NOW_KEY_SIZE_STRING];
        keyBytesToHex(p.lmk, lmkStr);
        o["lmk"] = lmkStr;
        auto topics = o["topics"].to<JsonArray>();
        for (size_t j = 0; j < p.topicCount; j++)
          topics.add(p.topicList[j]);
      }
    }

    // sleepy peers
    {
      SleepyPeerData *d = loadSleepyPeerData();
      auto arr = root["sleepyPeers"].to<JsonArray>();
      for (size_t i = 0; i < d->sleepyPeerCount; i++)
      {
        auto &p = d->sleepyPeerList[i];
        auto o = arr.add<JsonObject>();
        o["id"] = p.id;
        o["name"] = p.name;
        char macStr[MAC_SIZE_STRING];
        macBytesToString(p.mac, macStr);
        o["mac"] = macStr;
        char lmkStr[ESP_NOW_KEY_SIZE_STRING];
        keyBytesToHex(p.lmk, lmkStr);
        o["lmk"] = lmkStr;
        o["commandTopic"] = p.commandTopic;
        o["dataTopic"] = p.dataTopic;
      }
    }

    response->addHeader("Content-Disposition", "attachment; filename=\"gateway-backup.json\"");
    response->setLength();
    request->send(response);
  }

  // ------------------------------------------------------------------
  // POST /api/backup
  // ------------------------------------------------------------------
  static void importConfig(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    if (!json.is<JsonObject>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }
    JsonObject root = json.as<JsonObject>();

    if (!root["version"].is<int>() || root["version"].as<int>() != BACKUP_VERSION)
    {
      request->send(400, "application/json", "{\"error\":\"UNSUPPORTED_VERSION\"}");
      return;
    }

    Stage s;
    size_t count = 0;

    bool ok =
        runObj(s, root, "auth", parseAuth, count) &&
        runObj(s, root, "network", parseNetwork, count) &&
        runObj(s, root, "timezone", parseTimezone, count) &&
        runObj(s, root, "grafana", parseGrafana, count) &&
        runObj(s, root, "mqtt", parseMqtt, count) &&
        runObj(s, root, "notifications", parseNotifications, count) &&
        runObj(s, root, "espNow", parseEspNow, count);

    if (ok && !root["peers"].isNull())
    {
      count++;
      ok = root["peers"].is<JsonArray>() ? parsePeers(s, root["peers"].as<JsonArray>()) : s.fail("peers");
    }
    if (ok && !root["sleepyPeers"].isNull())
    {
      count++;
      ok = root["sleepyPeers"].is<JsonArray>() ? parseSleepyPeers(s, root["sleepyPeers"].as<JsonArray>()) : s.fail("sleepyPeers");
    }
    if (ok && count == 0)
      ok = s.fail("empty");
    if (ok)
      ok = checkMacCollisions(s);

    if (!ok)
    {
      char body[128];
      snprintf(body, sizeof(body), "{\"error\":\"%s\",\"detail\":\"%s\"}",
               s.status == 500 ? "INTERNAL_ERROR" : "INVALID_REQUEST", s.error);
      request->send(s.status, "application/json", body);
      return;
    }

    // Everything validated: commit.
    if (s.auth)
      saveAuthData(s.auth);
    if (s.network)
      saveNetworkData(s.network);
    if (s.timezone)
      saveTimezoneData(s.timezone);
    if (s.grafana)
      saveGrafanaData(s.grafana);
    if (s.mqtt)
      saveMqttData(s.mqtt);
    if (s.notifications)
      saveNotificationsData(s.notifications);
    if (s.espNow)
      saveEspNowData(s.espNow);
    if (s.peers)
      savePeerData(s.peers);
    if (s.sleepyPeers)
      saveSleepyPeerData(s.sleepyPeers);

    request->send(200);
    delayedRestart();
  }

private:
  // Staging area: large structs live in PSRAM, not on the async_tcp task stack.
  struct Stage
  {
    AuthData *auth = nullptr;
    NetworkData *network = nullptr;
    TimezoneData *timezone = nullptr;
    GrafanaData *grafana = nullptr;
    MqttData *mqtt = nullptr;
    NotificationsData *notifications = nullptr;
    EspNowData *espNow = nullptr;
    PeerData *peers = nullptr;
    SleepyPeerData *sleepyPeers = nullptr;
    int status = 400;
    char error[64] = {0};

    ~Stage()
    {
      release(auth);
      release(network);
      release(timezone);
      release(grafana);
      release(mqtt);
      release(notifications);
      release(espNow);
      release(peers);
      release(sleepyPeers);
    }

    template <typename T>
    static void release(T *p)
    {
      if (p)
        heap_caps_free(p);
    }

    template <typename T>
    bool make(T *&ptr)
    {
      ptr = (T *)heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM);
      if (!ptr)
      {
        status = 500;
        snprintf(error, sizeof(error), "OUT_OF_MEMORY");
        return false;
      }
      return true;
    }

    bool fail(const char *fmt, ...)
    {
      va_list args;
      va_start(args, fmt);
      vsnprintf(error, sizeof(error), fmt, args);
      va_end(args);
      return false;
    }
  };

  using ObjParser = bool (*)(Stage &, JsonObject);

  static bool runObj(Stage &s, JsonObject root, const char *key, ObjParser parser, size_t &count)
  {
    JsonVariant v = root[key];
    if (v.isNull())
      return true;
    if (!v.is<JsonObject>())
      return s.fail("%s", key);
    count++;
    return parser(s, v.as<JsonObject>());
  }

  // ---------------------------- helpers ----------------------------

  static void bytesToHex(const uint8_t *in, size_t len, char *out)
  {
    for (size_t i = 0; i < len; i++)
      sprintf(out + i * 2, "%02x", in[i]);
    out[len * 2] = '\0';
  }

  static int nibble(char c)
  {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  }

  static bool hexToBytes(const char *hex, uint8_t *out, size_t len)
  {
    if (strlen(hex) != len * 2)
      return false;
    for (size_t i = 0; i < len; i++)
    {
      int hi = nibble(hex[i * 2]);
      int lo = nibble(hex[i * 2 + 1]);
      if (hi < 0 || lo < 0)
        return false;
      out[i] = (hi << 4) | lo;
    }
    return true;
  }

  // Copies a non-empty string that fits in `size` bytes (incl. terminator).
  static bool readStr(Stage &s, JsonObject o, const char *section, const char *key,
                      char *dst, size_t size)
  {
    if (!o[key].is<const char *>())
      return s.fail("%s.%s", section, key);
    const char *v = o[key].as<const char *>();
    size_t len = strlen(v);
    if (len == 0 || len >= size)
      return s.fail("%s.%s", section, key);
    memcpy(dst, v, len + 1);
    return true;
  }

  static bool readBool(Stage &s, JsonObject o, const char *section, const char *key, bool &out)
  {
    if (!o[key].is<bool>())
      return s.fail("%s.%s", section, key);
    out = o[key].as<bool>();
    return true;
  }

  static bool readMac(Stage &s, JsonObject o, const char *section, const char *key, uint8_t out[MAC_SIZE_BYTES])
  {
    if (!o[key].is<const char *>() || !isUnicastMacAddress(o[key].as<const char *>()))
      return s.fail("%s.%s", section, key);
    macStringToBytes(o[key].as<const char *>(), out);
    return true;
  }

  static bool readKey(Stage &s, JsonObject o, const char *section, const char *key, uint8_t out[ESP_NOW_KEY_SIZE_BYTES])
  {
    if (!o[key].is<const char *>() || !isValidEspNowKey(o[key].as<const char *>()))
      return s.fail("%s.%s", section, key);
    keyHexToBytes(o[key].as<const char *>(), out);
    return true;
  }

  static bool isValidUuid(const char *id)
  {
    if (strlen(id) != 36)
      return false;
    for (int i = 0; i < 36; i++)
    {
      if (i == 8 || i == 13 || i == 18 || i == 23)
      {
        if (id[i] != '-')
          return false;
      }
      else if (nibble(id[i]) < 0)
        return false;
    }
    return true;
  }

  // Keeps the id from the backup when valid; generates one when absent.
  static bool readId(Stage &s, JsonObject o, const char *section, char id[UUID_V4_SIZE])
  {
    if (o["id"].isNull())
    {
      uuid(id);
      return true;
    }
    if (!o["id"].is<const char *>() || !isValidUuid(o["id"].as<const char *>()))
      return s.fail("%s.id", section);
    strlcpy(id, o["id"].as<const char *>(), UUID_V4_SIZE);
    return true;
  }

  // --------------------------- section parsers ---------------------------

  static bool parseAuth(Stage &s, JsonObject o)
  {
    if (!s.make(s.auth))
      return false;
    if (!o["passwordSalt"].is<const char *>() ||
        !hexToBytes(o["passwordSalt"].as<const char *>(), s.auth->passwordSalt, PASSWORD_SALT_SIZE))
      return s.fail("auth.passwordSalt");
    if (!o["passwordHash"].is<const char *>() ||
        !hexToBytes(o["passwordHash"].as<const char *>(), s.auth->passwordHash, PASSWORD_HASH_SIZE))
      return s.fail("auth.passwordHash");
    return true;
  }

  static bool parseNetwork(Stage &s, JsonObject o)
  {
    if (!o["ipAssignment"].is<const char *>())
      return s.fail("network.ipAssignment");
    IPAssignment assignment = IPAssignment::from_string(o["ipAssignment"].as<const char *>());
    if (assignment == IPAssignment::UNKNOWN)
      return s.fail("network.ipAssignment");

    if (!s.make(s.network))
      return false;
    memcpy(s.network, loadNetworkData(), sizeof(NetworkData));
    s.network->ipAssignment = assignment;

    if (assignment == IPAssignment::STATIC)
    {
      if (!o["staticConfig"].is<JsonObject>())
        return s.fail("network.staticConfig");
      JsonObject sc = o["staticConfig"].as<JsonObject>();

      if (!sc["ip"].is<const char *>() || !isPrivateIPv4(sc["ip"].as<const char *>()))
        return s.fail("network.staticConfig.ip");
      if (!sc["gateway"].is<const char *>() || !isPrivateIPv4(sc["gateway"].as<const char *>()))
        return s.fail("network.staticConfig.gateway");
      if (!sc["subnet"].is<const char *>() || !isValidSubnetMask(sc["subnet"].as<const char *>()))
        return s.fail("network.staticConfig.subnet");
      if (!sc["dns"].is<const char *>() || !isValidIPv4(sc["dns"].as<const char *>()))
        return s.fail("network.staticConfig.dns");

      s.network->ip = (uint32_t)IPAddress(sc["ip"].as<const char *>());
      s.network->gateway = (uint32_t)IPAddress(sc["gateway"].as<const char *>());
      s.network->subnet = (uint32_t)IPAddress(sc["subnet"].as<const char *>());
      s.network->dns = (uint32_t)IPAddress(sc["dns"].as<const char *>());
    }
    return true;
  }

  static bool parseTimezone(Stage &s, JsonObject o)
  {
    bool isSet;
    if (!readBool(s, o, "timezone", "isSet", isSet))
      return false;
    if (!s.make(s.timezone))
      return false;
    s.timezone->isSet = isSet;
    if (!isSet)
    {
      strlcpy(s.timezone->timezonePosix, "UTC0", TIMEZONE_POSIX_SIZE);
      return true;
    }
    return readStr(s, o, "timezone", "timezonePosix", s.timezone->timezonePosix, TIMEZONE_POSIX_SIZE) &&
           readStr(s, o, "timezone", "iana", s.timezone->iana, TIMEZONE_IANA_SIZE);
  }

  static bool parseGrafana(Stage &s, JsonObject o)
  {
    bool isSet;
    if (!readBool(s, o, "grafana", "isSet", isSet))
      return false;
    if (!s.make(s.grafana))
      return false;
    s.grafana->isSet = isSet;
    if (!isSet)
      return true;
    return readStr(s, o, "grafana", "url", s.grafana->url, GRAFANA_URL_SIZE) &&
           readStr(s, o, "grafana", "instanceId", s.grafana->instanceId, GRAFANA_INSTANCE_ID_SIZE) &&
           readStr(s, o, "grafana", "apiKey", s.grafana->apiKey, GRAFANA_API_KEY_SIZE);
  }

  static bool parseMqtt(Stage &s, JsonObject o)
  {
    bool isSet;
    if (!readBool(s, o, "mqtt", "isSet", isSet))
      return false;
    if (!s.make(s.mqtt))
      return false;
    s.mqtt->isSet = isSet;
    if (!isSet)
      return true;

    if (!readStr(s, o, "mqtt", "clientId", s.mqtt->clientId, MQTT_CLIENT_ID_SIZE) ||
        !readStr(s, o, "mqtt", "url", s.mqtt->url, MQTT_URL_SIZE))
      return false;
    if (!isValidMqttUrl(s.mqtt->url))
      return s.fail("mqtt.url");

    if (!readBool(s, o, "mqtt", "useAuth", s.mqtt->useAuth))
      return false;
    if (s.mqtt->useAuth &&
        (!readStr(s, o, "mqtt", "username", s.mqtt->username, MQTT_USERNAME_SIZE) ||
         !readStr(s, o, "mqtt", "password", s.mqtt->password, MQTT_PASSWORD_SIZE)))
      return false;

    if (!readBool(s, o, "mqtt", "useSleepyPeerDiscovery", s.mqtt->useSleepyPeerDiscovery))
      return false;
    if (s.mqtt->useSleepyPeerDiscovery &&
        (!readStr(s, o, "mqtt", "discoveryRequestTopic", s.mqtt->discoveryRequestTopic, TOPIC_SIZE) ||
         !readStr(s, o, "mqtt", "discoveryResponseTopic", s.mqtt->discoveryResponseTopic, TOPIC_SIZE)))
      return false;
    return true;
  }

  static bool parseNotifications(Stage &s, JsonObject o)
  {
    bool isSet;
    if (!readBool(s, o, "notifications", "isSet", isSet))
      return false;
    if (!s.make(s.notifications))
      return false;
    s.notifications->isSet = isSet;
    if (!isSet)
      return true;
    if (!readStr(s, o, "notifications", "apiUrl", s.notifications->apiUrl, NOTIFICATIONS_API_URL_SIZE) ||
        !readStr(s, o, "notifications", "apiSecret", s.notifications->apiSecret, NOTIFICATIONS_API_SECRET_SIZE))
      return false;
    if (!isValidUrl(s.notifications->apiUrl))
      return s.fail("notifications.apiUrl");
    return true;
  }

  static bool parseEspNow(Stage &s, JsonObject o)
  {
    if (!s.make(s.espNow))
      return false;
    if (!readMac(s, o, "espNow", "mac", s.espNow->mac))
      return false;
    if (!o["channel"].is<int>() || !isValidWifiChannel((uint8_t)o["channel"].as<int>()))
      return s.fail("espNow.channel");
    s.espNow->channel = (uint8_t)o["channel"].as<int>();

    if (o["pmk"].isNull())
    {
      s.espNow->pmkSet = false;
    }
    else
    {
      if (!readKey(s, o, "espNow", "pmk", s.espNow->pmk))
        return false;
      s.espNow->pmkSet = true;
    }
    return true;
  }

  static bool parsePeers(Stage &s, JsonArray arr)
  {
    if (arr.size() > PEER_LIST_SIZE)
      return s.fail("peers");
    if (!s.make(s.peers))
      return false;

    for (JsonVariant v : arr)
    {
      char sec[24];
      snprintf(sec, sizeof(sec), "peers[%u]", (unsigned)s.peers->peerCount);
      if (!v.is<JsonObject>())
        return s.fail("%s", sec);
      JsonObject o = v.as<JsonObject>();
      Peer &p = s.peers->peerList[s.peers->peerCount];

      if (!readStr(s, o, sec, "name", p.name, NAME_SIZE - 1) ||
          !readMac(s, o, sec, "mac", p.mac) ||
          !readKey(s, o, sec, "lmk", p.lmk) ||
          !readId(s, o, sec, p.id))
        return false;

      if (!o["topics"].isNull())
      {
        if (!o["topics"].is<JsonArray>())
          return s.fail("%s.topics", sec);
        JsonArray topics = o["topics"].as<JsonArray>();
        if (topics.size() > TOPIC_LIST_SIZE)
          return s.fail("%s.topics", sec);

        for (JsonVariant tv : topics)
        {
          if (!tv.is<const char *>())
            return s.fail("%s.topics", sec);
          const char *topic = tv.as<const char *>();
          size_t len = strlen(topic);
          if (len == 0 || len >= TOPIC_SIZE - 1)
            return s.fail("%s.topics", sec);
          for (size_t k = 0; k < p.topicCount; k++)
            if (strcmp(p.topicList[k], topic) == 0)
              return s.fail("%s.topics dup", sec);
          memcpy(p.topicList[p.topicCount], topic, len + 1);
          p.topicCount++;
        }
      }

      for (size_t k = 0; k < s.peers->peerCount; k++)
      {
        Peer &other = s.peers->peerList[k];
        if (strcmp(other.name, p.name) == 0 ||
            strcmp(other.id, p.id) == 0 ||
            memcmp(other.mac, p.mac, MAC_SIZE_BYTES) == 0)
          return s.fail("%s duplicate", sec);
      }
      s.peers->peerCount++;
    }
    return true;
  }

  static bool parseSleepyPeers(Stage &s, JsonArray arr)
  {
    if (arr.size() > SLEEPY_PEER_LIST_SIZE)
      return s.fail("sleepyPeers");
    if (!s.make(s.sleepyPeers))
      return false;

    for (JsonVariant v : arr)
    {
      char sec[28];
      snprintf(sec, sizeof(sec), "sleepyPeers[%u]", (unsigned)s.sleepyPeers->sleepyPeerCount);
      if (!v.is<JsonObject>())
        return s.fail("%s", sec);
      JsonObject o = v.as<JsonObject>();
      SleepyPeer &p = s.sleepyPeers->sleepyPeerList[s.sleepyPeers->sleepyPeerCount];

      if (!readStr(s, o, sec, "name", p.name, NAME_SIZE - 1) ||
          !readMac(s, o, sec, "mac", p.mac) ||
          !readKey(s, o, sec, "lmk", p.lmk) ||
          !readId(s, o, sec, p.id) ||
          !readStr(s, o, sec, "commandTopic", p.commandTopic, TOPIC_SIZE - 1) ||
          !readStr(s, o, sec, "dataTopic", p.dataTopic, TOPIC_SIZE - 1))
        return false;

      for (size_t k = 0; k < s.sleepyPeers->sleepyPeerCount; k++)
      {
        SleepyPeer &other = s.sleepyPeers->sleepyPeerList[k];
        if (strcmp(other.name, p.name) == 0 ||
            strcmp(other.id, p.id) == 0 ||
            memcmp(other.mac, p.mac, MAC_SIZE_BYTES) == 0)
          return s.fail("%s duplicate", sec);
      }
      s.sleepyPeers->sleepyPeerCount++;
    }
    return true;
  }

  // A MAC can only be registered once in esp-now, so peers and sleepy peers
  // must not share one (checked against the stored list when only one is imported).
  static bool checkMacCollisions(Stage &s)
  {
    if (!s.peers && !s.sleepyPeers)
      return true;
    PeerData *peers = s.peers ? s.peers : loadPeerData();
    SleepyPeerData *sleepy = s.sleepyPeers ? s.sleepyPeers : loadSleepyPeerData();

    for (size_t i = 0; i < peers->peerCount; i++)
      for (size_t j = 0; j < sleepy->sleepyPeerCount; j++)
        if (memcmp(peers->peerList[i].mac, sleepy->sleepyPeerList[j].mac, MAC_SIZE_BYTES) == 0)
          return s.fail("peer/sleepyPeer mac clash");
    return true;
  }
};