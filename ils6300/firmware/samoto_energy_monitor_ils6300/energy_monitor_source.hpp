#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <cstdlib>
#include <cstring>
#include <esp_system.h>

#include "energy_settings.hpp"
#include "pzem_protocol.hpp"
#include "serial_console.hpp"
#include "energy_console_codec.hpp"

#if !ENERGY_DEBUG_SERIAL_ONLY && ENERGY_ENABLE_OTA
#include <ArduinoOTA.h>
#endif

static SerialConsoleBuffer g_energy_console_buf;

static void energy_append_console_tee(const char* data, size_t len) {
    if (!data || len == 0u) return;
    g_energy_console_buf.append_bytes(data, len, millis());
}

template <typename SerialPortT>
class EnergyConsoleSerialTee : public Print {
public:
    explicit EnergyConsoleSerialTee(SerialPortT& hw) : hw_(hw) {}
    void begin(unsigned long baud) { hw_.begin(baud); }
    template <typename... Args>
    void begin(Args&&... args) { hw_.begin(static_cast<Args&&>(args)...); }
    void end() { hw_.end(); }
    void setDebugOutput(bool en) { hw_.setDebugOutput(en); }
    int available() { return hw_.available(); }
    int read() { return hw_.read(); }
    void flush() { hw_.flush(); }
    operator SerialPortT&() { return hw_; }

    size_t write(uint8_t b) override {
        const size_t n = hw_.write(b);
        const char ch = static_cast<char>(b);
        energy_append_console_tee(&ch, 1u);
        return n;
    }

    size_t write(const uint8_t* buf, size_t size) override {
        const size_t n = hw_.write(buf, size);
        if (buf && size > 0u) {
            energy_append_console_tee(reinterpret_cast<const char*>(buf), size);
        }
        return n;
    }

private:
    SerialPortT& hw_;
};

static EnergyConsoleSerialTee<decltype(::Serial)> g_energy_console_serial(::Serial);
#define Serial g_energy_console_serial

