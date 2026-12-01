#include <Arduino.h>
#include <cstdint>
#include <cstddef>

// Standalone PZEM-004T V3 Serial Monitor Debugger (tanpa Wi-Fi / MQTT / HA).
//
// Mode 1 (USE_UART0_RX0_TX0 = 1):
//   Pakai pin RX0 (GPIO3) & TX0 (GPIO1) bergantian dengan USB Serial Monitor.
//   PENTING: Cabut kabel RX0/TX0 saat Upload sketch, pasang kembali setelah selesai upload!
//   Wiring: PZEM TX -> RX0 (GPIO3), PZEM RX -> TX0 (GPIO1), GND -> GND.
//
// Mode 0 (USE_UART0_RX0_TX0 = 0):
//   Pakai UART1 pada PZEM_RX_PIN & PZEM_TX_PIN (default GPIO27 & GPIO26).
//   Wiring: PZEM TX -> PZEM_RX_PIN, PZEM RX -> PZEM_TX_PIN, GND -> GND.
//
// Buka Serial Monitor di 115200 baud.

#define USE_UART0_RX0_TX0 1

#if !USE_UART0_RX0_TX0
constexpr int8_t PZEM_RX_PIN = 27;
constexpr int8_t PZEM_TX_PIN = 26;
#endif
constexpr uint8_t PZEM_ADDR = 0xF8; // 0xF8 = general address (1 meter di bus), atau ganti 0x01..0xF7
constexpr uint32_t PZEM_BAUD = 9600;
constexpr uint32_t CONSOLE_BAUD = 115200;
constexpr uint32_t POLL_INTERVAL_MS = 2000;
constexpr uint32_t REPLY_TIMEOUT_MS = 300;

namespace {

uint16_t modbusCrc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001) : static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

uint16_t readU16(const uint8_t* p) {
    return (static_cast<uint16_t>(p[0]) << 8) | p[1];
}

uint32_t readU32LowWordFirst(const uint8_t* p) {
    return static_cast<uint32_t>(readU16(p)) | (static_cast<uint32_t>(readU16(p + 2)) << 16);
}

void printHex(const char* label, const uint8_t* buf, size_t len) {
    Serial.print(label);
    for (size_t i = 0; i < len; ++i) {
        Serial.printf("%02X", static_cast<unsigned>(buf[i]));
        if (i + 1 < len) Serial.print(' ');
    }
    Serial.println();
}

void startConsole() {
    Serial.begin(CONSOLE_BAUD, SERIAL_8N1, 3, 1);
    Serial.setDebugOutput(false);
}

size_t transactPzem(const uint8_t* req, size_t reqLen, uint8_t* rx, size_t rxCap) {
#if USE_UART0_RX0_TX0
    Serial.flush();
    Serial.end();
    Serial.begin(PZEM_BAUD, SERIAL_8N1, 3, 1);
    Serial.setDebugOutput(false);
    HardwareSerial& bus = Serial;
#else
    HardwareSerial& bus = Serial1;
#endif

    while (bus.available()) (void)bus.read();
    bus.write(req, reqLen);
    bus.flush();

    size_t rxLen = 0;
    const uint32_t start = millis();
    while (rxLen < rxCap && (millis() - start) < REPLY_TIMEOUT_MS) {
        if (bus.available()) {
            rx[rxLen++] = static_cast<uint8_t>(bus.read());
        } else {
            delay(1);
        }
    }

#if USE_UART0_RX0_TX0
    Serial.end();
    startConsole();
    delay(10);
    Serial.println();
#endif
    return rxLen;
}

void pollOnce() {
    uint8_t req[8] = {PZEM_ADDR, 0x04, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00};
    const uint16_t txCrc = modbusCrc16(req, 6);
    req[6] = static_cast<uint8_t>(txCrc & 0xFF);
    req[7] = static_cast<uint8_t>(txCrc >> 8);

    uint8_t rx[25] = {};
    const size_t rxLen = transactPzem(req, sizeof(req), rx, sizeof(rx));

    printHex("[TX] ", req, sizeof(req));
    if (rxLen == 0) {
        Serial.println("[RX] <timeout - tidak ada balasan dari PZEM-004T>");
        Serial.println("     Cek: TX/RX silang, common GND, VCC PZEM 5V/3.3V, dan tegangan AC 220V terpasang.");
        return;
    }

    printHex("[RX] ", rx, rxLen);

    if (rxLen != 25) {
        Serial.printf("[ERR] Panjang frame=%u/25\n", static_cast<unsigned>(rxLen));
        return;
    }
    const uint16_t rxCrc = static_cast<uint16_t>(rx[23]) | (static_cast<uint16_t>(rx[24]) << 8);
    const uint16_t calcCrc = modbusCrc16(rx, 23);
    if (rxCrc != calcCrc) {
        Serial.printf("[ERR] CRC mismatch rx=0x%04X calc=0x%04X\n",
                      static_cast<unsigned>(rxCrc), static_cast<unsigned>(calcCrc));
        return;
    }
    if (rx[1] != 0x04 || rx[2] != 20) {
        Serial.printf("[ERR] Header tidak valid func=0x%02X byteCount=%u\n",
                      static_cast<unsigned>(rx[1]), static_cast<unsigned>(rx[2]));
        return;
    }

    const uint8_t* d = rx + 3;
    const float voltageV = readU16(d + 0) / 10.0f;
    const float currentA = readU32LowWordFirst(d + 2) / 1000.0f;
    const float powerW = readU32LowWordFirst(d + 6) / 10.0f;
    const uint32_t energyWh = readU32LowWordFirst(d + 10);
    const float freqHz = readU16(d + 14) / 10.0f;
    const float pf = readU16(d + 16) / 100.0f;
    const uint16_t alarm = readU16(d + 18);

    Serial.printf("[OK] addr=0x%02X V=%.1fV I=%.3fA P=%.1fW E=%luWh f=%.1fHz PF=%.2f alarm=0x%04X\n",
                  static_cast<unsigned>(rx[0]), voltageV, currentA, powerW,
                  static_cast<unsigned long>(energyWh), freqHz, pf, static_cast<unsigned>(alarm));
}

} // namespace

void setup() {
    startConsole();
    delay(300);
    Serial.println();
    Serial.println("=== PZEM-004T V3 Standalone Debugger ===");
#if USE_UART0_RX0_TX0
    Serial.printf("Mode UART0: RX0=GPIO3 TX0=GPIO1 baud=%lu addr=0x%02X\n",
                  static_cast<unsigned long>(PZEM_BAUD), static_cast<unsigned>(PZEM_ADDR));
#else
    Serial.printf("Mode UART1: RX=GPIO%d TX=GPIO%d baud=%lu addr=0x%02X\n",
                  PZEM_RX_PIN, PZEM_TX_PIN, static_cast<unsigned long>(PZEM_BAUD),
                  static_cast<unsigned>(PZEM_ADDR));
    Serial1.begin(PZEM_BAUD, SERIAL_8N1, PZEM_RX_PIN, PZEM_TX_PIN);
#endif
}

void loop() {
    pollOnce();
    delay(POLL_INTERVAL_MS);
}
