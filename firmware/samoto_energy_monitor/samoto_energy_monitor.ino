#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <cstring>
#include <esp_system.h>

#include "energy_settings.hpp"
#include "pzem_protocol.hpp"

namespace {

constexpr unsigned kBaud = 9600;
constexpr unsigned kConsoleBaud = 115200;
constexpr int8_t kConsoleRx = 3;
constexpr int8_t kConsoleTx = 1;
constexpr uint32_t kPollMs = 5000;
constexpr uint32_t kReplyTimeoutMs = 220;
constexpr uint32_t kHealthLogMs = 60000;

uint32_t lastPoll = 0;
uint32_t lastHealthLog = 0;
bool pollImmediately = true;

#if !ENERGY_DEBUG_SERIAL_ONLY
constexpr uint32_t kReconnectMs = 5000;
constexpr bool kNetworkConfigured = ENERGY_WIFI_SSID[0] != '\0' && ENERGY_MQTT_HOST[0] != '\0';

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
char onlineTopic[80];
uint32_t lastMqttAttempt = 0;
uint32_t lastWifiLog = 0;
uint32_t mqttConnections = 0;
wl_status_t lastWifiStatus = WL_NO_SHIELD;
bool mqttOnline = false;
#endif

struct PzemReply {
    uint8_t frame[25] = {};
    size_t size = 0;
    const char* error = nullptr;
};

void startConsole() {
    Serial.begin(kConsoleBaud, SERIAL_8N1, kConsoleRx, kConsoleTx);
    Serial.setDebugOutput(false);
}

PzemReply readPzem(HardwareSerial& port, energy::Read request, uint8_t address,
                   int8_t direction = -1) {
    PzemReply reply;
    for (uint8_t i = 0; i < 64 && port.available(); ++i) port.read();
    if (port.available()) {
        reply.error = "rx_busy";
        return reply;
    }

    uint8_t tx[8];
    energy::buildRequest(request, address, tx);
    if (direction >= 0) {
        digitalWrite(direction, HIGH);
        delayMicroseconds(100);
    }
    const size_t written = port.write(tx, sizeof(tx));
    port.flush();
    if (direction >= 0) digitalWrite(direction, LOW);
    if (written != sizeof(tx)) {
        reply.error = "write_failed";
        return reply;
    }

    const size_t expected = 5u + 2u * energy::registerCount(request);
    const uint32_t started = millis();
    while (millis() - started < kReplyTimeoutMs && reply.size < expected) {
        const int byte = port.read();
        if (byte < 0) {
            delay(1);
            continue;
        }
        reply.frame[reply.size++] = static_cast<uint8_t>(byte);
        if (reply.size == 5 && reply.frame[1] == (energy::function(request) | 0x80)) {
            reply.error = "modbus_exception_frame";
            return reply;
        }
    }
    if (reply.size != expected) {
        reply.error = reply.size == 0 ? "timeout" : "short_frame";
        return reply;
    }
    delay(5);
    if (port.available()) reply.error = "extra_data";
    return reply;
}

void publish(const char* channel, const char* payload) {
#if ENERGY_DEBUG_SERIAL_ONLY
    (void)channel;
    (void)payload;
    return;
#else
    char topic[80];
    const int size = std::snprintf(topic, sizeof(topic), "%s/%s", kMqttPrefix, channel);
    if (size <= 0 || size >= static_cast<int>(sizeof(topic))) {
        Serial.printf("[MQTT] Topic too long for channel %s\n", channel);
        return;
    }
    if (!mqtt.publish(topic, payload, false)) {
        Serial.printf("[MQTT] Publish failed topic=%s rc=%d\n", topic, mqtt.state());
    }
#endif
}

void publishPzemError(const char* channel, uint8_t address, energy::Read request,
                      const PzemReply& reply, const char* reason, const char* fallbackDetail) {
    const char* detail = reply.error;
    if (!detail) detail = energy::responseError(reply.frame, reply.size, address, request);
    if (!detail) detail = fallbackDetail;

    const unsigned expected = 5u + 2u * energy::registerCount(request);
    Serial.printf("[PZEM] %s addr=0x%02X func=0x%02X rx=%u/%u reason=%s detail=%s",
                  channel, static_cast<unsigned>(address),
                  static_cast<unsigned>(energy::function(request)),
                  static_cast<unsigned>(reply.size), expected, reason, detail);
    if (reply.size > 0) {
        Serial.print(" frame=");
        for (size_t i = 0; i < reply.size; ++i) {
            Serial.printf("%02X", static_cast<unsigned>(reply.frame[i]));
        }
    }
    Serial.println();

    char payload[80];
    const int size = std::snprintf(payload, sizeof(payload), "{\"ok\":false,\"reason\":\"%s\"}", reason);
    if (size > 0 && size < static_cast<int>(sizeof(payload))) publish(channel, payload);
}

void publishAc(const PzemReply& reply, const char* channel, uint8_t address) {
    energy::Sample sample;
    if (reply.error || !energy::decodeAc(reply.frame, reply.size, address, sample)) {
        publishPzemError(channel, address, energy::Read::Ac, reply, "invalid_read", "out_of_range");
        return;
    }
    char payload[192];
    const int size = energy::encodeAc(sample, payload, sizeof(payload));
    if (size > 0 && size < static_cast<int>(sizeof(payload))) {
        Serial.printf("[PZEM] %s addr=0x%02X %s\n", channel, static_cast<unsigned>(reply.frame[0]), payload);
        publish(channel, payload);
    }
}

void publishLoad() {
    if (ENERGY_ENABLE_LOAD == 0) {
        publish("load", "{\"ok\":false,\"reason\":\"disabled\"}");
        return;
    }
    // UART0 returns to USB before logging the optional load reading.
    Serial.flush(true);
    Serial.end();
    Serial.begin(kBaud, SERIAL_8N1, kLoadRx, kLoadTx);
    Serial.setDebugOutput(false);
    const PzemReply reply = readPzem(Serial, energy::Read::Ac, ENERGY_LOAD_ADDR);
    Serial.end();
    startConsole();
    publishAc(reply, "load", ENERGY_LOAD_ADDR);
}

#if ENERGY_ENABLE_PV
const char* readPv(energy::Sample& sample, PzemReply& reply, energy::Read& request) {
    request = energy::Read::PvShunt;
    if (!Serial2) {
        reply.error = "uart_unavailable";
        return "shunt_unreadable";
    }
    reply = readPzem(Serial2, request, ENERGY_PV_ADDR, kPvDirection);
    if (reply.error || !energy::validResponse(reply.frame, reply.size, ENERGY_PV_ADDR, request)) {
        return "shunt_unreadable";
    }
    if (!energy::is100AmpShunt(reply.frame, reply.size, ENERGY_PV_ADDR)) return "shunt_mismatch";

    request = energy::Read::Pv;
    reply = readPzem(Serial2, request, ENERGY_PV_ADDR, kPvDirection);
    if (reply.error || !energy::decodePv(reply.frame, reply.size, ENERGY_PV_ADDR, sample)) {
        return "invalid_read";
    }
    if (sample.voltageV > ENERGY_PV_DESIGN_VOC_V) return "above_design_voc";
    return nullptr;
}
#endif

void publishPv() {
#if ENERGY_ENABLE_PV
    energy::Sample sample;
    PzemReply reply;
    energy::Read request = energy::Read::PvShunt;
    const char* reason = readPv(sample, reply, request);
    if (reason) {
        const char* detail = std::strcmp(reason, "invalid_read") == 0 ? "out_of_range" : reason;
        if (std::strcmp(reason, "above_design_voc") == 0) {
            Serial.printf("[PZEM] pv measured=%.2fV design_voc=%uV\n",
                          sample.voltageV, static_cast<unsigned>(ENERGY_PV_DESIGN_VOC_V));
        }
        publishPzemError("pv", ENERGY_PV_ADDR, request, reply, reason, detail);
        return;
    }
    char payload[192];
    const int encoded = energy::encodePv(sample, payload, sizeof(payload));
    if (encoded > 0 && encoded < static_cast<int>(sizeof(payload))) {
        Serial.printf("[PZEM] pv addr=0x%02X %s\n", static_cast<unsigned>(reply.frame[0]), payload);
        publish("pv", payload);
    }
#else
    publish("pv", "{\"ok\":false,\"reason\":\"disabled\"}");
#endif
}

#if !ENERGY_DEBUG_SERIAL_ONLY
void publishConnectivityDiscovery() {
    char topic[96];
    const int topicSize = std::snprintf(topic, sizeof(topic),
        "homeassistant/binary_sensor/%s/connectivity/config", kDeviceId);
    char payload[640];
    const int payloadSize = std::snprintf(payload, sizeof(payload),
        "{\"name\":\"Koneksi monitor\",\"unique_id\":\"%s_connectivity\","
        "\"default_entity_id\":\"binary_sensor.%s_connectivity\","
        "\"device_class\":\"connectivity\",\"entity_category\":\"diagnostic\","
        "\"state_topic\":\"%s\",\"payload_on\":\"online\",\"payload_off\":\"offline\","
        "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"%s\","
        "\"manufacturer\":\"Peacefair\",\"model\":\"PZEM-004T V3 / PZEM-017\"}}",
        kDeviceId, kDeviceId, onlineTopic, kDeviceId, kDeviceName);
    if (topicSize <= 0 || topicSize >= static_cast<int>(sizeof(topic)) ||
        payloadSize <= 0 || payloadSize >= static_cast<int>(sizeof(payload))) {
        Serial.println("[MQTT] Discovery config too long");
        return;
    }
    if (mqtt.publish(topic, payload, true)) {
        Serial.printf("[MQTT] Discovery published topic=%s (retained)\n", topic);
    } else {
        Serial.printf("[MQTT] Discovery publish failed topic=%s rc=%d\n", topic, mqtt.state());
    }
}

const char* wifiStatusText(wl_status_t status) {
    switch (status) {
        case WL_IDLE_STATUS: return "idle";
        case WL_NO_SSID_AVAIL: return "no_ssid";
        case WL_SCAN_COMPLETED: return "scan_completed";
        case WL_CONNECT_FAILED: return "connect_failed";
        case WL_CONNECTION_LOST: return "connection_lost";
        case WL_DISCONNECTED: return "disconnected";
        case WL_NO_SHIELD: return "no_shield";
        default: return "unknown";
    }
}

bool ensureWifi(uint32_t now) {
    const wl_status_t status = WiFi.status();
    const bool changed = status != lastWifiStatus;
    lastWifiStatus = status;
    if (status == WL_CONNECTED) {
        if (changed) {
            Serial.printf("[WiFi] Connected IP=%s RSSI=%d dBm\n",
                          WiFi.localIP().toString().c_str(), static_cast<int>(WiFi.RSSI()));
            lastMqttAttempt = 0;
        }
        return true;
    }

    if (mqttOnline) {
        Serial.println("[MQTT] Disconnected: Wi-Fi down");
        mqttOnline = false;
        wifiClient.stop();
    }
    if (changed || now - lastWifiLog >= kReconnectMs) {
        lastWifiLog = now;
        Serial.printf("[WiFi] Waiting for connection status=%d (%s)\n",
                      static_cast<int>(status), wifiStatusText(status));
    }
    return false;
}

const char* mqttStateText(int state) {
    switch (state) {
        case MQTT_CONNECTION_TIMEOUT: return "timeout";
        case MQTT_CONNECTION_LOST: return "connection_lost";
        case MQTT_CONNECT_FAILED: return "tcp_connect_failed";
        case MQTT_DISCONNECTED: return "disconnected";
        case MQTT_CONNECT_BAD_PROTOCOL: return "bad_protocol";
        case MQTT_CONNECT_BAD_CLIENT_ID: return "bad_client_id";
        case MQTT_CONNECT_UNAVAILABLE: return "broker_unavailable";
        case MQTT_CONNECT_BAD_CREDENTIALS: return "bad_credentials";
        case MQTT_CONNECT_UNAUTHORIZED: return "unauthorized";
        default: return "unknown";
    }
}

bool ensureMqtt(uint32_t now) {
    if (mqtt.connected() && mqtt.loop()) return true;
    if (mqttOnline) {
        mqttOnline = false;
        const int state = mqtt.state();
        Serial.printf("[MQTT] Disconnected rc=%d (%s)\n", state, mqttStateText(state));
    }
    if (lastMqttAttempt != 0 && now - lastMqttAttempt < kReconnectMs) return false;

    lastMqttAttempt = now;
    Serial.printf("[MQTT] Connecting to %s:%u client=%s\n",
                  ENERGY_MQTT_HOST, static_cast<unsigned>(ENERGY_MQTT_PORT), kClientId);
    if (!mqtt.connect(kClientId, ENERGY_MQTT_USER, ENERGY_MQTT_PASSWORD, onlineTopic, 0, true, "offline")) {
        const int state = mqtt.state();
        Serial.printf("[MQTT] Connect failed rc=%d (%s), retry interval=%lu ms\n",
                      state, mqttStateText(state), static_cast<unsigned long>(kReconnectMs));
        return false;
    }
    if (!mqtt.publish(onlineTopic, "online", true)) {
        Serial.printf("[MQTT] Publish failed topic=%s rc=%d\n", onlineTopic, mqtt.state());
        wifiClient.stop();
        return false;
    }

    mqttOnline = true;
    pollImmediately = true;
    ++mqttConnections;
    Serial.printf("[MQTT] Connected to %s:%u client=%s\n",
                  ENERGY_MQTT_HOST, static_cast<unsigned>(ENERGY_MQTT_PORT), kClientId);
    Serial.printf("[MQTT] Published %s=online (retained)\n", onlineTopic);
    publishConnectivityDiscovery();
    return true;
}
#endif

} // namespace