namespace {

constexpr char kSwVersion[] = "2.4.7";
constexpr unsigned kBaud = 9600;
constexpr unsigned kConsoleBaud = 115200;
constexpr int8_t kConsoleRx = 3;
constexpr int8_t kConsoleTx = 1;
constexpr uint32_t kPollMs = kPollMsCfg;
constexpr uint32_t kReplyTimeoutMs = kReplyTimeoutMsCfg;
constexpr uint32_t kHealthLogMs =
    (ENERGY_ENABLE_GRID == 0 && ENERGY_ENABLE_PV == 0 && ENERGY_ENABLE_LOAD == 0 && kHealthLogMsCfg > 15000UL)
        ? 15000UL
        : kHealthLogMsCfg;

uint32_t lastPoll = 0;
uint32_t lastHealthLog = 0;
bool pollImmediately = true;
bool rawLog = false;
bool autoLog = true;
bool loadDebug = false;
enum class Uart1Owner : uint8_t { NONE = 0, GRID, LOAD };
Uart1Owner uart1Owner = Uart1Owner::NONE;
int8_t uart1RxPin = -1;
int8_t uart1TxPin = -1;
bool gridPinsSwapped = false;
bool loadPinsSwapped = false;
bool pvUartReady = false;
bool pvPinsSwapped = false;
uint8_t pvFailStreak = 0;
uint32_t pvRecoveryCount = 0;
uint32_t pvLastRecoveryMs = 0;

inline int8_t activeGridRx() { return gridPinsSwapped ? kGridTx : kGridRx; }
inline int8_t activeGridTx() { return gridPinsSwapped ? kGridRx : kGridTx; }
inline int8_t activeLoadRx() { return loadPinsSwapped ? kLoadTx : kLoadRx; }
inline int8_t activeLoadTx() { return loadPinsSwapped ? kLoadRx : kLoadTx; }
inline int8_t activePvRx() { return pvPinsSwapped ? kPvTx : kPvRx; }
inline int8_t activePvTx() { return pvPinsSwapped ? kPvRx : kPvTx; }

#if !ENERGY_DEBUG_SERIAL_ONLY
constexpr uint32_t kReconnectMs = 5000;
constexpr bool kWifiConfigured = ENERGY_WIFI_SSID[0] != '\0';
constexpr bool kNetworkConfigured = kWifiConfigured && ENERGY_MQTT_HOST[0] != '\0';

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
char onlineTopic[80];
uint32_t lastMqttAttempt = 0;
uint32_t lastMqttConnectedMs = 0;
uint32_t lastWifiAttempt = 0;
uint32_t wifiBackoffMs = kReconnectMs;
uint8_t wifiFailCount = 0;
uint32_t lastWifiLog = 0;
uint32_t mqttConnections = 0;
wl_status_t lastWifiStatus = WL_NO_SHIELD;
bool mqttOnline = false;
bool maintUnlock = false;
uint32_t maintUnlockMs = 0;
size_t discCursor = 0;
uint32_t lastConsolePubMs = 0;
bool forceConsolePub = true;

struct EnergyMqttCmdItem {
    char suffix[32];
    char payload[64];
};
constexpr size_t kEnergyCmdQueueCap = 6u;
EnergyMqttCmdItem energyCmdQueue[kEnergyCmdQueueCap];
size_t energyCmdHead = 0;
size_t energyCmdTail = 0;
size_t energyCmdCount = 0;

void handleMqttCallback(char* topic, uint8_t* payload, unsigned int length) {
    if (!topic) return;
    static constexpr char kCmdInfix[] = "/cmd/";
    const size_t pfxLen = std::strlen(kMqttPrefix);
    if (std::strncmp(topic, kMqttPrefix, pfxLen) != 0) return;
    if (std::strncmp(topic + pfxLen, kCmdInfix, sizeof(kCmdInfix) - 1u) != 0) return;
    const char* suffix = topic + pfxLen + (sizeof(kCmdInfix) - 1u);
    if (!suffix[0]) return;
    if (energyCmdCount >= kEnergyCmdQueueCap) return;

    const size_t slen = std::strlen(suffix);
    EnergyMqttCmdItem& slot = energyCmdQueue[energyCmdTail];
    if (slen >= sizeof(slot.suffix)) return;
    std::memcpy(slot.suffix, suffix, slen + 1u);

    const size_t plen = (length < (sizeof(slot.payload) - 1u))
        ? static_cast<size_t>(length)
        : (sizeof(slot.payload) - 1u);
    if (payload && plen > 0u) std::memcpy(slot.payload, payload, plen);
    slot.payload[plen] = '\0';

    energyCmdTail = (energyCmdTail + 1u) % kEnergyCmdQueueCap;
    energyCmdCount++;
}

uint32_t maintRemainingSeconds(uint32_t now) {
    if (!maintUnlock) return 0u;
    const uint32_t elapsed = now - maintUnlockMs;
    if (elapsed >= ENERGY_MAINT_UNLOCK_TIMEOUT_MS) return 0u;
    return (ENERGY_MAINT_UNLOCK_TIMEOUT_MS - elapsed + 999UL) / 1000UL;
}

#if ENERGY_ENABLE_OTA
bool otaInitialized = false;
bool otaInProgress = false;
uint8_t lastOtaPct = 255;

void ensureOta() {
    if (otaInitialized) return;
    ArduinoOTA.setPort(ENERGY_OTA_PORT);
    ArduinoOTA.setHostname(kClientId);
    if (ENERGY_OTA_PASSWORD[0] != '\0') {
        ArduinoOTA.setPassword(ENERGY_OTA_PASSWORD);
    }
    ArduinoOTA.onStart([]() {
        otaInProgress = true;
        lastOtaPct = 255;
        const char* kind = (ArduinoOTA.getCommand() == U_FLASH) ? "sketch" : "filesystem";
        Serial.printf("\n[OTA] Start updating %s (%s)\n", kind, kClientId);
    });
    ArduinoOTA.onEnd([]() {
        otaInProgress = false;
        Serial.println("\n[OTA] End (rebooting...)");
        Serial.flush();
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        if (total == 0) return;
        const uint8_t pct = static_cast<uint8_t>((progress * 100u) / total);
        if (pct / 10u != lastOtaPct / 10u || pct == 100u) {
            lastOtaPct = pct;
            Serial.printf("[OTA] Progress: %u%%\n", static_cast<unsigned>(pct));
        }
    });
    ArduinoOTA.onError([](ota_error_t error) {
        otaInProgress = false;
        const char* msg = "unknown";
        if (error == OTA_AUTH_ERROR) msg = "auth_failed";
        else if (error == OTA_BEGIN_ERROR) msg = "begin_failed";
        else if (error == OTA_CONNECT_ERROR) msg = "connect_failed";
        else if (error == OTA_RECEIVE_ERROR) msg = "receive_failed";
        else if (error == OTA_END_ERROR) msg = "end_failed";
        Serial.printf("[OTA] Error[%u]: %s\n", static_cast<unsigned>(error), msg);
    });
    ArduinoOTA.begin();
    otaInitialized = true;
    Serial.printf("[OTA] Ready host=%s.local ip=%s port=%u auth=%s\n",
                  kClientId,
                  WiFi.localIP().toString().c_str(),
                  static_cast<unsigned>(ENERGY_OTA_PORT),
                  ENERGY_OTA_PASSWORD[0] != '\0' ? "set" : "open");
}
#endif
#endif

inline bool isOtaActive() {
#if !ENERGY_DEBUG_SERIAL_ONLY && ENERGY_ENABLE_OTA
    return otaInProgress;
#else
    return false;
#endif
}

inline void yieldServices(uint32_t waitMs = 1) {
#if !ENERGY_DEBUG_SERIAL_ONLY
    if (kWifiConfigured && WiFi.status() == WL_CONNECTED) {
#if ENERGY_ENABLE_OTA
        if (otaInitialized) ArduinoOTA.handle();
#endif
        if (mqttOnline) mqtt.loop();
    }
#endif
    if (waitMs > 0) delay(waitMs);
    else yield();
}

struct PzemReply {
    uint8_t frame[25] = {};
    size_t size = 0;
    uint32_t rttMs = 0;
    const char* error = nullptr;
};

struct ChannelDiag {
    uint32_t okCount = 0;
    uint32_t errCount = 0;
    uint32_t timeoutCount = 0;
    uint32_t crcErrCount = 0;
    uint32_t otherErrCount = 0;
    uint32_t lastPollMs = 0;
    uint32_t lastOkMs = 0;
    uint32_t lastRttMs = 0;
    uint8_t lastAddr = 0;
    char lastReason[24] = "idle";
    char lastDetail[24] = "none";
    char lastTxHex[32] = "";
    char lastRxHex[80] = "";
    bool hasValid = false;
    energy::Sample lastSample{};
    uint16_t lastAlarm = 0;
    uint16_t lastOvAlarm = 0;
    uint16_t lastUvAlarm = 0;
    bool hasShunt = false;
    uint16_t lastShuntCode = 0;
};

ChannelDiag gridDiag;
ChannelDiag pvDiag;
ChannelDiag loadDiag;

void copyText(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::snprintf(dst, dstSize, "%s", src);
}

uint32_t ageMs(uint32_t now, uint32_t stamp) {
    return stamp == 0 ? 0 : (now - stamp);
}

void startConsole() {
    Serial.begin(kConsoleBaud, SERIAL_8N1, kConsoleRx, kConsoleTx);
    Serial.setDebugOutput(false);
}

void selectUart1(Uart1Owner target) {
    const int8_t rxPin = (target == Uart1Owner::LOAD) ? activeLoadRx() : activeGridRx();
    const int8_t txPin = (target == Uart1Owner::LOAD) ? activeLoadTx() : activeGridTx();
    if (uart1Owner == target && Serial1 && uart1RxPin == rxPin && uart1TxPin == txPin) {
        return;
    }
    const int8_t prevTxPin = uart1TxPin;
    pinMode(rxPin, INPUT_PULLUP);
    if (!Serial1) {
        pinMode(txPin, OUTPUT);
        digitalWrite(txPin, HIGH);
        Serial1.begin(kBaud, SERIAL_8N1, rxPin, txPin);
    } else {
        Serial1.flush();
        pinMode(txPin, OUTPUT);
        digitalWrite(txPin, HIGH);
        if (!Serial1.setPins(rxPin, txPin)) {
            Serial1.end();
            Serial1.begin(kBaud, SERIAL_8N1, rxPin, txPin);
        }
    }
    if (prevTxPin >= 0 && prevTxPin != txPin && prevTxPin != rxPin) {
        pinMode(prevTxPin, OUTPUT);
        digitalWrite(prevTxPin, HIGH);
    }
    delay(4);
    while (Serial1.available()) Serial1.read();
    uart1Owner = target;
    uart1RxPin = rxPin;
    uart1TxPin = txPin;
}

void ensureGridUart() {
    selectUart1(Uart1Owner::GRID);
}

void ensureLoadUart() {
    selectUart1(Uart1Owner::LOAD);
}

void ensurePvUart() {
    if (kPvDirection >= 0) {
        pinMode(kPvDirection, OUTPUT);
        digitalWrite(kPvDirection, LOW);
    }
    if (pvUartReady) return;
    pinMode(activePvRx(), INPUT_PULLUP);
    pinMode(activePvTx(), OUTPUT);
    digitalWrite(activePvTx(), HIGH);
    Serial2.begin(kBaud, SERIAL_8N2, activePvRx(), activePvTx());
    pvUartReady = true;
}

void pvNoteFailure() {
    if (pvFailStreak < 255u) ++pvFailStreak;
    const uint32_t now = millis();
    if (pvFailStreak < 2u) return;
    if (pvLastRecoveryMs != 0u && now - pvLastRecoveryMs < 30000u) return;
    pvFailStreak = 0;
    pvLastRecoveryMs = now;
    ++pvRecoveryCount;
    while (Serial2.available()) Serial2.read();
    Serial2.end();
    pvUartReady = false;
    pinMode(activePvRx(), INPUT_PULLUP);
    pinMode(activePvTx(), OUTPUT);
    digitalWrite(activePvTx(), LOW);
    delay(5);
    digitalWrite(activePvTx(), HIGH);
    delay(5);
    ensurePvUart();
    if (autoLog) {
        Serial.printf("[PZEM] pv auto-recovery #%lu UART2 RX=%d TX=%d\n",
                      static_cast<unsigned long>(pvRecoveryCount),
                      activePvRx(), activePvTx());
    }
}

struct AsyncPzemTx {
    bool active = false;
    HardwareSerial* port = nullptr;
    energy::Read request = energy::Read::Ac;
    uint8_t address = 0;
    int8_t direction = -1;
    ChannelDiag* diag = nullptr;
    size_t expected = 0;
    uint32_t startedMs = 0;
    PzemReply reply;
};

bool beginPzemTx(HardwareSerial& port, energy::Read request, uint8_t address,
                 int8_t direction, ChannelDiag* diag, bool forceRawLog,
                 AsyncPzemTx& txOut) {
    txOut = AsyncPzemTx{};
    txOut.port = &port;
    txOut.request = request;
    txOut.address = address;
    txOut.direction = direction;
    txOut.diag = diag;
    txOut.expected = 5u + 2u * energy::registerCount(request);

    for (uint8_t i = 0; i < 64 && port.available(); ++i) port.read();
    if (port.available()) {
        txOut.reply.error = "rx_busy";
        return false;
    }

    uint8_t tx[8];
    energy::buildRequest(request, address, tx);
    char txHex[32];
    energy::formatHexFrame(tx, sizeof(tx), txHex, sizeof(txHex));
    if (diag) copyText(diag->lastTxHex, sizeof(diag->lastTxHex), txHex);
    if (rawLog || forceRawLog) {
        Serial.printf("[RAW TX] %s\n", txHex);
    }

    if (direction >= 0) {
        digitalWrite(direction, HIGH);
        delayMicroseconds(100);
    }
    const uint32_t started = millis();
    const size_t written = port.write(tx, sizeof(tx));
    port.flush();
    if (direction >= 0) digitalWrite(direction, LOW);
    if (written != sizeof(tx)) {
        txOut.reply.rttMs = millis() - started;
        txOut.reply.error = "write_failed";
        return false;
    }

    // Buang hanya byte noise turnaround (0xFF/0x00) tanpa membuang awal respons Modbus
    const uint32_t noiseStart = millis();
    while (millis() - noiseStart < 2u) {
        if (port.available()) {
            const int b = port.peek();
            if (b == 0xFF || b == 0x00) {
                port.read();
                continue;
            }
            break;
        }
        yield();
    }

    txOut.startedMs = started;
    txOut.active = true;
    return true;
}

void finishPzemTx(AsyncPzemTx& tx, bool forceRawLog) {
    tx.active = false;
    char rxHex[80];
    energy::formatHexFrame(tx.reply.frame, tx.reply.size, rxHex, sizeof(rxHex));
    if (tx.diag) {
        copyText(tx.diag->lastRxHex, sizeof(tx.diag->lastRxHex), rxHex[0] ? rxHex : "<none>");
        tx.diag->lastRttMs = tx.reply.rttMs;
    }
    if (rawLog || forceRawLog) {
        Serial.printf("[RAW RX] (%uB, %lums) %s\n",
                      static_cast<unsigned>(tx.reply.size),
                      static_cast<unsigned long>(tx.reply.rttMs),
                      rxHex[0] ? rxHex : "<none>");
    }
}

bool stepPzemRx(AsyncPzemTx& tx, bool forceRawLog) {
    if (!tx.active) return true;
    HardwareSerial& port = *tx.port;
    while (port.available() && tx.reply.size < tx.expected) {
        const int byte = port.read();
        if (byte < 0) break;
        tx.reply.frame[tx.reply.size++] = static_cast<uint8_t>(byte);
        if (tx.reply.size == 5 && tx.reply.frame[1] == (energy::function(tx.request) | 0x80)) {
            tx.reply.error = "modbus_exception_frame";
            break;
        }
    }
    const bool timedOut = (millis() - tx.startedMs >= kReplyTimeoutMs);
    if (!tx.reply.error && tx.reply.size < tx.expected && !timedOut) {
        return false;
    }
    tx.reply.rttMs = millis() - tx.startedMs;
    if (!tx.reply.error && tx.reply.size != tx.expected) {
        tx.reply.error = tx.reply.size == 0 ? "timeout" : "short_frame";
    }
    if (!tx.reply.error) {
        delay(5);
        if (port.available()) tx.reply.error = "extra_data";
    }
    finishPzemTx(tx, forceRawLog);
    return true;
}

PzemReply readPzem(HardwareSerial& port, energy::Read request, uint8_t address,
                   int8_t direction = -1, ChannelDiag* diag = nullptr,
                   bool forceRawLog = false) {
    AsyncPzemTx tx;
    if (!beginPzemTx(port, request, address, direction, diag, forceRawLog, tx)) {
        return tx.reply;
    }
    while (!stepPzemRx(tx, forceRawLog)) {
        yieldServices(1);
    }
    return tx.reply;
}

void publish(const char* channel, const char* payload) {
#if ENERGY_DEBUG_SERIAL_ONLY
    (void)channel;
    (void)payload;
    return;
#else
    if (!mqttOnline) return;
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

void recordError(ChannelDiag& diag, uint8_t address, const char* reason, const char* detail) {
    diag.errCount++;
    diag.lastPollMs = millis();
    diag.lastAddr = address;
    copyText(diag.lastReason, sizeof(diag.lastReason), reason);
    copyText(diag.lastDetail, sizeof(diag.lastDetail), detail);
    if (std::strcmp(detail, "timeout") == 0) {
        diag.timeoutCount++;
    } else if (std::strcmp(detail, "crc") == 0) {
        diag.crcErrCount++;
    } else {
        diag.otherErrCount++;
    }
}

void recordSuccess(ChannelDiag& diag, uint8_t address, const energy::Sample& sample, uint32_t rttMs) {
    const uint32_t now = millis();
    diag.okCount++;
    diag.lastPollMs = now;
    diag.lastOkMs = now;
    diag.lastRttMs = rttMs;
    diag.lastAddr = address;
    diag.hasValid = true;
    diag.lastSample = sample;
    copyText(diag.lastReason, sizeof(diag.lastReason), "ok");
    copyText(diag.lastDetail, sizeof(diag.lastDetail), "ok");
}

void publishPzemError(const char* channel, ChannelDiag& diag, uint8_t address, energy::Read request,
                      const PzemReply& reply, const char* reason, const char* fallbackDetail,
                      bool emitMqtt, bool forceConsole) {
    const char* detail = reply.error;
    if (!detail) detail = energy::responseError(reply.frame, reply.size, address, request);
    if (!detail) detail = fallbackDetail;

    recordError(diag, address, reason, detail);

    if (autoLog || forceConsole) {
        const unsigned expected = 5u + 2u * energy::registerCount(request);
        Serial.printf("[PZEM] %s addr=0x%02X func=0x%02X rx=%u/%u rtt=%lums reason=%s detail=%s",
                      channel, static_cast<unsigned>(address),
                      static_cast<unsigned>(energy::function(request)),
                      static_cast<unsigned>(reply.size), expected,
                      static_cast<unsigned long>(reply.rttMs),
                      reason, detail);
        if (reply.size > 0) {
            Serial.print(" frame=");
            for (size_t i = 0; i < reply.size; ++i) {
                Serial.printf("%02X", static_cast<unsigned>(reply.frame[i]));
            }
        }
        Serial.println();
    }

    if (emitMqtt) {
        char payload[80];
        const int size = std::snprintf(payload, sizeof(payload), "{\"ok\":false,\"reason\":\"%s\"}", reason);
        if (size > 0 && size < static_cast<int>(sizeof(payload))) publish(channel, payload);
    }
}

void publishAc(const PzemReply& reply, const char* channel, ChannelDiag& diag,
               uint8_t address, bool emitMqtt, bool forceConsole = false, float ctScale = 1.0f) {
    energy::Sample sample;
    if (reply.error || !energy::decodeAc(reply.frame, reply.size, address, sample)) {
        publishPzemError(channel, diag, address, energy::Read::Ac, reply,
                         "invalid_read", "out_of_range", emitMqtt, forceConsole);
        return;
    }
    energy::applyAcScale(sample, ctScale);
    recordSuccess(diag, reply.frame[0], sample, reply.rttMs);
    diag.lastAlarm = energy::decodeAcAlarm(reply.frame, reply.size);

    char payload[192];
    const int size = energy::encodeAc(sample, payload, sizeof(payload));
    if (size > 0 && size < static_cast<int>(sizeof(payload))) {
        if (autoLog || forceConsole) {
            Serial.printf("[PZEM] %s addr=0x%02X alarm=0x%04X %s\n",
                          channel, static_cast<unsigned>(reply.frame[0]),
                          static_cast<unsigned>(diag.lastAlarm), payload);
        }
        if (emitMqtt) publish(channel, payload);
    }
}


const char* readPvOnce(uint8_t address, energy::Sample& sample, PzemReply& reply,
                       energy::Read& request, bool enforceVocLimit, bool forceRawLog = false) {
    ensurePvUart();
    request = energy::Read::PvShunt;
    if (!Serial2) {
        reply.error = "uart_unavailable";
        return "shunt_unreadable";
    }
    reply = readPzem(Serial2, request, address, kPvDirection, &pvDiag, forceRawLog);
    uint16_t shuntCode = 0;
    if (reply.error || !energy::decodePvShuntCode(reply.frame, reply.size, address, shuntCode)) {
        pvDiag.hasShunt = false;
        return "shunt_unreadable";
    }
    pvDiag.hasShunt = true;
    pvDiag.lastShuntCode = shuntCode;
    const uint16_t meterShuntAmps = energy::shuntCodeRatedAmps(shuntCode);
    if (meterShuntAmps == 0u) return "shunt_mismatch";

    for (uint32_t gapStart = millis(); millis() - gapStart < 200u;) {
        yieldServices(5);
    } // Jeda wajib agar PZEM-017 siap menerima request kedua (func 0x04)

    request = energy::Read::Pv;
    reply = readPzem(Serial2, request, address, kPvDirection, &pvDiag, forceRawLog);
    if (reply.error || !energy::decodePv(reply.frame, reply.size, address, sample, kPvShuntAmps, meterShuntAmps)) {
        return "invalid_read";
    }
    energy::decodePvAlarms(reply.frame, reply.size, pvDiag.lastOvAlarm, pvDiag.lastUvAlarm);
    if (enforceVocLimit && sample.voltageV > ENERGY_PV_DESIGN_VOC_V) return "above_design_voc";
    return nullptr;
}

enum PollState : uint8_t {
    POLL_IDLE = 0,
    POLL_GRID_RX,
    POLL_LOAD_RX,
    POLL_PV_SHUNT_RX,
    POLL_PV_GAP,
    POLL_PV_DATA_RX
};

PollState pollState = POLL_IDLE;
AsyncPzemTx pollTx;
uint32_t pvGapStartMs = 0;
uint8_t gridPollRetry = 0;
uint8_t loadPollRetry = 0;

void abortAsyncPoll() {
    if (pollTx.active && pollTx.port) {
        while (pollTx.port->available()) pollTx.port->read();
    }
    pollTx = AsyncPzemTx{};
    pollState = POLL_IDLE;
    gridPollRetry = 0;
    loadPollRetry = 0;
}

void finishCycle() {
    pollState = POLL_IDLE;
    lastPoll = millis();
}

void startPvStage() {
#if ENERGY_ENABLE_PV
    ensurePvUart();
    if (!Serial2) {
        PzemReply reply;
        reply.error = "uart_unavailable";
        publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::PvShunt, reply,
                         "shunt_unreadable", "uart_unavailable", true, false);
        finishCycle();
        return;
    }
    if (!beginPzemTx(Serial2, energy::Read::PvShunt, ENERGY_PV_ADDR, kPvDirection, &pvDiag, false, pollTx)) {
        pvNoteFailure();
        publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::PvShunt, pollTx.reply,
                         "shunt_unreadable", pollTx.reply.error ? pollTx.reply.error : "tx_failed", true, false);
        finishCycle();
        return;
    }
    pollState = POLL_PV_SHUNT_RX;
#else
    pvDiag.lastPollMs = millis();
    copyText(pvDiag.lastReason, sizeof(pvDiag.lastReason), "disabled");
    copyText(pvDiag.lastDetail, sizeof(pvDiag.lastDetail), "disabled");
    publish("pv", "{\"ok\":false,\"reason\":\"disabled\"}");
    finishCycle();
#endif
}

