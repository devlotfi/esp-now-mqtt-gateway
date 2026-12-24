
#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <new>

#include <esp_heap_caps.h>

#include "Properties.h"
#include "preferences/Peer.h"

// ============================================================
// TopicSet
// Stores unique topic names in PSRAM.
// ============================================================

class TopicSet
{
public:
  size_t count = 0;

private:
  char (*set)[TOPIC_SIZE] = nullptr;

  static constexpr size_t CAPACITY =
      TOPIC_LIST_SIZE * PEER_LIST_SIZE;

public:
  TopicSet() = default;

  TopicSet(const TopicSet &) = delete;
  TopicSet &operator=(const TopicSet &) = delete;

  ~TopicSet()
  {
    release();
  }

  bool begin()
  {
    if (set)
      return true;

    set = static_cast<char (*)[TOPIC_SIZE]>(
        heap_caps_calloc(
            CAPACITY,
            TOPIC_SIZE,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

    return set != nullptr;
  }

  void release()
  {
    if (set)
    {
      heap_caps_free(set);
      set = nullptr;
    }

    count = 0;
  }

  void clear()
  {
    count = 0;
  }

  bool add(const char *topic)
  {
    if (!set || !topic || !topic[0])
      return false;

    size_t topicLength = strnlen(topic, TOPIC_SIZE);
    if (topicLength == 0 || topicLength >= TOPIC_SIZE)
      return false;

    for (size_t i = 0; i < count; i++)
    {
      if (strcmp(set[i], topic) == 0)
        return true;
    }

    if (count >= CAPACITY)
      return false;

    strlcpy(set[count], topic, TOPIC_SIZE);
    count++;

    return true;
  }

  bool init(PeerData *peerData)
  {
    if (!peerData || !begin())
      return false;

    clear();

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];

      for (size_t j = 0; j < peer.topicCount; j++)
      {
        if (!add(peer.topicList[j]))
          return false;
      }
    }

    return true;
  }

  const char *get(size_t index) const
  {
    if (!set || index >= count)
      return nullptr;

    return set[index];
  }

  size_t size() const
  {
    return count;
  }

  const char *topicAt(size_t index) const
  {
    if (index >= count || set == nullptr)
      return nullptr;

    return set[index];
  }
};

// ============================================================
// MacSet
// Stores MAC addresses in PSRAM.
// Each Mapping owns one MacSet.
// ============================================================

class MacSet
{
public:
  size_t count = 0;

private:
  uint8_t (*set)[MAC_SIZE_BYTES] = nullptr;

public:
  MacSet() = default;

  MacSet(const MacSet &) = delete;
  MacSet &operator=(const MacSet &) = delete;

  ~MacSet()
  {
    release();
  }

