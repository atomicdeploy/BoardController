#pragma once

#ifndef BOARD_LAN_ONLY
#define BOARD_LAN_ONLY 0
#endif
#ifndef BOARD_INSECURE_MQTT_NO_VERIFY
#define BOARD_INSECURE_MQTT_NO_VERIFY 0
#endif
#ifndef LAMP_MQTT_ENABLED
#define LAMP_MQTT_ENABLED 0
#endif
#if BOARD_LAN_ONLY && LAMP_MQTT_ENABLED
#error "LAN-only firmware cannot include native cloud MQTT"
#endif
#if BOARD_INSECURE_MQTT_NO_VERIFY && !LAMP_MQTT_ENABLED
#error "An insecure MQTT test requires an explicit broker configuration"
#endif
#if (BOARD_INSECURE_MQTT_NO_VERIFY != 0 && BOARD_INSECURE_MQTT_NO_VERIFY != 1) || (BOARD_LAN_ONLY != 0 && BOARD_LAN_ONLY != 1)
#error "Expected binary network flags"
#endif
#if LAMP_MQTT_ENABLED == 0
inline void lampMqttBegin(const char *, const char *) {}
inline void lampMqttService() {}
inline bool lampMqttConnected() { return false; }
#elif LAMP_MQTT_ENABLED != 1
#error "LAMP_MQTT_ENABLED must be 0 or 1"
#else
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFiClientSecureBearSSL.h>
#include <PubSubClient.h>
#include <libraries/BoardCore/src/CloudCommandGuard.h>
#include <libraries/BoardCore/src/PeerCompatibility.h>
#include <time.h>

#if !defined(LAMP_MQTT_HOST) || !defined(LAMP_MQTT_USER) || !defined(LAMP_MQTT_PASSWORD) || !defined(LAMP_MQTT_TOPIC)
#error "Provision the broker, device credentials, CA and topic in the private lamp settings"
#endif
#ifndef LAMP_MQTT_PORT
#define LAMP_MQTT_PORT 8883
#endif
static_assert(LAMP_MQTT_PORT > 0 && LAMP_MQTT_PORT <= 65535, "Invalid broker port");
static_assert(sizeof(LAMP_MQTT_HOST) > 1 && sizeof(LAMP_MQTT_USER) > 1 &&
              sizeof(LAMP_MQTT_PASSWORD) > 1,
              "Every broker setting is required");

bool dispatchLamp(uint8_t id, const char *action);
uint32_t lampCatalogRevision();
String lampList();