void printLoadDebugLine(uint32_t rttMs) {
    Serial.printf("[LOAD DBG] mux=UART1(RX=%d TX=%d%s) addr=0x%02X rtt=%lums ok=%lu err=%lu last=%s (%s)\n",
                  activeLoadRx(), activeLoadTx(),
                  loadPinsSwapped ? " SWAPPED" : "",
                  static_cast<unsigned>(ENERGY_LOAD_ADDR),
                  static_cast<unsigned long>(rttMs),
                  static_cast<unsigned long>(loadDiag.okCount),
                  static_cast<unsigned long>(loadDiag.errCount),
                  loadDiag.lastReason, loadDiag.lastDetail);
}

void startLoadStage() {
#if ENERGY_ENABLE_LOAD
    loadPollRetry = 0;
    ensureLoadUart();
    if (!beginPzemTx(Serial1, energy::Read::Ac, ENERGY_LOAD_ADDR, -1, &loadDiag, loadDebug, pollTx)) {
        publishAc(pollTx.reply, "load", loadDiag, ENERGY_LOAD_ADDR, true, loadDebug, kLoadCtScale);
        if (loadDebug) printLoadDebugLine(pollTx.reply.rttMs);
        startPvStage();
        return;
    }
    pollState = POLL_LOAD_RX;
#else
    loadDiag.lastPollMs = millis();
    copyText(loadDiag.lastReason, sizeof(loadDiag.lastReason), "disabled");
    copyText(loadDiag.lastDetail, sizeof(loadDiag.lastDetail), "disabled");
    publish("load", "{\"ok\":false,\"reason\":\"disabled\"}");
    startPvStage();
#endif
}

void runPollCycle() {
    if (pollState == POLL_IDLE) {
        gridPollRetry = 0;
        loadPollRetry = 0;
        if (ENERGY_ENABLE_GRID) {
            ensureGridUart();
            if (!beginPzemTx(Serial1, energy::Read::Ac, ENERGY_GRID_ADDR, -1, &gridDiag, false, pollTx)) {
                publishAc(pollTx.reply, "grid", gridDiag, ENERGY_GRID_ADDR, true, false, kGridCtScale);
                startLoadStage();
                return;
            }
            pollState = POLL_GRID_RX;
            return;
        }
        gridDiag.lastPollMs = millis();
        copyText(gridDiag.lastReason, sizeof(gridDiag.lastReason), "disabled");
        copyText(gridDiag.lastDetail, sizeof(gridDiag.lastDetail), "disabled");
        publish("grid", "{\"ok\":false,\"reason\":\"disabled\"}");
        startLoadStage();
        return;
    }

    if (pollState == POLL_GRID_RX) {
        if (!stepPzemRx(pollTx, false)) return;
        energy::Sample acSample;
        const bool ok = !pollTx.reply.error &&
                        energy::decodeAc(pollTx.reply.frame, pollTx.reply.size, ENERGY_GRID_ADDR, acSample);
        if (!ok && gridPollRetry < kAcTransientRetries) {
            gridPollRetry++;
            if (autoLog) {
                Serial.printf("[PZEM] grid transient err=%s (retry %u/%u)\n",
                              pollTx.reply.error ? pollTx.reply.error : "decode",
                              static_cast<unsigned>(gridPollRetry),
                              static_cast<unsigned>(kAcTransientRetries));
            }
            ensureGridUart();
            if (beginPzemTx(Serial1, energy::Read::Ac, ENERGY_GRID_ADDR, -1, &gridDiag, false, pollTx)) {
                return;
            }
        }
        publishAc(pollTx.reply, "grid", gridDiag, ENERGY_GRID_ADDR, true, false, kGridCtScale);
        startLoadStage();
        return;
    }

    if (pollState == POLL_LOAD_RX) {
        if (!stepPzemRx(pollTx, loadDebug)) return;
        energy::Sample acSample;
        const bool ok = !pollTx.reply.error &&
                        energy::decodeAc(pollTx.reply.frame, pollTx.reply.size, ENERGY_LOAD_ADDR, acSample);
        if (!ok && loadPollRetry < kAcTransientRetries) {
            loadPollRetry++;
            if (autoLog || loadDebug) {
                Serial.printf("[PZEM] load transient err=%s (retry %u/%u)\n",
                              pollTx.reply.error ? pollTx.reply.error : "decode",
                              static_cast<unsigned>(loadPollRetry),
                              static_cast<unsigned>(kAcTransientRetries));
            }
            ensureLoadUart();
            if (beginPzemTx(Serial1, energy::Read::Ac, ENERGY_LOAD_ADDR, -1, &loadDiag, loadDebug, pollTx)) {
                return;
            }
        }
        publishAc(pollTx.reply, "load", loadDiag, ENERGY_LOAD_ADDR, true, loadDebug, kLoadCtScale);
        if (loadDebug) printLoadDebugLine(pollTx.reply.rttMs);
        startPvStage();
        return;
    }

#if ENERGY_ENABLE_PV
    if (pollState == POLL_PV_SHUNT_RX) {
        if (!stepPzemRx(pollTx, false)) return;
        uint16_t shuntCode = 0;
        if (pollTx.reply.error || !energy::decodePvShuntCode(pollTx.reply.frame, pollTx.reply.size, ENERGY_PV_ADDR, shuntCode)) {
            pvDiag.hasShunt = false;
            pvNoteFailure();
            publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::PvShunt, pollTx.reply,
                             "shunt_unreadable", "shunt_unreadable", true, false);
            finishCycle();
            return;
        }
        pvDiag.hasShunt = true;
        pvDiag.lastShuntCode = shuntCode;
        if (energy::shuntCodeRatedAmps(shuntCode) == 0u) {
            publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::PvShunt, pollTx.reply,
                             "shunt_mismatch", "shunt_mismatch", true, false);
            finishCycle();
            return;
        }
        pvGapStartMs = millis();
        pollState = POLL_PV_GAP;
        return;
    }

    if (pollState == POLL_PV_GAP) {
        if (millis() - pvGapStartMs < 200u) return;
        if (!beginPzemTx(Serial2, energy::Read::Pv, ENERGY_PV_ADDR, kPvDirection, &pvDiag, false, pollTx)) {
            pvNoteFailure();
            publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::Pv, pollTx.reply,
                             "invalid_read", pollTx.reply.error ? pollTx.reply.error : "tx_failed", true, false);
            finishCycle();
            return;
        }
        pollState = POLL_PV_DATA_RX;
        return;
    }

    if (pollState == POLL_PV_DATA_RX) {
        if (!stepPzemRx(pollTx, false)) return;
        energy::Sample sample;
        const uint16_t meterShuntAmps = pvDiag.hasShunt ? energy::shuntCodeRatedAmps(pvDiag.lastShuntCode) : 0u;
        if (meterShuntAmps == 0u || pollTx.reply.error ||
            !energy::decodePv(pollTx.reply.frame, pollTx.reply.size, ENERGY_PV_ADDR,
                              sample, kPvShuntAmps, meterShuntAmps)) {
            if (pollTx.reply.error) pvNoteFailure();
            publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::Pv, pollTx.reply,
                             "invalid_read", "out_of_range", true, false);
            finishCycle();
            return;
        }
        energy::decodePvAlarms(pollTx.reply.frame, pollTx.reply.size, pvDiag.lastOvAlarm, pvDiag.lastUvAlarm);
        if (sample.voltageV > ENERGY_PV_DESIGN_VOC_V) {
            if (autoLog) {
                Serial.printf("[PZEM] pv measured=%.2fV design_voc=%uV\n",
                              sample.voltageV, static_cast<unsigned>(ENERGY_PV_DESIGN_VOC_V));
            }
            publishPzemError("pv", pvDiag, ENERGY_PV_ADDR, energy::Read::Pv, pollTx.reply,
                             "above_design_voc", "above_design_voc", true, false);
            finishCycle();
            return;
        }
        recordSuccess(pvDiag, pollTx.reply.frame[0], sample, pollTx.reply.rttMs);
        pvFailStreak = 0;
        char payload[192];
        const int encoded = energy::encodePv(sample, payload, sizeof(payload));
        if (encoded > 0 && encoded < static_cast<int>(sizeof(payload))) {
            if (autoLog) {
                Serial.printf("[PZEM] pv addr=0x%02X shunt=%s->%uA (x%.2f) %s\n",
                              static_cast<unsigned>(pollTx.reply.frame[0]),
                              energy::shuntCodeName(pvDiag.lastShuntCode),
                              static_cast<unsigned>(kPvShuntAmps),
                              static_cast<double>(energy::shuntScaleFactor(kPvShuntAmps, meterShuntAmps)),
                              payload);
            }
            publish("pv", payload);
        }
        finishCycle();
        return;
    }
