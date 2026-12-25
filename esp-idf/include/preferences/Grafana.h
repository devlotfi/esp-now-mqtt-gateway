#pragma once

#include <stdint.h>
#include "Properties.h"
#include "Vars.h"
#include "Utils.h"

struct GrafanaData
{
  bool isSet;
  char url[GRAFANA_URL_SIZE];
  char instanceId[GRAFANA_INSTANCE_ID_SIZE];
  char apiKey[GRAFANA_API_KEY_SIZE];
};

static GrafanaData *grafanaDataCache = nullptr;

void saveGrafanaData(const GrafanaData *data)
{
  size_t written = preferences.putBytes("grafana_data", data, sizeof(GrafanaData));
  if (written != sizeof(GrafanaData))
    return;
  if (!grafanaDataCache)
    grafanaDataCache = (GrafanaData *)heap_caps_calloc(1, sizeof(GrafanaData), MALLOC_CAP_SPIRAM);
  if (grafanaDataCache)
    memcpy(grafanaDataCache, data, sizeof(GrafanaData));
}

GrafanaData *loadGrafanaData()
{
  if (grafanaDataCache)
    return grafanaDataCache;

  grafanaDataCache = (GrafanaData *)heap_caps_calloc(1, sizeof(GrafanaData), MALLOC_CAP_SPIRAM);
  if (!grafanaDataCache)
    return nullptr;
  grafanaDataCache->isSet = false;
  preferences.getBytes("grafana_data", grafanaDataCache, sizeof(GrafanaData));

  TERMINATE(grafanaDataCache->url);
  TERMINATE(grafanaDataCache->instanceId);
  TERMINATE(grafanaDataCache->apiKey);

  return grafanaDataCache;
}
