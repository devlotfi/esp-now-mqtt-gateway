#pragma once

#include <Arduino.h>
#include <esp_now.h>
#include "Properties.h"
#include "Vars.h"
#include "preferences/Peer.h"
#include "preferences/SleepyPeer.h"
#include "preferences/Mqtt.h"

#ifdef CONFIG_ESP_WIFI_ESPNOW_MAX_ENCRYPT_NUM
#define ENCRYPTED_PEER_LIMIT CONFIG_ESP_WIFI_ESPNOW_MAX_ENCRYPT_NUM
#else
#define ENCRYPTED_PEER_LIMIT 6
#endif

inline bool hasFreeEncryptedSlot()
{
  esp_now_peer_num_t num{};
  return esp_now_get_peer_num(&num) == ESP_OK && num.encrypt_num < ENCRYPTED_PEER_LIMIT;
}

inline bool registerPeer(const uint8_t *mac, const uint8_t *lmk, uint8_t channel)
{
  esp_now_peer_info_t info{};
  info.channel = channel;
  info.encrypt = true;
  memcpy(info.peer_addr, mac, MAC_SIZE_BYTES);
  memcpy(info.lmk, lmk, ESP_NOW_KEY_SIZE_BYTES);
  esp_err_t err = esp_now_add_peer(&info);
  if (err != ESP_OK)
    Serial.printf("ESP-NOW: add peer failed: %s\n", esp_err_to_name(err));
  return err == ESP_OK;
}

inline bool macInUse(const uint8_t *mac)
{
  PeerData *p = loadPeerData();
  for (size_t i = 0; i < p->peerCount; i++)
    if (memcmp(p->peerList[i].mac, mac, MAC_SIZE_BYTES) == 0)
      return true;
  SleepyPeerData *s = loadSleepyPeerData();
  for (size_t i = 0; i < s->sleepyPeerCount; i++)
    if (memcmp(s->sleepyPeerList[i].mac, mac, MAC_SIZE_BYTES) == 0)
      return true;
  return false;
}

inline bool isTopicInUse(const char *topic)
{
  PeerData *p = loadPeerData();
  for (size_t i = 0; i < p->peerCount; i++)
    for (size_t j = 0; j < p->peerList[i].topicCount; j++)
      if (strcmp(p->peerList[i].topicList[j], topic) == 0)
        return true;
  SleepyPeerData *s = loadSleepyPeerData();
  for (size_t i = 0; i < s->sleepyPeerCount; i++)
    if (strcmp(s->sleepyPeerList[i].commandTopic, topic) == 0)
      return true;
  MqttData *m = loadMqttData();
  return m->useSleepyPeerDiscovery && strcmp(m->discoveryRequestTopic, topic) == 0;
}

inline void unsubscribeIfUnused(const char *topic)
{
  if (mqttClient && !isTopicInUse(topic))
    esp_mqtt_client_unsubscribe(mqttClient, topic);
}