#else
    finishCycle();
#endif
}

#if !ENERGY_DEBUG_SERIAL_ONLY
void publishConnectivityDiscovery() {
    discCursor = 0u;
    char topic[96];
    char payload[1024];
    if (build_energy_discovery_payload(
            0u, kDeviceId, kDeviceName, kMqttPrefix, kSwVersion,
            topic, sizeof(topic), payload, sizeof(payload))) {
        if (mqtt.publish(topic, payload, true)) {
            Serial.printf("[MQTT] Discovery published topic=%s (retained)\n", topic);
            discCursor = 1u;
        } else {
            Serial.printf("[MQTT] Discovery publish failed topic=%s rc=%d\n", topic, mqtt.state());
        }
    }
}

void publishNextDiscoveryStep() {
    const size_t total = energy_discovery_entity_count();
    if (!mqttOnline || discCursor >= total) return;
    char topic[96];
    char payload[1024];
    for (uint8_t step = 0u; step < 2u && discCursor < total; ++step) {
        if (build_energy_discovery_payload(
                discCursor, kDeviceId, kDeviceName, kMqttPrefix, kSwVersion,
                topic, sizeof(topic), payload, sizeof(payload))) {
            if (!mqtt.publish(topic, payload, true)) {
                break;
            }
        }
        discCursor++;
    }
}

