#include <cassert>
#include <ctime>
#include <string>
#include <cstdint>

#ifdef TEST_DISABLED
#include "firmware/lampcontroller/LampMqtt.h"
int main() {
  lampMqttBegin(nullptr, nullptr);
  lampMqttService();
  assert(!lampMqttConnected());
}
#else
#define LAMP_MQTT_ENABLED 1
#if defined(TEST_PUBLIC_HOST)
#define LAMP_MQTT_HOST "192.0.2.1"
#elif BOARD_INSECURE_MQTT_NO_VERIFY
#define LAMP_MQTT_HOST "127.0.0.1"
#else
#define LAMP_MQTT_HOST "broker.invalid"
#endif
#define LAMP_MQTT_USER "fixture"
#define LAMP_MQTT_PASSWORD "synthetic-only"
#define LAMP_MQTT_TOPIC "fixture/lamps"
#ifdef TEST_PRIVATE_CLOCK
#define BOARD_NTP_SERVER "192.168.10.1"
#elif defined(TEST_PUBLIC_CLOCK)
#define BOARD_NTP_SERVER "pool.ntp.org"
#endif
#if !BOARD_INSECURE_MQTT_NO_VERIFY && !defined(TEST_MISSING_CA)
#define LAMP_MQTT_CA_PEM "stub-ca"
#endif
constexpr int WL_CONNECTED = 3;
struct {
  int state = WL_CONNECTED;
  int status() const { return state; }
} WiFi;
struct {
  unsigned heap = 30000;
  unsigned block = 8000;
  unsigned getFreeHeap() const { return heap; }
  unsigned getMaxFreeBlockSize() const { return block; }
} ESP;
#include "firmware/lampcontroller/LampMqtt.h"

