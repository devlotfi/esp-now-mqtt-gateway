#pragma once

#include <Arduino.h>
#include <AsyncTCP.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include "Properties.h"
#include "Vars.h"
#include "Crypto.h"
#include "preferences/Auth.h"
#include "Lookup.h"
#include "EspNow.h"

class AuthController
{
public:
  static void login(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    if (
        !json["password"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }

    const char *password = json["password"].as<const char *>();
    AuthData *authData = loadAuthData();
    if (!verifyPassword(password, authData->passwordSalt, authData->passwordHash))
    {
      request->send(403, "application/json", "{\"error\":\"WRONG_PASSWORD\"}");
      return;
    }

    AsyncJsonResponse *response = new AsyncJsonResponse();
    JsonObject root = response->getRoot().to<JsonObject>();

    char token[256] = {0};
    if (!generateToken(token, sizeof(token)))
    {
      request->send(500, "application/json", "{\"error\":\"INTERNAL_ERROR\"}");
      return;
    }
    root["token"] = token;
    response->setLength();
    request->send(response);
  }

  static void setPassword(AsyncWebServerRequest *request, ArduinoJson::JsonVariant &json)
  {
    if (
        !json["password"].is<const char *>())
    {
      request->send(400, "application/json", "{\"error\":\"INVALID_REQUEST\"}");
      return;
    }

    const char *password = json["password"].as<const char *>();
    AuthData authData;
    uint8_t salt[PASSWORD_SALT_SIZE];
    uint8_t hash[PASSWORD_HASH_SIZE];
    hashPassword(password, salt, hash);
    memcpy(authData.passwordSalt, salt, PASSWORD_SALT_SIZE);
    memcpy(authData.passwordHash, hash, PASSWORD_HASH_SIZE);
    saveAuthData(&authData);
    request->send(200);
  }
};