void publishConsoleState(uint32_t now) {
    if (!mqttOnline) return;
    const bool due = forceConsolePub ||
        (g_energy_console_buf.is_stream_enabled() &&
         g_energy_console_buf.is_dirty() &&
         (lastConsolePubMs == 0u || (now - lastConsolePubMs) >= 1000UL));
    if (!due) return;

    static ConsoleSnapshot snap{};
    static char payload[1600];
    g_energy_console_buf.take_snapshot(snap, maintUnlock, maintRemainingSeconds(now), true);
    const size_t n = build_console_state_json(snap, payload, sizeof(payload));
    if (n == 0u) return;

    char topic[96];
    const int tw = std::snprintf(topic, sizeof(topic), "%s/console", kMqttPrefix);
    if (tw <= 0 || tw >= static_cast<int>(sizeof(topic))) return;
    if (mqtt.publish(topic, payload, false)) {
        lastConsolePubMs = now;
        forceConsolePub = false;
    } else {
        forceConsolePub = true;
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
            lastWifiAttempt = 0;
            wifiBackoffMs = kReconnectMs;
            wifiFailCount = 0;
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
    if (now - lastWifiAttempt >= wifiBackoffMs) {
        lastWifiAttempt = now;
        if (wifiFailCount < 255u) ++wifiFailCount;
        if (wifiFailCount >= 6u) {
#if ENERGY_ENABLE_OTA
            otaInitialized = false;
            otaInProgress = false;
#endif
            WiFi.disconnect(true, true);
            WiFi.mode(WIFI_OFF);
            delay(100);
            WiFi.mode(WIFI_STA);
            WiFi.setAutoReconnect(true);
            WiFi.setSleep(false);
            wifiFailCount = 0;
            Serial.println("[WiFi] Radio STA di-reset, mencoba konek ulang...");
        } else {
            WiFi.disconnect(false);
            Serial.printf("[WiFi] Reconnecting (attempt=%u backoff=%lums)\n",
                          static_cast<unsigned>(wifiFailCount),
                          static_cast<unsigned long>(wifiBackoffMs));
        }
        WiFi.begin(ENERGY_WIFI_SSID, ENERGY_WIFI_PASSWORD);
        wifiBackoffMs = (wifiBackoffMs * 2UL < 30000UL) ? (wifiBackoffMs * 2UL) : 30000UL;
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
        if (state == MQTT_CONNECTION_LOST && lastMqttConnectedMs != 0 && now - lastMqttConnectedMs < 3000UL) {
            Serial.printf("[MQTT] HINT: Putus %lums setelah konek! Cek ESP32/klien lain memakai client=%s (MAC=%s IP=%s).\n",
                          static_cast<unsigned long>(now - lastMqttConnectedMs),
                          kClientId,
                          WiFi.macAddress().c_str(),
                          WiFi.localIP().toString().c_str());
        }
    }
    if (lastMqttAttempt != 0 && now - lastMqttAttempt < kReconnectMs) return false;

    lastMqttAttempt = now;
    wifiClient.stop();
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
    lastMqttConnectedMs = millis();
    pollImmediately = true;
    forceConsolePub = true;
    ++mqttConnections;
    Serial.printf("[MQTT] Connected to %s:%u client=%s\n",
                  ENERGY_MQTT_HOST, static_cast<unsigned>(ENERGY_MQTT_PORT), kClientId);
    Serial.printf("[MQTT] Published %s=online (retained)\n", onlineTopic);
    char cmdTopic[96];
    std::snprintf(cmdTopic, sizeof(cmdTopic), "%s/cmd/+", kMqttPrefix);
    mqtt.subscribe(cmdTopic);
    publishConnectivityDiscovery();
    return true;
}
#endif

bool parseAddrArg(const char* arg, uint8_t fallback, uint8_t& outAddr) {
    if (!arg || arg[0] == '\0') {
        outAddr = fallback;
        return true;
    }
    char* end = nullptr;
    const unsigned long val = std::strtoul(arg, &end, 0);
    if (!end || *end != '\0' || val < 1 || val > 0xF8) return false;
    outAddr = static_cast<uint8_t>(val);
    return true;
}

void printHelp() {
    Serial.println("=== SERIAL CLI ENERGY MONITOR (115200 baud, Newline) ===");
    Serial.println("  help             : Daftar perintah ini");
    Serial.println("  status           : Ringkasan site, Wi-Fi/MQTT, dan status GRID/PV/LOAD");
    Serial.println("  diag             : Diagnosa rinci counter, RTT, shunt, TX/RX hex & checklist hardware");
    Serial.printf("  grid [addr]      : Uji baca 1x PZEM-004T PLN (UART1 RX%d/TX%d, 9600 8N1)\n",
                  activeGridRx(), activeGridTx());
    Serial.println("  gridswap         : Tukar RX<->TX PLN (33<->32) di software tanpa lepas solder");
    Serial.println("  gridburst        : Kirim 25x request read-only PLN untuk cek wiring/RX/TX");
    Serial.printf("  load [addr]      : Uji baca 1x PZEM-004T Beban AC OUT (UART1 mux RX%d/TX%d, 9600 8N1)\n",
                  activeLoadRx(), activeLoadTx());
    Serial.println("  loadpoll         : Poll LOAD power sekarang + publish MQTT + tampilkan raw frame");
    Serial.println("  loaddbg          : Toggle debug LIVE khusus LOAD power ([RAW TX]/[RAW RX] + [LOAD DBG])");
    Serial.println("  loadswap         : Tukar RX<->TX LOAD (17<->16) di software tanpa lepas solder");
    Serial.println("  loadburst        : Kirim 25x request read-only LOAD untuk cek wiring/RX/TX");
    Serial.printf("  pv [addr]        : Uji baca 1x PZEM-017 PV (UART2 RX%d/TX%d, 9600 8N2)\n",
                  activePvRx(), activePvTx());
    Serial.println("  pvswap           : Tukar RX<->TX UART2 (18<->19) di software tanpa lepas solder");
    Serial.println("  pvburst          : Kirim 25x request read-only PV untuk cek kedipan LED TX XY-K485");
    Serial.println("  poll             : Paksa siklus poll + publish MQTT sekarang");
    Serial.println("  scan [grid|load|pv] : Pindai alamat Modbus read-only (0xF8 dan 0x01..0x10)");
    Serial.println("  raw              : Toggle log frame hex mentah [RAW TX]/[RAW RX]");
    Serial.printf("  autolog          : Toggle log periodik [PZEM] setiap %lu ms\n",
                  static_cast<unsigned long>(kPollMs));
    Serial.println("  pins             : Peta pin ESP32 (PLN, Beban PZEM-004T tanpa BSS138 & PV XY-K485)");
    Serial.println("  net | mqtt       : Status Wi-Fi & MQTT (`mqtt republish` kirim ulang discovery)");
    Serial.println("  resetdiag        : Reset counter diagnostik semua kanal");
    Serial.println("  reboot           : Restart ESP32");
}

void printPins() {
    Serial.println("=== PINOUT & HARDWARE WIRING MONITOR ENERGI ===");
    Serial.printf("Profil: %s | DeviceID: %s | Prefix: %s\n", kDeviceName, kDeviceId, kMqttPrefix);
    Serial.printf("1) PLN PZEM-004T V3.0 (UART1 9600 8N1): ESP32 RX=GPIO%d | TX=GPIO%d | addr=0x%02X\n",
                  activeGridRx(), activeGridTx(), static_cast<unsigned>(ENERGY_GRID_ADDR));
    Serial.printf("   Wiring aktual (tanpa BSS138): 5V<->5V, GND<->GND, PZEM RX<->GPIO%d (TX1), PZEM TX<->GPIO%d (RX1).\n",
                  activeGridTx(), activeGridRx());
    Serial.println("   WAJIB: Terminal L & N meter harus terhubung AC 220V (tanpa AC 220V MCU meter mati = timeout).");
    Serial.printf("2) PV  PZEM-017 (UART2 9600 8N2): ESP32 RX=GPIO%d | TX=GPIO%d | DE=%d (%s) | addr=0x%02X | shunt=%uA | maxVoc=%uV\n",
                  activePvRx(), activePvTx(), kPvDirection,
                  kPvDirection < 0 ? "AUTO XY-K485" : "MANUAL DE+/RE",
                  static_cast<unsigned>(ENERGY_PV_ADDR),
                  static_cast<unsigned>(kPvShuntAmps),
                  static_cast<unsigned>(ENERGY_PV_DESIGN_VOC_V));
    Serial.println("   WAJIB: Port RS485 PZEM-017 perlu catu eksternal 5V (>100mA) di pin 5V/GND!");
    Serial.println("   CATATAN: Uji meja DC <7V butuh micro-USB 5V di PZEM-017. Panel >300V DC dilarang ke PZEM-017.");
    Serial.printf("3) LOAD PZEM-004T V3.0 (UART1 mux 9600 8N1): ESP32 RX=GPIO%d | TX=GPIO%d | addr=0x%02X | enabled=%d\n",
                  activeLoadRx(), activeLoadTx(), static_cast<unsigned>(ENERGY_LOAD_ADDR),
                  static_cast<int>(ENERGY_ENABLE_LOAD));
    Serial.printf("   Wiring aktual (tanpa isolator/BSS138): 5V<->5V, GND<->GND, PZEM RX<->GPIO%d (TX), PZEM TX<->GPIO%d (RX).\n",
                  activeLoadTx(), activeLoadRx());
    Serial.println("   WAJIB: Terminal L & N meter harus terhubung AC 220V AC OUT inverter (tanpa AC 220V MCU meter mati = timeout).");
}

void printNetStatus() {
#if ENERGY_DEBUG_SERIAL_ONLY
    Serial.println("[NET] Mode ENERGY_DEBUG_SERIAL_ONLY=1: Wi-Fi & MQTT dinonaktifkan saat kompilasi.");
#else
    Serial.printf("[NET] WiFi SSID=%s | status=%d (%s) | IP=%s | MAC=%s | RSSI=%d dBm\n",
                  ENERGY_WIFI_SSID[0] ? "set" : "missing",
                  static_cast<int>(WiFi.status()),
                  wifiStatusText(WiFi.status()),
                  WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "0.0.0.0",
                  WiFi.macAddress().c_str(),
                  WiFi.status() == WL_CONNECTED ? static_cast<int>(WiFi.RSSI()) : 0);
    Serial.printf("[MQTT] Host=%s:%u | client=%s | prefix=%s | online=%s | conn=%lu | rc=%d (%s)\n",
                  ENERGY_MQTT_HOST[0] ? ENERGY_MQTT_HOST : "<unset>",
                  static_cast<unsigned>(ENERGY_MQTT_PORT),
                  kClientId, kMqttPrefix,
                  mqttOnline ? "YES" : "NO",
                  static_cast<unsigned long>(mqttConnections),
                  mqtt.state(), mqttStateText(mqtt.state()));
#if ENERGY_ENABLE_OTA
    Serial.printf("[OTA] Host=%s.local | port=%u | auth=%s | ready=%s\n",
                  kClientId,
                  static_cast<unsigned>(ENERGY_OTA_PORT),
                  ENERGY_OTA_PASSWORD[0] != '\0' ? "set" : "open",
                  otaInitialized ? "YES" : "NO");
#else
    Serial.println("[OTA] Disabled (ENERGY_ENABLE_OTA=0)");
#endif
#endif
}

void printStatus() {
    const uint32_t now = millis();
    Serial.printf("=== STATUS %s v%s | uptime=%lus | heap=%luB | raw=%s | autolog=%s | loaddbg=%s ===\n",
                  kClientId, kSwVersion,
                  static_cast<unsigned long>(now / 1000UL),
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  rawLog ? "ON" : "OFF",
                  autoLog ? "ON" : "OFF",
                  loadDebug ? "ON" : "OFF");
    printNetStatus();

    Serial.printf("[GRID PLN] en=%d ok=%lu err=%lu reason=%s (%s)",
                  static_cast<int>(ENERGY_ENABLE_GRID),
                  static_cast<unsigned long>(gridDiag.okCount),
                  static_cast<unsigned long>(gridDiag.errCount),
                  gridDiag.lastReason, gridDiag.lastDetail);
    if (gridDiag.hasValid) {
        Serial.printf(" | V=%.1fV I=%.3fA P=%.1fW E=%luWh f=%.1fHz PF=%.2f age=%lums",
                      gridDiag.lastSample.voltageV, gridDiag.lastSample.currentA,
                      gridDiag.lastSample.powerW, static_cast<unsigned long>(gridDiag.lastSample.energyWh),
                      gridDiag.lastSample.frequencyHz, gridDiag.lastSample.powerFactor,
                      static_cast<unsigned long>(ageMs(now, gridDiag.lastOkMs)));
    }
    Serial.println();

    Serial.printf("[PV SOLAR] en=%d ok=%lu err=%lu reason=%s (%s)",
                  static_cast<int>(ENERGY_ENABLE_PV),
                  static_cast<unsigned long>(pvDiag.okCount),
                  static_cast<unsigned long>(pvDiag.errCount),
                  pvDiag.lastReason, pvDiag.lastDetail);
    if (pvDiag.hasValid) {
        const uint16_t meterShuntAmps = pvDiag.hasShunt ? energy::shuntCodeRatedAmps(pvDiag.lastShuntCode) : 0u;
        Serial.printf(" | V=%.2fV I=%.2fA P=%.1fW E=%luWh shunt=%s->%uA (x%.2f) age=%lums",
                      pvDiag.lastSample.voltageV, pvDiag.lastSample.currentA,
                      pvDiag.lastSample.powerW, static_cast<unsigned long>(pvDiag.lastSample.energyWh),
                      pvDiag.hasShunt ? energy::shuntCodeName(pvDiag.lastShuntCode) : "?",
                      static_cast<unsigned>(kPvShuntAmps),
                      static_cast<double>(energy::shuntScaleFactor(kPvShuntAmps, meterShuntAmps)),
                      static_cast<unsigned long>(ageMs(now, pvDiag.lastOkMs)));
    }
    Serial.println();

    Serial.printf("[LOAD AC] en=%d ok=%lu err=%lu reason=%s (%s)",
                  static_cast<int>(ENERGY_ENABLE_LOAD),
                  static_cast<unsigned long>(loadDiag.okCount),
                  static_cast<unsigned long>(loadDiag.errCount),
                  loadDiag.lastReason, loadDiag.lastDetail);
    if (loadDiag.hasValid) {
        Serial.printf(" | V=%.1fV I=%.3fA P=%.1fW E=%luWh f=%.1fHz PF=%.2f age=%lums",
                      loadDiag.lastSample.voltageV, loadDiag.lastSample.currentA,
                      loadDiag.lastSample.powerW, static_cast<unsigned long>(loadDiag.lastSample.energyWh),
                      loadDiag.lastSample.frequencyHz, loadDiag.lastSample.powerFactor,
                      static_cast<unsigned long>(ageMs(now, loadDiag.lastOkMs)));
    }
    Serial.println();

    if (gridDiag.hasValid && loadDiag.hasValid) {
        const float deltaW = gridDiag.lastSample.powerW - loadDiag.lastSample.powerW;
        Serial.printf("[BALANCE] grid=%.1fW load=%.1fW delta=%+.1fW (scale grid=%.3f load=%.3f)\n",
                      gridDiag.lastSample.powerW, loadDiag.lastSample.powerW, deltaW,
                      static_cast<double>(kGridCtScale), static_cast<double>(kLoadCtScale));
    }
}

void printChannelDiag(const char* name, const char* uartInfo, const ChannelDiag& d, uint32_t now) {
    Serial.printf("[DIAG %s] %s | addr=0x%02X | ok=%lu err=%lu (to=%lu crc=%lu oth=%lu) | rtt=%lums age=%lums | last=%s (%s)\n",
                  name, uartInfo, static_cast<unsigned>(d.lastAddr),
                  static_cast<unsigned long>(d.okCount),
                  static_cast<unsigned long>(d.errCount),
                  static_cast<unsigned long>(d.timeoutCount),
                  static_cast<unsigned long>(d.crcErrCount),
                  static_cast<unsigned long>(d.otherErrCount),
                  static_cast<unsigned long>(d.lastRttMs),
                  static_cast<unsigned long>(ageMs(now, d.lastOkMs)),
                  d.lastReason, d.lastDetail);
    Serial.printf("  TX: %s\n  RX: %s\n",
                  d.lastTxHex[0] ? d.lastTxHex : "<none>",
                  d.lastRxHex[0] ? d.lastRxHex : "<none>");
}

void printDiag() {
    const uint32_t now = millis();
    char gridInfo[64];
    char loadInfo[64];
    char pvInfo[80];
    std::snprintf(gridInfo, sizeof(gridInfo), "UART1 9600 8N1 RX=%d TX=%d", activeGridRx(), activeGridTx());
    std::snprintf(loadInfo, sizeof(loadInfo), "UART1 mux 9600 8N1 RX=%d TX=%d",
                  activeLoadRx(), activeLoadTx());
    std::snprintf(pvInfo, sizeof(pvInfo), "UART2 9600 8N2 RX=%d TX=%d DE=%d",
                  activePvRx(), activePvTx(), kPvDirection);

    printChannelDiag("GRID", gridInfo, gridDiag, now);
    if (gridDiag.timeoutCount > 0 && gridDiag.okCount == 0) {
        Serial.println("  [HINT PLN] Timeout terus! Cek: (1) Wiring 5V<->5V & common GND langsung (tanpa BSS138),");
        Serial.printf("             (2) AC 220V aktif di terminal L/N meter, (3) TX%d->RX & RX%d<-TX (atau coba 'gridswap'), (4) Baud 9600.\n",
                      activeGridTx(), activeGridRx());
    }

    printChannelDiag("LOAD", loadInfo, loadDiag, now);
    if (loadDiag.timeoutCount > 0 && loadDiag.okCount == 0) {
        Serial.println("  [HINT LOAD] Timeout terus! Cek: (1) Wiring 5V<->5V & common GND langsung (tanpa isolator/BSS138),");
        Serial.printf("              (2) AC 220V aktif di terminal L/N AC OUT, (3) TX%d->RX & RX%d<-TX (atau coba 'loadswap'), (4) Baud 9600.\n",
                      activeLoadTx(), activeLoadRx());
    }

    printChannelDiag("PV", pvInfo, pvDiag, now);
    if (pvDiag.hasShunt) {
        const uint16_t meterShuntAmps = energy::shuntCodeRatedAmps(pvDiag.lastShuntCode);
        Serial.printf("  Shunt: meter=%s | fisik=%uA (scale=%.2fx) | OV_alarm=0x%04X UV_alarm=0x%04X\n",
                      energy::shuntCodeName(pvDiag.lastShuntCode),
                      static_cast<unsigned>(kPvShuntAmps),
                      static_cast<double>(energy::shuntScaleFactor(kPvShuntAmps, meterShuntAmps)),
                      static_cast<unsigned>(pvDiag.lastOvAlarm),
                      static_cast<unsigned>(pvDiag.lastUvAlarm));
    }
    if (pvRecoveryCount > 0u) {
        Serial.printf("  Auto-recovery UART2: %lux (re-init RX=%d TX=%d)\n",
                      static_cast<unsigned long>(pvRecoveryCount), activePvRx(), activePvTx());
    }
    if (pvDiag.timeoutCount > 0 && pvDiag.okCount == 0) {
        Serial.println("  [HINT PV] Timeout terus! Cek: (1) Catu 5V eksternal di port RS485 PZEM-017,");
        Serial.printf("            (2) DC input >=7V atau micro-USB 5V, (3) A<->A & B<->B, (4) TX%d->TXD/IN & RX%d<-RXD/OUT.\n",
                      activePvTx(), activePvRx());
    }
}

void probeGridCli(uint8_t addr) {
    ensureGridUart();
    Serial.printf("[CLI GRID] Probing PZEM-004T addr=0x%02X (UART1 RX=%d TX=%d%s 9600 8N1)...\n",
                  static_cast<unsigned>(addr), activeGridRx(), activeGridTx(),
                  gridPinsSwapped ? " SWAPPED" : "");
    const PzemReply reply = readPzem(Serial1, energy::Read::Ac, addr, -1, &gridDiag, true);
    publishAc(reply, "grid", gridDiag, addr, false, true, kGridCtScale);
    if (reply.error && std::strcmp(reply.error, "timeout") == 0) {
        Serial.printf("[CHECKLIST PLN] 0 byte masuk -> cek kabel 5V/GND/RX%d/TX%d (tanpa BSS138), AC 220V L/N, atau coba 'gridswap'.\n",
                      activeGridRx(), activeGridTx());
    }
}

void burstGridTest() {
    ensureGridUart();
    uint8_t tx[8];
    energy::buildRequest(energy::Read::Ac, ENERGY_GRID_ADDR, tx);
    Serial.printf("[CLI GRID BURST] Mengirim 25x read-only AC 0x04 di TX=GPIO%d (RX=GPIO%d%s) -> amati LED/tegangan line!\n",
                  activeGridTx(), activeGridRx(), gridPinsSwapped ? " SWAPPED" : "");
    unsigned rxBytes = 0;
    for (int i = 0; i < 25; ++i) {
        Serial1.write(tx, sizeof(tx));
        Serial1.flush();
        delay(2);
        while (Serial1.available()) Serial1.read();
        for (uint32_t wait = millis(); millis() - wait < 50u;) {
            if (Serial1.available()) {
                Serial1.read();
                ++rxBytes;
            }
            yieldServices(2);
        }
    }
    Serial.printf("[CLI GRID BURST] Selesai (rxBytes=%u). Jika rxBytes=0, cek AC 220V L/N, 5V/GND, atau ketik 'gridswap'.\n",
                  rxBytes);
}

void probeLoadCli(uint8_t addr) {
    ensureLoadUart();
    Serial.printf("[CLI LOAD] Probing PZEM-004T Beban addr=0x%02X (UART1 mux RX=%d TX=%d%s 9600 8N1)...\n",
                  static_cast<unsigned>(addr), activeLoadRx(), activeLoadTx(),
                  loadPinsSwapped ? " SWAPPED" : "");
    const PzemReply reply = readPzem(Serial1, energy::Read::Ac, addr, -1, &loadDiag, true);
    publishAc(reply, "load", loadDiag, addr, false, true, kLoadCtScale);
    printLoadDebugLine(reply.rttMs);
    if (reply.error && std::strcmp(reply.error, "timeout") == 0) {
        Serial.printf("[CHECKLIST LOAD] 0 byte masuk -> cek kabel 5V/GND/RX%d/TX%d (tanpa isolator/BSS138), AC 220V L/N AC OUT, atau coba 'loadswap'.\n",
                      activeLoadRx(), activeLoadTx());
    }
}

void pollLoadOnlyNow() {
    ensureLoadUart();
    Serial.printf("[LOAD POLL] Poll langsung PZEM-004T Beban addr=0x%02X (UART1 mux RX=%d TX=%d%s)...\n",
                  static_cast<unsigned>(ENERGY_LOAD_ADDR), activeLoadRx(), activeLoadTx(),
                  loadPinsSwapped ? " SWAPPED" : "");
    const PzemReply reply = readPzem(Serial1, energy::Read::Ac, ENERGY_LOAD_ADDR, -1, &loadDiag, true);
    publishAc(reply, "load", loadDiag, ENERGY_LOAD_ADDR, ENERGY_ENABLE_LOAD != 0, true, kLoadCtScale);
    printLoadDebugLine(reply.rttMs);
}

void burstLoadTest() {
    ensureLoadUart();
    uint8_t tx[8];
    energy::buildRequest(energy::Read::Ac, ENERGY_LOAD_ADDR, tx);
    Serial.printf("[CLI LOAD BURST] Mengirim 25x read-only AC 0x04 di TX=GPIO%d (RX=GPIO%d%s) -> amati LED/tegangan line!\n",
                  activeLoadTx(), activeLoadRx(), loadPinsSwapped ? " SWAPPED" : "");
    unsigned rxBytes = 0;
    for (int i = 0; i < 25; ++i) {
        Serial1.write(tx, sizeof(tx));
        Serial1.flush();
        delay(2);
        while (Serial1.available()) Serial1.read();
        for (uint32_t wait = millis(); millis() - wait < 50u;) {
            if (Serial1.available()) {
                Serial1.read();
                ++rxBytes;
            }
            yieldServices(2);
        }
    }
    Serial.printf("[CLI LOAD BURST] Selesai (rxBytes=%u). Jika rxBytes=0, cek AC 220V AC OUT, 5V/GND, atau ketik 'loadswap'.\n",
                  rxBytes);
}

void probePvCli(uint8_t addr) {
    Serial.printf("[CLI PV] Probing PZEM-017 addr=0x%02X (UART2 RX=%d TX=%d DE=%d 9600 8N2)...\n",
                  static_cast<unsigned>(addr), activePvRx(), activePvTx(), kPvDirection);
    energy::Sample sample;
    PzemReply reply;
    energy::Read request = energy::Read::PvShunt;
    const char* reason = readPvOnce(addr, sample, reply, request, ENERGY_ENABLE_PV != 0, true);
    if (reason) {
        const char* detail = std::strcmp(reason, "invalid_read") == 0 ? "out_of_range" : reason;
        publishPzemError("pv", pvDiag, addr, request, reply, reason, detail, false, true);
        if (std::strcmp(reason, "shunt_mismatch") == 0) {
            Serial.printf("[CHECKLIST PV] Register shunt=0x%04X tidak dikenali (didukung: 50A/100A/200A/300A).\n",
                          static_cast<unsigned>(pvDiag.lastShuntCode));
        } else if (reply.error && std::strcmp(reply.error, "timeout") == 0) {
            Serial.printf("[CHECKLIST PV] 0 byte masuk -> cek 5V port RS485 PZEM-017, DC>=7V/USB, A+/B-, & TX%d/RX%d.\n",
                          activePvTx(), activePvRx());
        }
        return;
    }
    recordSuccess(pvDiag, reply.frame[0], sample, reply.rttMs);
    pvFailStreak = 0;
    char payload[192];
    energy::encodePv(sample, payload, sizeof(payload));
    const uint16_t meterShuntAmps = energy::shuntCodeRatedAmps(pvDiag.lastShuntCode);
    Serial.printf("[PZEM] pv addr=0x%02X shunt=%s->%uA (x%.2f) ovAlarm=0x%04X uvAlarm=0x%04X %s\n",
                  static_cast<unsigned>(reply.frame[0]),
                  energy::shuntCodeName(pvDiag.lastShuntCode),
                  static_cast<unsigned>(kPvShuntAmps),
                  static_cast<double>(energy::shuntScaleFactor(kPvShuntAmps, meterShuntAmps)),
                  static_cast<unsigned>(pvDiag.lastOvAlarm),
                  static_cast<unsigned>(pvDiag.lastUvAlarm),
                  payload);
    if (!ENERGY_ENABLE_PV) {
        Serial.println("[INFO] ENERGY_ENABLE_PV=0 -> baca CLI berhasil, publish MQTT tetap disabled sampai Voc diverifikasi.");
    }
}

void scanBus(const char* target) {
    const bool scanAll = !target || target[0] == '\0';
    const bool scanGrid = scanAll || std::strcmp(target, "grid") == 0;
    const bool scanLoad = scanAll || std::strcmp(target, "load") == 0;
    const bool scanPv = scanAll || std::strcmp(target, "pv") == 0;
    if (!scanGrid && !scanLoad && !scanPv) {
        Serial.println("Pemakaian: scan | scan grid | scan load | scan pv");
        return;
    }
    static const uint8_t kScanAddrs[] = {
        0xF8, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
    };
    if (scanGrid) {
        ensureGridUart();
        Serial.printf("[SCAN GRID] Memindai PZEM-004T UART1 RX=%d TX=%d (0xF8, 0x01..0x10)...\n",
                      activeGridRx(), activeGridTx());
        unsigned hits = 0;
        for (uint8_t addr : kScanAddrs) {
            const PzemReply r = readPzem(Serial1, energy::Read::Ac, addr, -1, nullptr, false);
            energy::Sample s;
            if (!r.error && energy::decodeAc(r.frame, r.size, addr, s)) {
                Serial.printf("  FOUND GRID addr=0x%02X (reported=0x%02X) V=%.1fV f=%.1fHz rtt=%lums\n",
                              static_cast<unsigned>(addr), static_cast<unsigned>(r.frame[0]),
                              s.voltageV, s.frequencyHz, static_cast<unsigned long>(r.rttMs));
                ++hits;
            }
            delay(15);
            yield();
        }
        Serial.printf("[SCAN GRID] Selesai (%u ditemukan).\n", hits);
    }
    if (scanLoad) {
        ensureLoadUart();
        Serial.printf("[SCAN LOAD] Memindai PZEM-004T Beban UART1 mux RX=%d TX=%d (0xF8, 0x01..0x10)...\n",
                      activeLoadRx(), activeLoadTx());
        unsigned hits = 0;
        for (uint8_t addr : kScanAddrs) {
            const PzemReply r = readPzem(Serial1, energy::Read::Ac, addr, -1, nullptr, false);
            energy::Sample s;
            if (!r.error && energy::decodeAc(r.frame, r.size, addr, s)) {
                Serial.printf("  FOUND LOAD addr=0x%02X (reported=0x%02X) V=%.1fV f=%.1fHz rtt=%lums\n",
                              static_cast<unsigned>(addr), static_cast<unsigned>(r.frame[0]),
                              s.voltageV, s.frequencyHz, static_cast<unsigned long>(r.rttMs));
                ++hits;
            }
            delay(15);
            yield();
        }
        Serial.printf("[SCAN LOAD] Selesai (%u ditemukan).\n", hits);
    }
    if (scanPv) {
        ensurePvUart();
        Serial.printf("[SCAN PV] Memindai PZEM-017 UART2 (0xF8, 0x01..0x10, shunt_fisik=%uA)...\n",
                      static_cast<unsigned>(kPvShuntAmps));
        const uint16_t scanMeterAmps =
            (pvDiag.hasShunt && energy::shuntCodeRatedAmps(pvDiag.lastShuntCode) > 0u)
                ? energy::shuntCodeRatedAmps(pvDiag.lastShuntCode)
                : 100u;
        unsigned hits = 0;
        for (uint8_t addr : kScanAddrs) {
            const PzemReply r = readPzem(Serial2, energy::Read::Pv, addr, kPvDirection, nullptr, false);
            energy::Sample s;
            if (!r.error && energy::decodePv(r.frame, r.size, addr, s, kPvShuntAmps, scanMeterAmps)) {
                Serial.printf("  FOUND PV   addr=0x%02X (reported=0x%02X) V=%.2fV I=%.2fA rtt=%lums\n",
                              static_cast<unsigned>(addr), static_cast<unsigned>(r.frame[0]),
                              s.voltageV, s.currentA, static_cast<unsigned long>(r.rttMs));
                ++hits;
            }
            delay(15);
            yield();
        }
        Serial.printf("[SCAN PV] Selesai (%u ditemukan).\n", hits);
    }
}

void burstPvLedTest() {
    ensurePvUart();
    uint8_t tx[8];
    energy::buildRequest(energy::Read::PvShunt, ENERGY_PV_ADDR, tx);
    Serial.printf("[CLI PV BURST] Mengirim 25x read-only PvShunt di TX=GPIO%d (RX=GPIO%d) -> amati LED TX XY-K485!\n",
                  activePvTx(), activePvRx());
    unsigned rxBytes = 0;
    for (int i = 0; i < 25; ++i) {
        if (kPvDirection >= 0) {
            digitalWrite(kPvDirection, HIGH);
            delayMicroseconds(100);
        }
        Serial2.write(tx, sizeof(tx));
        Serial2.flush();
        if (kPvDirection >= 0) digitalWrite(kPvDirection, LOW);
        delay(2);
        while (Serial2.available()) {
            Serial2.read();
        }
        for (uint32_t wait = millis(); millis() - wait < 50u;) {
            if (Serial2.available()) {
                Serial2.read();
                ++rxBytes;
            }
            yieldServices(2);
        }
    }
    Serial.printf("[CLI PV BURST] Selesai (rxBytes=%u). Jika LED TX tidak berkedip sama sekali, ketik 'pvswap' lalu ulangi 'pvburst'.\n",
                  rxBytes);
}

void resetDiagCounters() {
    gridDiag = ChannelDiag{};
    pvDiag = ChannelDiag{};
    loadDiag = ChannelDiag{};
    Serial.println("[DIAG] Semua counter diagnostik telah di-reset.");
}

void executeCliCommand(const char* rawCmd, bool fromHa) {
    if (!rawCmd) return;
    char localBuf[48];
    std::snprintf(localBuf, sizeof(localBuf), "%s", rawCmd);
    char* cmd = localBuf;
    while (*cmd == ' ' || *cmd == '\t') ++cmd;
    size_t len = std::strlen(cmd);
    while (len > 0 && (cmd[len - 1] == ' ' || cmd[len - 1] == '\t')) cmd[--len] = '\0';
    if (len == 0) return;

    const char* outcome = "OK";
    if (std::strcmp(cmd, "help") == 0) {
        printHelp();
    } else if (std::strcmp(cmd, "status") == 0) {
        printStatus();
    } else if (std::strcmp(cmd, "diag") == 0) {
        printDiag();
    } else if (std::strcmp(cmd, "pins") == 0) {
        printPins();
    } else if (std::strcmp(cmd, "net") == 0 || std::strcmp(cmd, "mqtt") == 0) {
        printNetStatus();
    } else if (std::strcmp(cmd, "mqtt republish") == 0) {
#if ENERGY_DEBUG_SERIAL_ONLY
        Serial.println("[MQTT] ENERGY_DEBUG_SERIAL_ONLY=1, MQTT nonaktif.");
#else
        if (mqttOnline) {
            publishConnectivityDiscovery();
        } else {
            Serial.println("[MQTT] Belum terhubung ke broker.");
        }
#endif
    } else if (std::strcmp(cmd, "poll") == 0) {
        abortAsyncPoll();
        Serial.println("[CLI] Menjalankan poll + publish MQTT segera...");
        runPollCycle();
        while (pollState != POLL_IDLE) {
            yieldServices(1);
            runPollCycle();
        }
    } else if (std::strcmp(cmd, "loadpoll") == 0) {
        abortAsyncPoll();
        pollLoadOnlyNow();
    } else if (std::strcmp(cmd, "loaddbg") == 0) {
        loadDebug = !loadDebug;
        Serial.printf("Serial Monitor LOAD debugging: %s (UART1 mux RX=%d TX=%d%s)\n",
                      loadDebug ? "ON" : "OFF", activeLoadRx(), activeLoadTx(),
                      loadPinsSwapped ? " SWAPPED" : "");
        if (loadDebug) {
            abortAsyncPoll();
            pollLoadOnlyNow();
        }
    } else if (std::strcmp(cmd, "raw") == 0) {
        rawLog = !rawLog;
        Serial.printf("Raw Modbus hex logging: %s\n", rawLog ? "ON" : "OFF");
    } else if (std::strcmp(cmd, "autolog") == 0) {
        autoLog = !autoLog;
        Serial.printf("Auto periodic [PZEM] logging: %s\n", autoLog ? "ON" : "OFF");
    } else if (std::strcmp(cmd, "resetdiag") == 0) {
        resetDiagCounters();
    } else if (std::strcmp(cmd, "reboot") == 0) {
        Serial.println("[CLI] Restarting ESP32...");
#if !ENERGY_DEBUG_SERIAL_ONLY
        if (fromHa && mqttOnline) {
            g_energy_console_buf.set_command_outcome(cmd, "OK");
            publishConsoleState(millis());
            mqtt.publish(onlineTopic, "offline", true);
            mqtt.loop();
            delay(200);
        }
#endif
        Serial.flush();
        delay(100);
        ESP.restart();
    } else if (std::strcmp(cmd, "grid") == 0 || std::strncmp(cmd, "grid ", 5) == 0) {
        uint8_t addr = ENERGY_GRID_ADDR;
        const char* arg = std::strlen(cmd) > 5 ? cmd + 5 : "";
        while (*arg == ' ') ++arg;
        if (!parseAddrArg(arg, ENERGY_GRID_ADDR, addr)) {
            Serial.println("Alamat tidak valid. Gunakan 1..248 atau 0x01..0xF8.");
            outcome = "INVALID";
        } else {
            abortAsyncPoll();
            probeGridCli(addr);
        }
    } else if (std::strcmp(cmd, "gridswap") == 0) {
        if (kGridRx > 33 || kGridTx > 33) {
            Serial.println("[CLI GRID] Tidak bisa swap: pin RX/TX di atas GPIO33 bersifat input-only.");
            outcome = "INVALID";
        } else {
            abortAsyncPoll();
            gridPinsSwapped = !gridPinsSwapped;
            ensureGridUart();
            Serial.printf("[CLI GRID] Pin UART1 PLN ditukar ke RX=GPIO%d TX=GPIO%d (%s)\n",
                          activeGridRx(), activeGridTx(), gridPinsSwapped ? "SWAPPED" : "DEFAULT");
            probeGridCli(ENERGY_GRID_ADDR);
        }
    } else if (std::strcmp(cmd, "gridburst") == 0) {
        abortAsyncPoll();
        burstGridTest();
    } else if (std::strcmp(cmd, "load") == 0 || std::strncmp(cmd, "load ", 5) == 0) {
        uint8_t addr = ENERGY_LOAD_ADDR;
        const char* arg = std::strlen(cmd) > 5 ? cmd + 5 : "";
        while (*arg == ' ') ++arg;
        if (!parseAddrArg(arg, ENERGY_LOAD_ADDR, addr)) {
            Serial.println("Alamat tidak valid. Gunakan 1..248 atau 0x01..0xF8.");
            outcome = "INVALID";
        } else {
            abortAsyncPoll();
            probeLoadCli(addr);
        }
    } else if (std::strcmp(cmd, "loadswap") == 0) {
        if (kLoadRx > 33 || kLoadTx > 33) {
            Serial.println("[CLI LOAD] Tidak bisa swap: pin RX/TX di atas GPIO33 bersifat input-only.");
            outcome = "INVALID";
        } else {
            abortAsyncPoll();
            loadPinsSwapped = !loadPinsSwapped;
            ensureLoadUart();
            Serial.printf("[CLI LOAD] Pin UART1-MUX LOAD ditukar ke RX=GPIO%d TX=GPIO%d (%s)\n",
                          activeLoadRx(), activeLoadTx(), loadPinsSwapped ? "SWAPPED" : "DEFAULT");
            probeLoadCli(ENERGY_LOAD_ADDR);
        }
    } else if (std::strcmp(cmd, "loadburst") == 0) {
        abortAsyncPoll();
        burstLoadTest();
    } else if (std::strcmp(cmd, "pv") == 0 || std::strncmp(cmd, "pv ", 3) == 0) {
        uint8_t addr = ENERGY_PV_ADDR;
        const char* arg = std::strlen(cmd) > 3 ? cmd + 3 : "";
        while (*arg == ' ') ++arg;
        if (!parseAddrArg(arg, ENERGY_PV_ADDR, addr)) {
            Serial.println("Alamat tidak valid. Gunakan 1..248 atau 0x01..0xF8.");
            outcome = "INVALID";
        } else {
            abortAsyncPoll();
            probePvCli(addr);
        }
    } else if (std::strcmp(cmd, "pvswap") == 0) {
        abortAsyncPoll();
        Serial2.end();
        pvUartReady = false;
        pvPinsSwapped = !pvPinsSwapped;
        ensurePvUart();
        Serial.printf("[CLI PV] Pin UART2 ditukar ke RX=GPIO%d TX=GPIO%d (%s)\n",
                      activePvRx(), activePvTx(), pvPinsSwapped ? "SWAPPED" : "DEFAULT");
        probePvCli(ENERGY_PV_ADDR);
    } else if (std::strcmp(cmd, "pvburst") == 0) {
        abortAsyncPoll();
        burstPvLedTest();
    } else if (std::strcmp(cmd, "scan") == 0 || std::strncmp(cmd, "scan ", 5) == 0) {
        const char* arg = std::strlen(cmd) > 5 ? cmd + 5 : "";
        while (*arg == ' ') ++arg;
        abortAsyncPoll();
        scanBus(arg);
    } else {
        Serial.println("Perintah tidak dikenal. Ketik 'help' untuk daftar perintah.");
        outcome = "INVALID";
    }

    if (fromHa) {
        g_energy_console_buf.set_command_outcome(cmd, outcome);
#if !ENERGY_DEBUG_SERIAL_ONLY
        forceConsolePub = true;
#endif
    }
}

#if !ENERGY_DEBUG_SERIAL_ONLY
void processMqttCommands(uint32_t now) {
    if (maintUnlock && (now - maintUnlockMs) >= ENERGY_MAINT_UNLOCK_TIMEOUT_MS) {
        maintUnlock = false;
        maintUnlockMs = 0;
        Serial.println("[HA] Maintenance Unlock auto-relocked (timeout)");
        forceConsolePub = true;
    }

    while (energyCmdCount > 0u) {
        EnergyMqttCmdItem item = energyCmdQueue[energyCmdHead];
        energyCmdHead = (energyCmdHead + 1u) % kEnergyCmdQueueCap;
        energyCmdCount--;

        EnergyHaActionCmd act{};
        if (!parse_energy_ha_command(item.suffix, item.payload, maintUnlock, act)) {
            if (std::strcmp(item.suffix, "serial_cmd") == 0 ||
                std::strcmp(item.suffix, "serial_preset") == 0) {
                const char* errCode = (act.type == ENERGY_ACT_DENIED_LOCKED) ? "DENIED_LOCKED" : "INVALID";
                g_energy_console_buf.set_command_outcome(act.text_val, errCode);
                if (act.type == ENERGY_ACT_DENIED_LOCKED) {
                    Serial.printf("[HA CLI] DENIED: aktifkan Maintenance Unlock untuk '%s'\n", act.text_val);
                } else {
                    Serial.printf("[HA CLI] INVALID: perintah '%s' tidak dikenal\n", act.text_val);
                }
                forceConsolePub = true;
            } else {
                Serial.printf("[HA CMD] INVALID (%s=%s)\n", item.suffix, item.payload);
            }
            continue;
        }

        switch (act.type) {
            case ENERGY_ACT_SET_MAINT_UNLOCK:
                maintUnlock = act.bool_val;
                maintUnlockMs = act.bool_val ? millis() : 0u;
                Serial.printf("[HA CMD] Maintenance Unlock -> %s\n", act.bool_val ? "ON" : "OFF");
                forceConsolePub = true;
                break;
            case ENERGY_ACT_SET_SERIAL_STREAM:
                g_energy_console_buf.set_stream_enabled(act.bool_val);
                Serial.printf("[HA CLI] Serial Live Stream -> %s\n", act.bool_val ? "ON" : "OFF");
                forceConsolePub = true;
                break;
            case ENERGY_ACT_SERIAL_CLEAR:
                g_energy_console_buf.clear();
                forceConsolePub = true;
                break;
            case ENERGY_ACT_SERIAL_PRESET_NOOP:
                break;
            case ENERGY_ACT_SERIAL_CMD:
                Serial.printf("[HA CLI] > %s\n", act.text_val);
                executeCliCommand(act.text_val, true);
                break;
            default:
                break;
        }
    }
}
#endif

void handleSerialCli() {
    static char cmdBuf[48];
    static size_t pos = 0;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            if (pos == 0) continue;
            cmdBuf[pos] = '\0';
            pos = 0;
            executeCliCommand(cmdBuf, false);
        } else if (pos < sizeof(cmdBuf) - 1) {
            cmdBuf[pos++] = c;
        }
    }
}

} // namespace