  bool init()
  {
    if (set)
      return true;

    set = static_cast<uint8_t (*)[MAC_SIZE_BYTES]>(
        heap_caps_calloc(
            PEER_LIST_SIZE,
            MAC_SIZE_BYTES,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

    return set != nullptr;
  }

  void release()
  {
    if (set)
    {
      heap_caps_free(set);
      set = nullptr;
    }

    count = 0;
  }

  void clear()
  {
    count = 0;
  }

  bool add(const uint8_t mac[MAC_SIZE_BYTES])
  {
    if (!set || !mac)
      return false;

    // Avoid duplicate MAC addresses.
    for (size_t i = 0; i < count; i++)
    {
      if (memcmp(set[i], mac, MAC_SIZE_BYTES) == 0)
        return true;
    }

    if (count >= PEER_LIST_SIZE)
      return false;

    memcpy(set[count], mac, MAC_SIZE_BYTES);
    count++;

    return true;
  }

  const uint8_t *get(size_t index) const
  {
    if (!set || index >= count)
      return nullptr;

    return set[index];
  }

  size_t size() const
  {
    return count;
  }

  const uint8_t *macAt(size_t index) const
  {
    if (index >= count || set == nullptr)
      return nullptr;

    return set[index];
  }
};

// ============================================================
// Mapping
// One topic and its associated MAC addresses.
// The Mapping object itself lives inside the PSRAM map.
// ============================================================

struct Mapping
{
  char topic[TOPIC_SIZE] = {};
  MacSet macSet;

  Mapping() = default;

  Mapping(const Mapping &) = delete;
  Mapping &operator=(const Mapping &) = delete;

  bool init(const char *topicName,
            const uint8_t mac[MAC_SIZE_BYTES])
  {
    if (!topicName || !topicName[0] || !mac)
      return false;

    if (strlen(topicName) >= TOPIC_SIZE)
      return false;

    if (!macSet.init())
      return false;

    strlcpy(topic, topicName, TOPIC_SIZE);

    if (!macSet.add(mac))
    {
      reset();
      return false;
    }

    return true;
  }

  void reset()
  {
    macSet.release();
    topic[0] = '\0';
  }
};

// ============================================================
// TopicToMacsMap
// Main lookup table.
// Mapping array and all MacSet arrays are in PSRAM.
// ============================================================

class TopicToMacsMap
{
public:
  size_t count = 0;

private:
  Mapping *map = nullptr;

  static constexpr size_t CAPACITY =
      TOPIC_LIST_SIZE * PEER_LIST_SIZE;

public:
  TopicToMacsMap() = default;

  TopicToMacsMap(const TopicToMacsMap &) = delete;
  TopicToMacsMap &operator=(const TopicToMacsMap &) = delete;

  ~TopicToMacsMap()
  {
    release();
  }

  bool begin()
  {
    if (map)
      return true;

    // Allocate the Mapping objects in PSRAM.
    void *memory = heap_caps_malloc(
        sizeof(Mapping) * CAPACITY,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!memory)
      return false;

    map = static_cast<Mapping *>(memory);

    // Construct each Mapping in its final location.
    // No temporary Mapping objects or memcpy.
    for (size_t i = 0; i < CAPACITY; i++)
    {
      new (&map[i]) Mapping();
    }

    count = 0;

    return true;
  }

  void clear()
  {
    if (!map)
    {
      count = 0;
      return;
    }

    // Release every MAC array belonging to an active mapping.
    for (size_t i = 0; i < count; i++)
    {
      map[i].reset();
    }

    count = 0;
  }

  void release()
  {
    if (!map)
    {
      count = 0;
      return;
    }

    // Destroy all Mapping objects.
    // Their MacSet destructors release their PSRAM allocations.
    for (size_t i = 0; i < CAPACITY; i++)
    {
      map[i].~Mapping();
    }

    heap_caps_free(map);

    map = nullptr;
    count = 0;
  }

  bool init(PeerData *peerData)
  {
    if (!peerData || !begin())
      return false;

    clear();

    for (size_t i = 0; i < peerData->peerCount; i++)
    {
      auto &peer = peerData->peerList[i];

      for (size_t j = 0; j < peer.topicCount; j++)
      {
        const char *topic = peer.topicList[j];

        Mapping *existing = getMapping(topic);

        if (existing)
        {
          if (!existing->macSet.add(peer.mac))
            return false;

          continue;
        }

        if (count >= CAPACITY)
          return false;

        if (!map[count].init(topic, peer.mac))
          return false;

        count++;
      }
    }

    return true;
  }

  Mapping *getMapping(const char *topic)
  {
    if (!map || !topic)
      return nullptr;

    if (strnlen(topic, TOPIC_SIZE) >= TOPIC_SIZE)
      return nullptr;

    for (size_t i = 0; i < count; i++)
    {
      if (strcmp(map[i].topic, topic) == 0)
        return &map[i];
    }

    return nullptr;
  }

  const Mapping *getMapping(const char *topic) const
  {
    if (!map || !topic)
      return nullptr;

    for (size_t i = 0; i < count; i++)
    {
      if (strcmp(map[i].topic, topic) == 0)
        return &map[i];
    }

    return nullptr;
  }
};

// ============================================================
// Global lookup instances
// ============================================================

static TopicSet topicSet;
static TopicToMacsMap topicToMacsMap;