void setup() {
#if ENERGY_ENABLE_PV
    digitalWrite(kPvDirection, LOW);
    pinMode(kPvDirection, OUTPUT);
    digitalWrite(kPvDirection, LOW);
#endif
    startConsole();
    Serial.printf("[ENERGY] Monitor %s prefix=%s reset=%d\n",
                  kClientId, kMqttPrefix, static_cast<int>(esp_reset_reason()));
    Serial.printf("[PZEM] grid %s UART1 RX=%d TX=%d addr=0x%02X\n",
                  ENERGY_ENABLE_GRID ? "enabled" : "disabled", kGridRx, kGridTx,
                  static_cast<unsigned>(ENERGY_GRID_ADDR));
    Serial.printf("[PZEM] load %s RX=%d TX=%d addr=0x%02X\n",
                  ENERGY_ENABLE_LOAD ? "enabled" : "reserved", kLoadRx, kLoadTx,
                  static_cast<unsigned>(ENERGY_LOAD_ADDR));
#if ENERGY_ENABLE_PV
    Serial.printf("[PZEM] pv UART2 RX=%d TX=%d DE=%d addr=0x%02X design_voc=%uV\n",
                  kPvRx, kPvTx, kPvDirection, static_cast<unsigned>(ENERGY_PV_ADDR),
                  static_cast<unsigned>(ENERGY_PV_DESIGN_VOC_V));
    Serial2.begin(kBaud, SERIAL_8N2, kPvRx, kPvTx);
#else
    Serial.println("[PZEM] pv disabled");
#endif
    if (ENERGY_ENABLE_GRID) Serial1.begin(kBaud, SERIAL_8N1, kGridRx, kGridTx);

#if ENERGY_DEBUG_SERIAL_ONLY
    Serial.println("[DEBUG] ENERGY_DEBUG_SERIAL_ONLY=1: Wi-Fi & MQTT/HA disabled");
#else
    std::snprintf(onlineTopic, sizeof(onlineTopic), "%s/status", kMqttPrefix);

    if (!kNetworkConfigured) {
        Serial.printf("[CONFIG] Check energy_local.h: Wi-Fi SSID=%s MQTT host=%s\n",
                      ENERGY_WIFI_SSID[0] ? "set" : "missing", ENERGY_MQTT_HOST[0] ? "set" : "missing");
        return;
    }
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    Serial.println("[WiFi] Connecting");
    WiFi.begin(ENERGY_WIFI_SSID, ENERGY_WIFI_PASSWORD);
    mqtt.setServer(ENERGY_MQTT_HOST, ENERGY_MQTT_PORT);
    mqtt.setSocketTimeout(2);
    mqtt.setKeepAlive(15);
    if (!mqtt.setBufferSize(768)) Serial.println("[MQTT] Could not allocate discovery buffer");
#endif
}