void setup() {
    if (kPvDirection >= 0) {
        digitalWrite(kPvDirection, LOW);
        pinMode(kPvDirection, OUTPUT);
        digitalWrite(kPvDirection, LOW);
    }
    if (ENERGY_ENABLE_GRID) {
        pinMode(activeGridTx(), OUTPUT);
        digitalWrite(activeGridTx(), HIGH);
    }
    if (ENERGY_ENABLE_LOAD) {
        pinMode(activeLoadTx(), OUTPUT);
        digitalWrite(activeLoadTx(), HIGH);
    }
    startConsole();
    delay(250);
    Serial.printf("\n[ENERGY] Monitor %s v%s prefix=%s reset=%d\n",
                  kClientId, kSwVersion, kMqttPrefix, static_cast<int>(esp_reset_reason()));
    Serial.printf("[PZEM] grid %s UART1 RX=%d TX=%d addr=0x%02X\n",
                  ENERGY_ENABLE_GRID ? "enabled" : "disabled", activeGridRx(), activeGridTx(),
                  static_cast<unsigned>(ENERGY_GRID_ADDR));
    Serial.printf("[PZEM] load %s UART1 mux RX=%d TX=%d addr=0x%02X poll=%lums\n",
                  ENERGY_ENABLE_LOAD ? "enabled" : "disabled", activeLoadRx(), activeLoadTx(),
                  static_cast<unsigned>(ENERGY_LOAD_ADDR), static_cast<unsigned long>(kPollMs));
#if ENERGY_ENABLE_PV
    Serial.printf("[PZEM] pv UART2 RX=%d TX=%d DE=%d addr=0x%02X shunt=%uA design_voc=%uV\n",
                  kPvRx, kPvTx, kPvDirection, static_cast<unsigned>(ENERGY_PV_ADDR),
                  static_cast<unsigned>(kPvShuntAmps),
                  static_cast<unsigned>(ENERGY_PV_DESIGN_VOC_V));
    ensurePvUart();
#else
    Serial.printf("[PZEM] pv disabled (UART2 RX=%d TX=%d DE=%d siap untuk CLI 'pv'/'scan')\n",
                  kPvRx, kPvTx, kPvDirection);
#endif
    if (ENERGY_ENABLE_GRID) ensureGridUart();
    else if (ENERGY_ENABLE_LOAD) ensureLoadUart();

#if ENERGY_DEBUG_SERIAL_ONLY
    Serial.println("[DEBUG] ENERGY_DEBUG_SERIAL_ONLY=1: Wi-Fi & MQTT/HA disabled");
#else
    std::snprintf(onlineTopic, sizeof(onlineTopic), "%s/status", kMqttPrefix);

    if (!kWifiConfigured) {
        Serial.printf("[CONFIG] Wi-Fi SSID=%s MQTT host=%s (polling lokal & CLI tetap aktif)\n",
                      ENERGY_WIFI_SSID[0] ? "set" : "missing", ENERGY_MQTT_HOST[0] ? "set" : "missing");
    } else {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.setSleep(false);
        Serial.println("[WiFi] Connecting");
        lastWifiAttempt = millis();
        WiFi.begin(ENERGY_WIFI_SSID, ENERGY_WIFI_PASSWORD);
        if (kNetworkConfigured) {
            mqtt.setServer(ENERGY_MQTT_HOST, ENERGY_MQTT_PORT);
            mqtt.setSocketTimeout(1);
            mqtt.setKeepAlive(15);
            mqtt.setCallback(handleMqttCallback);
            if (!mqtt.setBufferSize(1600)) Serial.println("[MQTT] Could not allocate discovery buffer");
        } else {
            Serial.println("[CONFIG] MQTT host unset (Wi-Fi & OTA aktif, MQTT nonaktif)");
        }
    }
#endif
    Serial.println("Ketik 'help' untuk perintah diagnosa Serial Monitor.");
}