static unsigned dispatches = 0;
static uint32_t revision = 0;
uint32_t lampCatalogRevision() { return revision; }
bool dispatchLamp(uint8_t id, const char *action) {
  ++dispatches;
  assert(id == 1 || id == 4);
  assert(!strcmp(action,"toggle") || !strcmp(action,"get"));
  return id == 1;
}
String lampList() {
  return lampMqttConnected() ? "{\"mqtt_connected\":true}" : "{\"mqtt_connected\":false}";
}
int main() {
  const char *boot = "0123456789abcdef0123456789abcdef";
  auto &mqtt = LampMqtt::client;
#if BOARD_INSECURE_MQTT_NO_VERIFY
  for (auto ip: {"10.0.0.1", "127.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.10.1"})
    assert(LampMqtt::privateTestAddress(ip, strlen(ip)));
  for (auto ip: {"", "192.0.2.1", "172.15.0.1", "172.32.0.1", "192.167.1.1", "169.254.1.1",
                 " 10.1.1.1", "10.1.1.1 ", "10.1.1.1:8883", "10.0.0.256", "10.1.01.1",
                 "10..1.1", "10.1.1.", "199999999.0.0.1", "+10.1.1.1", "10.-1.1.1",
                 "10.1.1", "10.1.1.2.3", "localhost", "::1", "broker.invalid"})
    assert(!LampMqtt::privateTestAddress(ip, strlen(ip)));
  constexpr char extra[] = "10.1.1.1\0more";
  assert(!LampMqtt::privateTestAddress(extra, sizeof(extra)-1));
#if defined(TEST_PUBLIC_HOST) || defined(TEST_PUBLIC_CLOCK)
  assert(!LampMqtt::isolatedTimeServer());
  lampMqttBegin("board", boot);
  lampMqttService();
  assert(!LampMqtt::tls.insecure && !mqtt.connectAttempts && !lampMqttConnected());
  return 0;
#elif defined(TEST_PRIVATE_CLOCK)
  assert(!strcmp(LampMqtt::isolatedTimeServer(), BOARD_NTP_SERVER));
#else
  assert(!strcmp(LampMqtt::isolatedTimeServer(), LAMP_MQTT_HOST));
#endif
#endif
  lampMqttBegin("board", "invalid");
  lampMqttService();
  assert(!mqtt.connectAttempts);
  LampMqtt::tls.allowTLS = false;
  lampMqttBegin("board", boot);
  lampMqttService();
  assert(!mqtt.connectAttempts);
  LampMqtt::tls.allowTLS = true;
  lampMqttBegin("board", boot);
  assert(LampMqtt::tls.tls12);
  assert(LampMqtt::tls.verified == !BOARD_INSECURE_MQTT_NO_VERIFY);
  assert(LampMqtt::tls.insecure == bool(BOARD_INSECURE_MQTT_NO_VERIFY));
  cloudTestMillis = UINT32_MAX - 1000;
  ESP.heap = 17999;
  lampMqttService();
  assert(!mqtt.connectAttempts);
  ESP.heap = 18000;
  cloudTestMillis += 15000;
  mqtt.subscribeResult = false;
  lampMqttService();
  assert(mqtt.connectAttempts == 1 && !lampMqttConnected());
  mqtt.subscribeResult = true;
  cloudTestMillis += 29999;
  lampMqttService();
  assert(mqtt.connectAttempts == 1);
  cloudTestMillis++;
  lampMqttService();
  assert(mqtt.connectAttempts == 2 && lampMqttConnected());
  assert(mqtt.packets.size() == 2 && mqtt.packets[0].topic == "fixture/lamps/board/status");
  assert(mqtt.packets[0].retained && mqtt.packets[0].payload.find("\"mqtt_connected\":true") != String::npos);
  assert(mqtt.packets[1].payload == "online" && mqtt.packets[1].retained);
  const uint32_t now = static_cast<uint32_t>(time(nullptr));
  const std::string deadline = std::to_string(now + 45);
  auto command = [&](std::string value) {
    mqtt.callback(LampMqtt::commandTopic, reinterpret_cast<uint8_t *>(value.data()), value.size());
  };
  const std::string envelope = std::string("{\"board_id\":\"board\",\"boot_id\":\"") + boot +
      "\", \"client_version\":\"0.2.8\",\"request_id\":\"first\",\"lamp_id\":1,"
      "\"command\":\"toggle\",\"revision\":0,\"expires_at\":" + deadline + "}";
  auto replace = [&](std::string from, std::string to) {
    auto input = envelope;
    return input.replace(input.find(from), from.size(), to);
  };
  command(envelope + "garbage");
  command(replace("toggle", "toggle\\u0000"));
  command(replace("toggle", "unknown"));
  command(replace("\"lamp_id\":1", "\"lamp_id\":4,\"lamp_id\":1"));
  command(replace("\"lamp_id\":1", "\"lamp_id\":5"));
  command(replace("\"lamp_id\":1", "\"lamp_id\":true"));
  command(replace("\"revision\":0,", ""));
  command(replace("\"revision\":0", "\"revision\":\"0\""));
  command(replace("\"revision\":0", "\"revision\":false"));
  command(replace("\"revision\":0", "\"revision\":1"));
  command(replace("0.2.8", "0.2.0"));
  command(replace("board\"", "other\""));
  command(replace(boot, "ffffffffffffffffffffffffffffffff"));
  command(replace(deadline, std::to_string(now - 1)));
  command(replace(deadline, std::to_string(now + 90)));
  command(replace(deadline, "\"" + deadline + "\""));
  mqtt.inject(envelope.c_str()); // Wrong topic.
  assert(!dispatches);
  command(" \t" + replace("\"lamp_id\":1", "\"note\":\"a \\\"quoted\\\" value\", \"lamp_id\":1") + "\n");
  command(envelope);
  assert(dispatches == 1 && mqtt.packets.back().payload.find("\"accepted\":true") != String::npos);
  lampMqttService();
  assert(mqtt.packets.back().topic == "fixture/lamps/board/status");
  WiFi.state = 0;
  lampMqttService();
  assert(!lampMqttConnected());
  WiFi.state = WL_CONNECTED;
  cloudTestMillis += 15000;
  lampMqttService();
  assert(lampMqttConnected());
  assert(mqtt.packets[mqtt.packets.size()-2].payload.find("\"mqtt_connected\":true") != String::npos);
  command(envelope);
  assert(dispatches == 1);
  auto disabled = replace("\"lamp_id\":1", "\"lamp_id\":4");
  disabled.replace(disabled.find("first"), 5, "next");
  command(disabled);
  command(disabled);
  assert(dispatches == 2 && mqtt.packets.back().payload.find("\"accepted\":false") != String::npos);
  ++revision;
  command(replace("first", "pending"));
  assert(dispatches == 2);
  auto updated = replace("\"revision\":0", "\"revision\":1");
  updated.replace(updated.find("first"), 5, "pending");
  command(updated);
  assert(dispatches == 3);
  mqtt.shortWriteLimit = 1;
  lampMqttService();
  assert(!lampMqttConnected());
  const auto count = mqtt.packets.size();
  cloudTestMillis += 15000;
  lampMqttService();
  assert(!lampMqttConnected() && mqtt.packets.size() == count);
  const auto attempts = mqtt.connectAttempts;
  ESP.block = 6999;
  cloudTestMillis += 30000;
  lampMqttService();
  assert(mqtt.connectAttempts == attempts);
  ESP.block = 7000;
  mqtt.shortWriteLimit = SIZE_MAX;
  cloudTestMillis += 60000;
  lampMqttService();
  assert(mqtt.connectAttempts == attempts + 1 && lampMqttConnected());
  puts("Lamp MQTT owner, admission, session, low-heap and timing checks passed");
}
#endif