void loop() {
    const uint32_t now = millis();
#if !ENERGY_DEBUG_SERIAL_ONLY
    if (!kNetworkConfigured || !ensureWifi(now)) {
        delay(50);
        return;
    }
    if (!ensureMqtt(now)) {
        delay(25);
        return;
    }
#endif

    if (now - lastHealthLog >= kHealthLogMs) {
        lastHealthLog = now;
#if ENERGY_DEBUG_SERIAL_ONLY
        Serial.printf("[HEALTH] uptime=%lus heap=%luB (serial-only debug)\n",
                      static_cast<unsigned long>(now / 1000UL),
                      static_cast<unsigned long>(ESP.getFreeHeap()));
#else
        Serial.printf("[HEALTH] uptime=%lus heap=%luB RSSI=%d dBm MQTT connections=%lu\n",
                      static_cast<unsigned long>(now / 1000UL),
                      static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<int>(WiFi.RSSI()),
                      static_cast<unsigned long>(mqttConnections));
#endif
    }
    if (pollImmediately || now - lastPoll >= kPollMs) {
        pollImmediately = false;
        lastPoll = now;
        if (ENERGY_ENABLE_GRID) {
            publishAc(readPzem(Serial1, energy::Read::Ac, ENERGY_GRID_ADDR), "grid", ENERGY_GRID_ADDR);
        } else {
            publish("grid", "{\"ok\":false,\"reason\":\"disabled\"}");
        }
        publishLoad();
        publishPv();
    }
    delay(10);
}