void loop() {
    handleSerialCli();

    const uint32_t now = millis();
#if !ENERGY_DEBUG_SERIAL_ONLY
    if (kWifiConfigured && ensureWifi(now)) {
#if ENERGY_ENABLE_OTA
        ensureOta();
        ArduinoOTA.handle();
#endif
        if (kNetworkConfigured && !isOtaActive()) {
            if (ensureMqtt(now)) {
                processMqttCommands(now);
                publishNextDiscoveryStep();
                publishConsoleState(now);
            }
        }
    }
#endif

    if (now - lastHealthLog >= kHealthLogMs) {
        lastHealthLog = now;
#if ENERGY_DEBUG_SERIAL_ONLY
        Serial.printf("[HEALTH] uptime=%lus heap=%luB GRID=%s LOAD=%s PV=%s (serial-only debug)\n",
                      static_cast<unsigned long>(now / 1000UL),
                      static_cast<unsigned long>(ESP.getFreeHeap()),
                      ENERGY_ENABLE_GRID ? "ON" : "OFF",
                      ENERGY_ENABLE_LOAD ? "ON" : "OFF",
                      ENERGY_ENABLE_PV ? "ON" : "OFF");
#else
        Serial.printf("[HEALTH] uptime=%lus heap=%luB WiFi=%s RSSI=%d dBm MQTT=%s conn=%lu GRID=%s LOAD=%s PV=%s\n",
                      static_cast<unsigned long>(now / 1000UL),
                      static_cast<unsigned long>(ESP.getFreeHeap()),
                      WiFi.status() == WL_CONNECTED ? "OK" : "DOWN",
                      WiFi.status() == WL_CONNECTED ? static_cast<int>(WiFi.RSSI()) : 0,
                      mqttOnline ? "OK" : "DOWN",
                      static_cast<unsigned long>(mqttConnections),
                      ENERGY_ENABLE_GRID ? "ON" : "OFF",
                      ENERGY_ENABLE_LOAD ? "ON" : "OFF",
                      ENERGY_ENABLE_PV ? "ON" : "OFF");
#endif
        if (!ENERGY_ENABLE_GRID && !ENERGY_ENABLE_PV && !ENERGY_ENABLE_LOAD) {
            Serial.println("[HEALTH] Polling otomatis NONAKTIF (GRID/LOAD/PV=0 di energy_local.h). Ketik 'grid', 'load', 'pv', 'scan', atau ubah ke 1.");
        }
    }

    if (isOtaActive() && pollState != POLL_IDLE) {
        abortAsyncPoll();
    }
    if (!isOtaActive() && (pollState != POLL_IDLE || pollImmediately || now - lastPoll >= kPollMs)) {
        if (pollState == POLL_IDLE) {
            pollImmediately = false;
            lastPoll = now;
        }
        runPollCycle();
    }
    delay(2);
}
