#include "../ihf6200/firmware/samoto_energy_monitor_ihf6200/pzem_protocol.hpp"
#include "../ihf6200/firmware/samoto_energy_monitor_ihf6200/energy_console_codec.hpp"

#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>

using energy::Read;

template <size_t N>
void setCrc(uint8_t (&frame)[N]) {
    const uint16_t check = energy::crc16(frame, N - 2);
    frame[N - 2] = static_cast<uint8_t>(check);
    frame[N - 1] = static_cast<uint8_t>(check >> 8);
}

int main() {
    uint8_t request[8];
    const uint8_t acRead[] = {0x01, 0x04, 0x00, 0x00, 0x00, 0x0A, 0x70, 0x0D};
    energy::buildRequest(Read::Ac, 0x01, request);
    assert(std::memcmp(request, acRead, sizeof(request)) == 0);
    energy::buildRequest(Read::Pv, 0x01, request);
    assert(request[1] == 0x04 && request[3] == 0 && request[5] == 8);
    energy::buildRequest(Read::PvShunt, 0x01, request);
    assert(request[1] == 0x03 && request[3] == 3 && request[5] == 1);

    uint8_t ac[25] = {
        0x01, 0x04, 20,
        0x08, 0xFC, 0x11, 0x94, 0x00, 0x01, 0xF5, 0x90, 0x00, 0x01,
        0xE2, 0x40, 0x00, 0x01, 0x01, 0xF4, 0x00, 0x4E, 0x00, 0x00
    };
    setCrc(ac);
    energy::Sample sample;
    assert(energy::responseError(ac, sizeof(ac), 0xF8, Read::Ac) == nullptr);
    assert(energy::decodeAc(ac, sizeof(ac), 0xF8, sample));
    assert(sample.voltageV == 230.0f && sample.frequencyHz == 50.0f);
    assert(std::fabs(sample.currentA - 70.036f) < 0.001f);
    assert(std::fabs(sample.powerW - 12840.0f) < 0.01f);
    assert(std::fabs(sample.powerFactor - 0.78f) < 0.001f && sample.energyWh == 123456);
    char message[192];
    int size = energy::encodeAc(sample, message, sizeof(message));
    assert(size > 0 && size < static_cast<int>(sizeof(message)));
    assert(std::strstr(message, "\"reason\":\"ok\"") &&
           std::strstr(message, "\"energy_wh\":123456") &&
           std::strstr(message, "\"power_factor\":0.78"));

    assert(!energy::decodeAc(ac, sizeof(ac) - 1, 0xF8, sample));
    assert(std::strcmp(energy::responseError(ac, sizeof(ac) - 1, 0xF8, Read::Ac), "length") == 0);
    assert(!energy::decodeAc(ac, sizeof(ac), 0x02, sample));
    assert(std::strcmp(energy::responseError(ac, sizeof(ac), 0x02, Read::Ac), "address") == 0);
    ac[1] = 0x03;
    assert(std::strcmp(energy::responseError(ac, sizeof(ac), 0x01, Read::Ac), "function") == 0);
    ac[1] = 0x04;
    ac[2] = 19;
    assert(std::strcmp(energy::responseError(ac, sizeof(ac), 0x01, Read::Ac), "byte_count") == 0);
    ac[2] = 20;
    ac[24] ^= 0x80;
    assert(!energy::decodeAc(ac, sizeof(ac), 0x01, sample));
    assert(std::strcmp(energy::responseError(ac, sizeof(ac), 0x01, Read::Ac), "crc") == 0);
    ac[20] = 0x64; // PF now exceeds the meter's 0–1 scale.
    ac[19] = 1;
    setCrc(ac);
    assert(!energy::decodeAc(ac, sizeof(ac), 0x01, sample));
    assert(energy::responseError(ac, sizeof(ac), 0x01, Read::Ac) == nullptr);
    {
        energy::Sample scaledAc = sample;
        scaledAc.voltageV = 222.0f;
        scaledAc.currentA = 4.170f;
        scaledAc.powerW = 900.0f;
        scaledAc.energyWh = 31230UL;
        scaledAc.frequencyHz = 50.0f;
        scaledAc.powerFactor = 0.97f;

        energy::Sample unity = scaledAc;
        energy::applyAcScale(unity, 1.0f);
        assert(unity.powerW == 900.0f && unity.currentA == 4.170f && unity.energyWh == 31230UL);

        energy::Sample trimmed = scaledAc;
        energy::applyAcScale(trimmed, 0.97f);
        assert(trimmed.voltageV == 222.0f && trimmed.frequencyHz == 50.0f && trimmed.powerFactor == 0.97f);
        assert(std::fabs(trimmed.powerW - 873.0f) < 0.1f);
        assert(std::fabs(trimmed.currentA - 4.0449f) < 0.002f);
        assert(trimmed.energyWh == 30293UL);

        energy::Sample invalidLow = scaledAc;
        energy::applyAcScale(invalidLow, 0.5f);
        assert(invalidLow.powerW == 900.0f && invalidLow.energyWh == 31230UL);
        energy::Sample invalidHigh = scaledAc;
        energy::applyAcScale(invalidHigh, 2.0f);
        assert(invalidHigh.powerW == 900.0f && invalidHigh.energyWh == 31230UL);
    }

    uint8_t pv[21] = {
        0xF8, 0x04, 16,
        0x55, 0xF0, 0x02, 0xEE, 0x40, 0x74, 0x00, 0x00,
        0xD0, 0x90, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00
    };
    setCrc(pv);
    assert(energy::decodePv(pv, sizeof(pv), 0xF8, sample));
    assert(sample.voltageV == 220.0f && sample.currentA == 7.5f && sample.powerW == 1650.0f);
    assert(sample.energyWh == 118928);
    assert(energy::encodePv(sample, message, sizeof(message)) > 0);
    assert(std::strstr(message, "\"voltage_v\":220.00") && std::strstr(message, "\"energy_wh\":118928"));
    pv[3] = 0x75;
    pv[4] = 0x31; // 300.01 V
    setCrc(pv);
    assert(!energy::decodePv(pv, sizeof(pv), 0xF8, sample));

    uint8_t shunt[] = {0x01, 0x03, 0x02, 0x00, 0x00, 0x00, 0x00};
    setCrc(shunt);
    assert(energy::is100AmpShunt(shunt, sizeof(shunt), 0xF8));
    shunt[4] = 1;
    setCrc(shunt);
    assert(!energy::is100AmpShunt(shunt, sizeof(shunt), 0xF8));
    assert(!energy::validResponse(shunt, sizeof(shunt), 0x01, Read::Pv));
    const uint8_t exceptionFrame[] = {0x01, 0x84, 0x02, 0xC2, 0xC1};
    assert(!energy::decodeAc(exceptionFrame, sizeof(exceptionFrame), 0x01, sample));

    // New CLI diagnostic helpers in pzem_protocol.hpp
    ac[20] = 0x4E;
    ac[19] = 0x00;
    ac[21] = 0xFF;
    ac[22] = 0xFF; // alarm = 0xFFFF
    setCrc(ac);
    assert(energy::decodeAcAlarm(ac, sizeof(ac)) == 0xFFFF);
    assert(energy::decodeAcAlarm(nullptr, 25) == 0);
    assert(energy::decodeAcAlarm(ac, 22) == 0);

    pv[15] = 0xFF;
    pv[16] = 0xFF; // OV alarm = 0xFFFF
    pv[17] = 0x00;
    pv[18] = 0x00; // UV alarm = 0x0000
    setCrc(pv);
    uint16_t ovAlarm = 0;
    uint16_t uvAlarm = 1;
    assert(energy::decodePvAlarms(pv, sizeof(pv), ovAlarm, uvAlarm));
    assert(ovAlarm == 0xFFFF && uvAlarm == 0x0000);
    assert(!energy::decodePvAlarms(pv, 18, ovAlarm, uvAlarm));

    uint16_t shuntCode = 99;
    shunt[4] = 0;
    setCrc(shunt);
    assert(energy::decodePvShuntCode(shunt, sizeof(shunt), 0xF8, shuntCode) && shuntCode == 0);
    assert(std::strcmp(energy::shuntCodeName(0), "100A (0x0000)") == 0);
    assert(std::strcmp(energy::shuntCodeName(1), "50A (0x0001)") == 0);
    assert(std::strcmp(energy::shuntCodeName(2), "200A (0x0002)") == 0);
    assert(std::strcmp(energy::shuntCodeName(3), "300A (0x0003)") == 0);
    assert(std::strcmp(energy::shuntCodeName(9), "unknown") == 0);
    {
      assert(energy::shuntCodeRatedAmps(0) == 100);
      assert(energy::shuntCodeRatedAmps(1) == 50);
      assert(energy::shuntCodeRatedAmps(2) == 200);
      assert(energy::shuntCodeRatedAmps(3) == 300);
      assert(energy::shuntCodeRatedAmps(4) == 0);
      assert(std::fabs(energy::shuntScaleFactor(200, 100) - 2.0f) < 0.001f);
      assert(std::fabs(energy::shuntScaleFactor(200, 200) - 1.0f) < 0.001f);
      assert(std::fabs(energy::shuntScaleFactor(300, 100) - 3.0f) < 0.001f);

      // Raw PV frame: 108.90 V (0x2A8A), 5.08 A (0x01FC), 553.0 W (0x159A), 3738 Wh (0x0E9A).
      uint8_t pvScaled[] = {0xF8, 0x04, 0x10, 0x2A, 0x8A, 0x01, 0xFC,
                            0x15, 0x9A, 0x00, 0x00, 0x0E, 0x9A, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
      setCrc(pvScaled);
      energy::Sample scaled200;
      assert(energy::decodePv(pvScaled, sizeof(pvScaled), 0xF8, scaled200, 200, 100));
      assert(std::fabs(scaled200.voltageV - 108.90f) < 0.01f);
      assert(std::fabs(scaled200.currentA - 10.16f) < 0.02f);
      assert(std::fabs(scaled200.powerW - 1106.0f) < 0.5f);
      assert(scaled200.energyWh == 7476UL);

      energy::Sample native200;
      assert(energy::decodePv(pvScaled, sizeof(pvScaled), 0xF8, native200, 200, 200));
      assert(std::fabs(native200.voltageV - 108.90f) < 0.01f);
      assert(std::fabs(native200.currentA - 5.08f) < 0.02f);
      assert(std::fabs(native200.powerW - 553.0f) < 0.2f);
      assert(native200.energyWh == 3738UL);

      energy::Sample scaled300;
      assert(energy::decodePv(pvScaled, sizeof(pvScaled), 0xF8, scaled300, 300, 100));
      assert(std::fabs(scaled300.voltageV - 108.90f) < 0.01f);
      assert(std::fabs(scaled300.currentA - 15.24f) < 0.02f);
      assert(std::fabs(scaled300.powerW - 1659.0f) < 0.5f);
      assert(scaled300.energyWh == 11214UL);
    }

    char hexBuf[12];
    assert(energy::formatHexFrame(acRead, 8, hexBuf, sizeof(hexBuf)) == 11);
    assert(std::strcmp(hexBuf, "01 04 00 00") == 0);
    char fullHex[32];
    assert(energy::formatHexFrame(acRead, 8, fullHex, sizeof(fullHex)) == 23);
    assert(std::strcmp(fullHex, "01 04 00 00 00 0A 70 0D") == 0);
    assert(energy::formatHexFrame(acRead, 0, fullHex, sizeof(fullHex)) == 0 && fullHex[0] == '\0');

    // Energy Monitor MQTT Discovery & Serial Console command tests
    {
        assert(energy_discovery_entity_count() == 8u);
        char topic[160];
        char payload[ENERGY_HA_MAX_PAYLOAD + 64];
        bool saw_conn = false, saw_console = false, saw_cmd = false, saw_unlock = false;
        for (size_t i = 0u; i < energy_discovery_entity_count(); ++i) {
            assert(build_energy_discovery_payload(
                i, "samoto_energy_ihf6200", "Monitoring Energi IHF6200",
                "samoto_energy/ihf6200", "2.2.0",
                topic, sizeof(topic), payload, sizeof(payload)));
            size_t plen = std::strlen(payload);
            assert(plen > 0u && plen <= ENERGY_HA_MAX_PAYLOAD);
            std::string tstr(topic);
            std::string pstr(payload, plen);
            if (tstr == "homeassistant/binary_sensor/samoto_energy_ihf6200/connectivity/config") saw_conn = true;
            if (tstr == "homeassistant/sensor/samoto_energy_ihf6200/serial_console/config") {
                saw_console = true;
                assert(pstr.find("\"json_attributes_topic\":\"samoto_energy/ihf6200/console\"") != std::string::npos);
            }
            if (tstr == "homeassistant/text/samoto_energy_ihf6200/serial_cmd/config") {
                saw_cmd = true;
                assert(pstr.find("\"command_topic\":\"samoto_energy/ihf6200/cmd/serial_cmd\"") != std::string::npos);
            }
            if (tstr == "homeassistant/switch/samoto_energy_ihf6200/sw_maint_unlock/config") {
                saw_unlock = true;
                assert(pstr.find("\"command_topic\":\"samoto_energy/ihf6200/cmd/maint_unlock\"") != std::string::npos);
            }
        }
        assert(saw_conn && saw_console && saw_cmd && saw_unlock);

        EnergyHaActionCmd act{};
        for (const char* safe_cmd : {"help", "status", "diag", "pins", "net", "mqtt", "mqtt republish",
                                     "poll", "loadpoll", "loaddbg", "autolog", "grid", "grid 1", "grid 0xF8", "load",
                                     "load 1", "load 0xF8", "pv", "pv 2", "scan", "scan grid",
                                     "scan load", "scan pv"}) {
            assert(parse_energy_ha_command("serial_cmd", safe_cmd, false, act));
            assert(act.type == ENERGY_ACT_SERIAL_CMD);
        }
        assert(parse_energy_ha_command("serial_preset", "-- pilih --", false, act));
        assert(act.type == ENERGY_ACT_SERIAL_PRESET_NOOP);
        assert(parse_energy_ha_command("maint_unlock", "ON", false, act));
        assert(act.type == ENERGY_ACT_SET_MAINT_UNLOCK && act.bool_val);

        for (const char* locked_cmd : {"raw", "gridswap", "gridburst", "pvswap", "pvburst", "loadswap", "loadburst", "resetdiag", "reboot"}) {
            assert(!parse_energy_ha_command("serial_cmd", locked_cmd, false, act));
            assert(act.type == ENERGY_ACT_DENIED_LOCKED);
            assert(parse_energy_ha_command("serial_cmd", locked_cmd, true, act));
            assert(act.type == ENERGY_ACT_SERIAL_CMD);
        }
        for (const char* bad_cmd : {"", "grid 999", "load 999", "load abc", "pv abc", "scan inv", "unknown"}) {
            assert(!parse_energy_ha_command("serial_cmd", bad_cmd, true, act));
            assert(act.type == ENERGY_ACT_INVALID);
        }

        SerialConsoleBuffer cbuf;
        cbuf.append_bytes("[PZEM] grid ok\n[PZEM] pv ok\n", 30u, 15000u);
        cbuf.set_command_outcome("diag", "OK");
        ConsoleSnapshot snap{};
        cbuf.take_snapshot(snap, true, 295u, true);
        assert(snap.line_count == 2u);
        assert(build_console_state_json(snap, payload, sizeof(payload)) > 0u);
        assert(std::strstr(payload, "\"maint_unlock\":true") != nullptr);
        assert(std::strstr(payload, "\"maint_rem_s\":295") != nullptr);
    }

    std::cout << "PZEM read-only protocol, telemetry & console PASS\n";
}