namespace LampMqtt {
using BoardCore::CloudCommand::Guard;
static Guard guard;
static BearSSL::WiFiClientSecure tls;
static PubSubClient client;
static char board[65], boot[33], commandTopic[144], availability[144];
static bool ready, online, changed;
static uint32_t lastStatus, lastFailure, retryDelay;
#if !BOARD_INSECURE_MQTT_NO_VERIFY
#ifndef LAMP_MQTT_CA_PEM
#error "A trust anchor is required for MQTT"
#endif
static constexpr char caPem[] PROGMEM = LAMP_MQTT_CA_PEM;
static_assert(sizeof(caPem)>1,"A trust anchor is required for MQTT");
#else
// The isolated test transport accepts only canonical decimal RFC 1918 or
// loopback literals. No DNS, alternate bases, whitespace or hidden suffixes.
inline bool privateTestAddress(const char *text, size_t length) {
  if (!text || length < 7 || length > 15) return false;
  uint8_t bytes[4]{};
  size_t pos = 0;
  for (auto &octet : bytes) {
    if (pos && (pos == length || text[pos++] != '.')) return false;
    const size_t start = pos;
    unsigned value = 0;
    while (pos < length && text[pos] >= '0' && text[pos] <= '9') {
      if (pos - start >= 3 || (pos > start && text[start] == '0')) return false;
      value = value * 10U + unsigned(text[pos++] - '0');
    }
    if (start == pos || value > 255) return false;
    octet = static_cast<uint8_t>(value);
  }
  return pos == length && (bytes[0] == 10 || bytes[0] == 127 ||
      (bytes[0] == 192 && bytes[1] == 168) ||
      (bytes[0] == 172 && bytes[1] >= 16 && bytes[1] <= 31));
}

// The isolated profile must not depend on WAN time or DNS. MQTT commands
// still require a valid clock for their expiration checks.
inline const char *isolatedTimeServer() {
  static constexpr char broker[] = LAMP_MQTT_HOST;
#ifdef BOARD_NTP_SERVER
  static constexpr char server[] = BOARD_NTP_SERVER;
  if (!privateTestAddress(server, sizeof(server)-1)) return nullptr;
#else
  const char *server = broker;
#endif
  return privateTestAddress(broker, sizeof(broker)-1) ? server : nullptr;
}
#endif

inline uint32_t epoch() {
  const time_t now = time(nullptr);
  return now >= Guard::kMinimumEpoch && static_cast<uint64_t>(now) <= UINT32_MAX
      ? static_cast<uint32_t>(now) : 0;
}

inline bool validPrefix(const char *text) {
  const size_t n = strlen(text);
  return n && n <= 63 && text[0] != '/' && text[n-1] != '/' && !strstr(text, "//") &&
      strspn(text, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_/") == n;
}

inline void failed() {
  // Close TCP directly after any partial packet. The retained will handles loss.
  tls.stop();
  online = false;
  lastFailure = millis();
  retryDelay = !retryDelay ? 15000U : retryDelay >= 30000U ? 60000U : 30000U;
}

// Compare the parsed document directly to the receive buffer without a second
// payload allocation. Ignore whitespace only between tokens.
struct JsonMatch {
  const uint8_t *cursor, *end;
  bool quoted = false, escaped = false, matched = true;

  void skipSpace() {
    while (cursor != end && (*cursor == ' ' || *cursor == '\t' ||
                             *cursor == '\r' || *cursor == '\n')) ++cursor;
  }
  size_t write(uint8_t c) {
    if (!quoted) skipSpace();
    if (!matched || cursor == end || *cursor++ != c) {
      matched = false;
      return 0;
    }
    if (escaped) escaped = false;
    else if (c == '\\') escaped = true;
    else if (c == '"') quoted = !quoted;
    return 1;
  }
  size_t write(const uint8_t *data, size_t size) {
    size_t i = 0;
    while (i < size && write(data[i])) ++i;
    return i;
  }
};

inline bool canonical(const JsonDocument &doc, const uint8_t *input, size_t size) {
  JsonMatch check{input, input + size};
  serializeJson(doc, check);
  check.skipSpace();
  return check.matched && !check.quoted && check.cursor == check.end;
}

inline void receive(char *topic, uint8_t *bytes, unsigned count) {
  if (!online || !topic || strcmp(topic, commandTopic) || !bytes || !count ||
      count > 512 || memchr(bytes, 0, count) || ESP.getFreeHeap() < 6500 ||
      ESP.getMaxFreeBlockSize() < 2500) return;
  JsonDocument doc;
  if (deserializeJson(doc, static_cast<const uint8_t *>(bytes), count,
                      DeserializationOption::NestingLimit(3)) ||
      !doc.is<JsonObject>() || !canonical(doc, bytes, count)) return;
  auto text = [&doc](const char *key) -> const char * {
    const auto value = doc[key].as<JsonString>();
    return value.c_str() && strlen(value.c_str()) == value.size() ? value.c_str() : nullptr;
  };
  const char *action = text("command"), *request = text("request_id");
  if (!action || (strcmp(action, "on") && strcmp(action, "off") &&
                  strcmp(action, "toggle") && strcmp(action, "get")) ||
      !doc["lamp_id"].is<uint8_t>() || !doc["expires_at"].is<uint32_t>() ||
      !doc["revision"].is<uint32_t>() || doc["revision"].as<uint32_t>() != lampCatalogRevision() ||
      !BoardCore::PeerCompatibility::appAllowed(text("client_version"))) return;
  const uint8_t id = doc["lamp_id"].as<uint8_t>();
  if (id < 1 || id > 4) return;
  // Even get uses the same addressed, replay-protected command envelope.
  if (guard.admit(action, text("board_id"), text("boot_id"), request,
                  doc["expires_at"].as<uint32_t>(), epoch(), millis()) !=
      BoardCore::CloudCommand::Result::Allowed) return;
  const bool accepted = dispatchLamp(id, action);
  changed = true;
  char destination[144], result[256];
  snprintf(destination, sizeof(destination), "%s/%s/event", LAMP_MQTT_TOPIC, board);
  const int n = snprintf(result, sizeof(result),
      "{\"type\":\"command-result\",\"request_id\":\"%s\",\"board_id\":\"%s\","
      "\"boot_id\":\"%s\",\"lamp_id\":%u,\"accepted\":%s}",
      request, board, boot, static_cast<unsigned>(id), accepted ? "true" : "false");
  if (n <= 0 || size_t(n) >= sizeof(result) || !client.publish(destination, result, false)) failed();
}

inline bool status() {
  if (ESP.getFreeHeap() < 6000 || ESP.getMaxFreeBlockSize() < 2500) return false;
  char destination[144], identity[144];
  snprintf(destination, sizeof(destination), "%s/%s/status", LAMP_MQTT_TOPIC, board);
  snprintf(identity, sizeof(identity), "{\"board_id\":\"%s\",\"boot_id\":\"%s\",\"state\":", board, boot);
  const String state = lampList();
  if (!state.length() || state.length() > 2048 || state[0] != '{' || state[state.length()-1] != '}') return false;
  const size_t head = strlen(identity);
  return client.beginPublish(destination, head + state.length() + 1, true) &&
      client.write(reinterpret_cast<const uint8_t *>(identity), head) == head &&
      client.write(reinterpret_cast<const uint8_t *>(state.c_str()), state.length()) == state.length() &&
      client.write(reinterpret_cast<const uint8_t *>("}"), 1) == 1 && client.endPublish() == 1;
}
} // namespace LampMqtt

inline void lampMqttBegin(const char *boardId, const char *bootId) {
  using namespace LampMqtt;
  ready = online = false;
  tls.stop();
  if (!guard.setIdentity(boardId, bootId) || !validPrefix(LAMP_MQTT_TOPIC) ||
      !*LAMP_MQTT_HOST || !*LAMP_MQTT_USER || !*LAMP_MQTT_PASSWORD ||
      !client.setBufferSize(768)) return;
  if (!tls.setSSLVersion(BR_TLS12, BR_TLS12)) return;
#if BOARD_INSECURE_MQTT_NO_VERIFY
  if (!isolatedTimeServer()) return;
  tls.setInsecure();
#else
  static BearSSL::X509List trust(caPem);
  if (!trust.getCount()) return;
  tls.setTrustAnchors(&trust);
#endif
  strcpy(board, boardId);
  strcpy(boot, bootId);
  snprintf(commandTopic, sizeof(commandTopic), "%s/%s/command", LAMP_MQTT_TOPIC, board);
  snprintf(availability, sizeof(availability), "%s/%s/availability", LAMP_MQTT_TOPIC, board);
  tls.setBufferSizes(4096, 512);
  client.setClient(tls);
  client.setServer(LAMP_MQTT_HOST, LAMP_MQTT_PORT);
  client.setKeepAlive(20);
  client.setSocketTimeout(3);
  client.setCallback(receive);
  retryDelay = 0;
  ready = true;
}

inline bool lampMqttConnected() {
  return LampMqtt::online && LampMqtt::client.connected();
}

inline void lampMqttService() {
  using namespace LampMqtt;
  if (!ready) return;
  if (WiFi.status() != WL_CONNECTED || !epoch()) {
    if (online) failed();
    return;
  }
  if (!online) {
    if (uint32_t(millis() - lastFailure) < retryDelay) return;
    // Keep the ESP8266 TLS admission reserve used by the shared firmware
    // downloader. Check fragmentation separately from aggregate free bytes.
    if (ESP.getFreeHeap() < 18000 || ESP.getMaxFreeBlockSize() < 7000 ||
        !client.connect(board, LAMP_MQTT_USER, LAMP_MQTT_PASSWORD, availability, 0, true, "offline") ||
        !client.subscribe(commandTopic)) {
      failed();
      return;
    }
    // The status owner reads lampMqttConnected() while preparing this snapshot.
    online = true;
    if (!status() || !client.publish(availability, "online", true)) {
      failed();
      return;
    }
    retryDelay = 0;
    lastStatus = millis();
    changed = false;
    return;
  }
  if (!client.loop()) {
    if (online) failed();
    return;
  }
  if (online && (changed || uint32_t(millis() - lastStatus) >= 15000U)) {
    if (!status()) { failed(); return; }
    lastStatus = millis();
    changed = false;
  }
}
#endif
