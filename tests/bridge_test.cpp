#include "../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp"
#include "../ihf6200/firmware/shoto_samoto_bridge_ihf6200/oled_soc_display.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

static std::vector<uint8_t> from_hex(const char* s) {
    std::vector<uint8_t> v;
    while (s[0] && s[1]) {
        if (s[0] == ' ') { ++s; continue; }
        int hi = hex_val(s[0]), lo = hex_val(s[1]);
        assert(hi >= 0 && lo >= 0);
        v.push_back(static_cast<uint8_t>((hi << 4) | lo));
        s += 2;
    }
    return v;
}

static bool verify_ydt_checksum(const char* frame, size_t len) {
    char ver[3], adr[3], cid1[3], rtn[3];
    const char* info = nullptr;
    size_t info_len = 0;
    return validate_ydt1363_frame(frame, len, ver, adr, cid1, rtn, info, info_len);
}

int main() {
    PolicyLimits lim{};

    // 1. Shoto BMS Modbus V1.2 official PDF p.10 golden TX + RX
    {
        uint8_t tx[8];
        build_shoto_modbus_v12_req(0x27, tx);
        auto exp_tx = from_hex("27040FFF00278432");
        assert(std::memcmp(tx, exp_tx.data(), 8) == 0);

        auto rx = from_hex(
            "27044E"
            "13EB271001F402B202BC0000000008001388271003E80000000F"
            "0D4E0D480D3D0D4A0D400D480D460D470D3E0D400D4F0D540D470D4C0D4DFFFF"
            "000402BC028A02BC02BC0078041A012C14C816082820");
        PackState st{};
        assert(parse_shoto_modbus_v12_resp(rx.data(), rx.size(), 0x27, 1000, lim, st));
        assert(std::fabs(st.core.bus_v - 50.99f) < 0.01f);
        assert(std::fabs(st.core.bus_a - 0.0f) < 0.01f);
        assert(std::fabs(st.core.soc - 50.0f) < 0.01f);
        assert(std::fabs(st.ext.soh - 100.0f) < 0.01f);
        assert(std::fabs(st.core.capacity_ah - 100.0f) < 0.01f);
        assert(st.ext.cell_count == 15);
        assert(st.ext.cell_mv[0] == 3406);
        assert(st.ext.cell_mv[14] == 3405);
        assert(st.ext.min_cell_mv == 3389); // 0x0D3D
        assert(st.ext.max_cell_mv == 3412); // 0x0D54
        assert(st.ext.fault_flags == 0x00);
        assert(st.ext.status_flags == 0x08);
        assert(!st.core.allow_charge);      // bit2 = 0 in 0x0800
        assert(st.core.allow_discharge);    // bit3 = 1 in 0x0800
        assert(std::fabs(st.core.cvl - 54.4f) < 0.01f); // capped from 56.4V to safe 54.4V
    }

    // 2. TianBangda Binary (TBD) golden TX + RX decode
    {
        uint8_t tx[6];
        build_tbd_binary_req(1, 0x7C, 0x01, tx);
        auto exp_tx = from_hex("7C010100020D");
        assert(std::memcmp(tx, exp_tx.data(), 6) == 0);

        uint8_t rx[86] = {0};
        rx[0] = 0x7C; rx[1] = 0x01; rx[5] = 15;
        for (int i = 0; i < 15; ++i) {
            uint16_t mv = static_cast<uint16_t>(3300 + i);
            rx[6 + 2 * i] = static_cast<uint8_t>((mv >> 8) & 0x1F);
            rx[7 + 2 * i] = static_cast<uint8_t>(mv & 0xFF);
        }
        size_t c = 30;
        // Current +12.50 A charging -> 30000 - 1250 = 28750 (0x704E)
        rx[8 + c] = 0x70; rx[9 + c] = 0x4E;
        // SOC 75.00% -> 7500 (0x1D4C)
        rx[12 + c] = 0x1D; rx[13 + c] = 0x4C;
        // Cap 100.00 Ah -> 10000 (0x2710)
        rx[16 + c] = 0x27; rx[17 + c] = 0x10;
        rx[19 + c] = 5;
        for (int k = 0; k < 5; ++k) rx[21 + c + 2 * k] = static_cast<uint8_t>(75 + k);
        size_t b = 40;
        rx[34 + b] = 0x00; rx[35 + b] = 0x0A; // 10 cycles
        rx[38 + b] = 0x14; rx[39 + b] = 0xA0; // 52.80 V
        rx[42 + b] = 0x27; rx[43 + b] = 0x10; // 100.00% SOH
        rx[84] = tbd_checksum(rx, 84);
        rx[85] = 0x0D;

        PackState st{};
        assert(parse_tbd_binary_resp(rx, sizeof(rx), 1, 2000, lim, st));
        assert(std::fabs(st.core.bus_a - 12.5f) < 0.01f);
        assert(std::fabs(st.core.soc - 75.0f) < 0.01f);
        assert(std::fabs(st.core.bus_v - 52.80f) < 0.01f);
        assert(st.ext.cycles == 10);
        assert(std::fabs(st.ext.min_temp_c - 25.0f) < 0.01f);
        assert(std::fabs(st.ext.max_temp_c - 29.0f) < 0.01f);
    }

    // 3. TianBangda YD/T 1363.3 DOC V2.8 golden TX + RX decode
    {
        char tx[64];
        size_t n = build_tbd_1363_req(1, 0x42, tx, sizeof(tx));
        assert(n > 0 && std::strcmp(tx, "~26004642E00201FD30\r") == 0);
        n = build_tbd_1363_req(1, 0x44, tx, sizeof(tx));
        assert(n > 0 && std::strcmp(tx, "~26004644E00201FD2E\r") == 0);
        n = build_tbd_1363_req(1, 0x4F, tx, sizeof(tx));
        assert(n > 0 && std::strcmp(tx, "~2600464F0000FD94\r") == 0);

        char rx[256];
        // Build valid CID2=42 response: 15 cells = 3.300V, 2 temps = 25.0C, I = +5.00A, V = 49.50V, Rem = 80Ah, Full = 100Ah, Cyc = 5
        const char* payload =
            "00010F"
            "0CE40CE40CE40CE40CE40CE40CE40CE40CE40CE40CE40CE40CE40CE40CE4"
            "020BA50BA5"
            "01F413561F400227100005";
        size_t rlen = build_ydt1363_frame("26", "00", "46", "00", payload, rx, sizeof(rx));
        PackState st{};
        assert(parse_tbd_1363_42_resp(rx, rlen, 1, 2000, lim, st));
        assert(std::fabs(st.core.bus_v - 49.50f) < 0.01f);
        assert(std::fabs(st.core.bus_a - 5.00f) < 0.01f);
        assert(std::fabs(st.core.soc - 80.00f) < 0.01f);
    }

    // 4. SmartLi DC/DC Modbus block parse
    {
        uint8_t tx[8];
        build_smartli_dcdc_req(1, 0x0000, 7, tx);
        assert(tx[0] == 1 && tx[1] == 4);

        auto build_mb_resp = [](uint8_t addr, const uint16_t* regs, size_t cnt, std::vector<uint8_t>& out) {
            out.clear();
            out.push_back(addr);
            out.push_back(0x04);
            out.push_back(static_cast<uint8_t>(cnt * 2));
            for (size_t i = 0; i < cnt; ++i) {
                out.push_back(static_cast<uint8_t>(regs[i] >> 8));
                out.push_back(static_cast<uint8_t>(regs[i] & 0xFF));
            }
            uint16_t crc = modbus_crc16(out.data(), out.size());
            out.push_back(static_cast<uint8_t>(crc & 0xFF));
            out.push_back(static_cast<uint8_t>((crc >> 8) & 0xFF));
        };
        uint16_t r0[7] = {5280, 5275, 0, 0, 0, 2850, 2650};
        uint16_t r1[16] = {1500, 1500, 100, 0, 88, 99, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};
        std::vector<uint8_t> b0, b1;
        build_mb_resp(1, r0, 7, b0);
        build_mb_resp(1, r1, 16, b1);
        PackState st{};
        assert(parse_smartli_dcdc_block(b0.data(), b0.size(), b1.data(), b1.size(), 1, 2000, lim, st));
        assert(std::fabs(st.core.bus_v - 52.80f) < 0.01f);
        assert(std::fabs(st.core.bus_a - 15.0f) < 0.01f);
        assert(std::fabs(st.core.soc - 88.0f) < 0.01f);
    }

    // 5. Dual-pack aggregation + Pylontech LV RS485 emulator (61/62/63/42/44/47/4F/51/92) + fail-closed safety
    {
        PackState packs[2];
        for (int i = 0; i < 2; ++i) {
            packs[i].core.complete = true;
            packs[i].core.identity_verified = true;
            packs[i].core.limits_verified = true;
            packs[i].core.allow_charge = true;
            packs[i].core.allow_discharge = true;
            packs[i].core.critical = false;
            packs[i].core.sampled_ms = 5000;
            packs[i].core.bus_v = 52.80f;
            packs[i].core.bus_a = 10.0f;
            packs[i].core.capacity_ah = 100.0f;
            packs[i].core.soc = (i == 0) ? 80.0f : 90.0f;
            packs[i].core.ccl = 60.0f;
            packs[i].core.dcl = 80.0f;
            packs[i].core.cvl = 54.4f;
            packs[i].core.dvl = 46.0f;
            packs[i].ext.cell_count = 15;
            packs[i].ext.min_cell_mv = 3310;
            packs[i].ext.max_cell_mv = 3325;
            packs[i].ext.min_temp_c = 26.0f;
            packs[i].ext.max_temp_c = 28.0f;
            packs[i].ext.avg_temp_c = 27.0f;
            packs[i].ext.soh = 100.0f;
            packs[i].ext.rem_cap_ah = (i == 0) ? 80.0f : 90.0f;
        }
        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 5000;
        pol.max_delta_v = 0.5f;
        pol.charge_cap = 50.0f;
        pol.discharge_cap = 80.0f;

        BankExt bank{};
        assert(aggregate_bank(packs, 2, 6000, pol, bank));
        assert(std::fabs(bank.core.soc - 85.0f) < 0.01f);
        assert(std::fabs(bank.core.bus_a - 20.0f) < 0.01f);
        assert(std::fabs(bank.core.ccl - 50.0f) < 0.01f); // capped conservatively

        char req[64], out[400];
        for (const char* cid2 : {"60", "61", "62", "63", "42", "44", "47", "4F", "51", "92"}) {
            size_t rlen = build_ydt1363_frame("20", "02", "46", cid2, "", req, sizeof(req));
            size_t olen = handle_pylontech_request(req, rlen, bank, out, sizeof(out));
            assert(olen > 0 && verify_ydt_checksum(out, olen));
            if (std::strcmp(cid2, "63") == 0) {
                // Nominal 63H payload ends with status byte C0 (bit7=chg, bit6=disg) and CCL=01F4 (50.0A)
                assert(std::strstr(out, "D480B3B001F40320C0") != nullptr);
            }
        }

        // Exact Samoto IHF6200/ILS6300 live captured V3.5 60H polls (ADR=02 & ADR=12)
        for (const char* raw60 : {"~200246600000FDAC\r", "~201246600000FDAB\r"}) {
            size_t olen60 = handle_pylontech_request(raw60, std::strlen(raw60), bank, out, sizeof(out));
            assert(olen60 > 0 && verify_ydt_checksum(out, olen60));
            assert(std::strstr(out, "466F7263655F4C000000") != nullptr);
            assert(std::strstr(out, "50796C6F6E") != nullptr);
        }
        assert(handle_pylontech_request("~200246600000FDAC\r", 18, bank, out, sizeof(out)) > 0 &&
               std::strncmp(out, "~200246006082", 13) == 0);
        assert(handle_pylontech_request("~201246600000FDAB\r", 18, bank, out, sizeof(out)) > 0 &&
               std::strncmp(out, "~201246006082", 13) == 0);

        // Fail-closed test 1: stale data (now_ms = 12000 > 5000 + 5000) -> 63H must inhibit (0000 0000 00)
        BankExt stale_bank{};
        assert(!aggregate_bank(packs, 2, 12000, pol, stale_bank));
        size_t rlen = build_ydt1363_frame("20", "02", "46", "63", "", req, sizeof(req));
        size_t olen = handle_pylontech_request(req, rlen, stale_bank, out, sizeof(out));
        assert(olen > 0 && verify_ydt_checksum(out, olen));
        assert(std::strstr(out, "0000000000") != nullptr);

        // Fail-closed test 2: boot (has_telemetry == false) -> silent (olen == 0)
        BankExt boot_bank{};
        assert(handle_pylontech_request(req, rlen, boot_bank, out, sizeof(out)) == 0);
        assert(handle_pylontech_request("~200246600000FDAC\r", 18, boot_bank, out, sizeof(out)) == 0);
    }

    // 6. Live SD-BA430-15S-V23-V22 hardware captures (140B TBD TLV @ id=1 & shifted FC04 @ id=214)
    {
        // Real 140-byte TLV response from /dev/cu.usbserial-B002C8GU on 7C 01 01 00 02 0D
        const uint8_t tlv_140b[] = {
            0x7e,0x01,0x01,0x86,
            0x01,0x0f,0x0d,0x08,0x0d,0x06,0x0d,0x05,0x0d,0x06,0x0d,0x07,0x0d,0x05,0x0d,0x07,
            0x0d,0x07,0x0d,0x06,0x0d,0x06,0x0d,0x07,0x0d,0x08,0x0d,0x08,0x0d,0x07,0x0d,0x06,
            0x02,0x01,0x75,0x30,0x03,0x01,0x20,0xe6,0x04,0x01,0x27,0x10,0x05,0x08,0x00,0x54,
            0x00,0x54,0x00,0x54,0x00,0x54,0x20,0x57,0x20,0x55,0x20,0x54,0x20,0x54,0x06,0x05,
            0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x07,0x01,0x00,0x05,0x08,0x01,
            0x13,0x8b,0x09,0x01,0x27,0x10,0x0a,0x01,0x00,0x00,0x0b,0x01,0x00,0x00,0x01,0xe9,
            0x0c,0x01,0x00,0x00,0x01,0xd4,0x0d,0x01,0x00,0x02,0xf6,0x70,0x0e,0x01,0x00,0x02,
            0xb2,0x00,0x0f,0x01,0x00,0x00,0x61,0xcd,0x10,0x01,0x00,0x00,0x5c,0xca,0x11,0x01,
            0x13,0x8d,0x12,0x01,0x00,0x00,0xec,0x0d
        };
        static_assert(sizeof(tlv_140b) == 140, "expected 140-byte SD-BA430 TLV capture");

        PolicyLimits lim{};
        PackState p{};
        assert(parse_tbd_binary_resp(tlv_140b, sizeof(tlv_140b), 1, 1000, lim, p));
        assert(p.detected_proto == PROTO_TBD_BINARY);
        assert(p.ext.cell_count == 15);
        assert(p.ext.cell_mv[0] == 3336 && p.ext.cell_mv[14] == 3334);
        assert(std::fabs(p.core.bus_v - 50.03f) < 0.02f);
        assert(std::fabs(p.core.bus_a) < 0.01f);
        assert(std::fabs(p.core.soc - 84.22f) < 0.02f);
        assert(std::fabs(p.ext.soh - 100.0f) < 0.01f);
        assert(std::fabs(p.core.capacity_ah - 100.0f) < 0.01f);
        assert(p.ext.cycles == 5);
        assert(std::fabs(p.ext.temps_c[0] - 34.0f) < 0.1f);
        assert(p.core.allow_charge && p.core.allow_discharge && !p.core.critical);

        // Real 87-byte FC04 0x0FFF qty=41 response at addr=214 (0xD6)
        const uint8_t modbus_87b[] = {
            0xd6,0x04,0x52,
            0x13,0x86,0x27,0x10,0x03,0x48,0x02,0xe4,0x03,0x02,0x00,0x00,0x00,0x00,0x1c,0x00,
            0x20,0xe6,0x00,0x05,0x27,0x10,0x03,0x02,0x00,0x2e,0x00,0x0f,0x0d,0x08,0x0d,0x06,
            0x0d,0x04,0x0d,0x06,0x0d,0x07,0x0d,0x05,0x0d,0x08,0x0d,0x08,0x0d,0x07,0x0d,0x07,
            0x0d,0x08,0x0d,0x07,0x0d,0x08,0x0d,0x07,0x0d,0x06,0x00,0x00,0x00,0x04,0x00,0x22,
            0x00,0x22,0x00,0x22,0x00,0x22,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
            0x00,0x00,0xed,0x41
        };
        static_assert(sizeof(modbus_87b) == 87, "expected 87-byte SD-BA430 FC04 capture");

        PackState pm{};
        assert(parse_shoto_modbus_v12_resp(modbus_87b, sizeof(modbus_87b), 214, 1000, lim, pm));
        assert(pm.detected_proto == PROTO_MODBUS_V12);
        assert(pm.ext.cell_count == 15);
        assert(pm.ext.cell_mv[0] == 3336 && pm.ext.cell_mv[14] == 3334);
        assert(std::fabs(pm.core.bus_v - 49.98f) < 0.02f);
        assert(std::fabs(pm.core.soc - 84.22f) < 0.02f);
        assert(std::fabs(pm.ext.soh - 100.0f) < 0.01f);
        assert(pm.ext.cycles == 5);
        assert(pm.ext.temp_count == 4 && std::fabs(pm.ext.temps_c[0] - 34.0f) < 0.1f);
        assert(pm.core.allow_charge && pm.core.allow_discharge);

        // Also verify standard 39-reg (83-byte) slice works with valid CRC
        uint8_t modbus_83b[83];
        std::memcpy(modbus_83b, modbus_87b, 81);
        modbus_83b[2] = 78;
        uint16_t crc39 = modbus_crc16(modbus_83b, 81);
        modbus_83b[81] = static_cast<uint8_t>(crc39 & 0xFFu);
        modbus_83b[82] = static_cast<uint8_t>((crc39 >> 8) & 0xFFu);
        PackState pm39{};
        assert(parse_shoto_modbus_v12_resp(modbus_83b, sizeof(modbus_83b), 214, 1000, lim, pm39));
        assert(pm39.ext.cell_count == 15 && pm39.ext.cycles == 5);
        assert(pm39.ext.temp_count == 4 && std::fabs(pm39.ext.temps_c[3] - 34.0f) < 0.1f);

        // Verify 1-pack aggregation + Pylontech 63H frame generation
        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 5000;
        pol.max_delta_v = 0.5f;
        pol.charge_cap = 50.0f;
        pol.discharge_cap = 80.0f;
        assert(p.ext.min_cell_mv == 3333 && p.ext.min_cell_idx == 3);
        assert(p.ext.max_cell_mv == 3336 && p.ext.max_cell_idx == 1);
        BankExt bank{};
        assert(aggregate_bank(&p, 1, 1500, pol, bank));
        assert(bank.min_cell_pack == 1 && bank.min_cell_idx == 3);
        assert(bank.max_cell_pack == 1 && bank.max_cell_idx == 1);
        char req[64], out[256];
        size_t rlen = build_ydt1363_frame("20", "02", "46", "63", "", req, sizeof(req));
        size_t olen = handle_pylontech_request(req, rlen, bank, out, sizeof(out));
        assert(olen > 0 && verify_ydt_checksum(out, olen));
        size_t olen61 = handle_pylontech_request("~200246610000FDAB\r", 18, bank, out, sizeof(out));
        assert(olen61 > 18 && verify_ydt_checksum(out, olen61));
        char hex61[128];
        size_t hlen61 = olen61 - 18;
        assert(hlen61 < sizeof(hex61));
        std::memcpy(hex61, out + 13, hlen61);
        hex61[hlen61] = '\0';
        auto info61 = from_hex(hex61);
        assert(info61.size() == 49);
        assert(((info61[13] << 8) | info61[14]) == 101); // Max Cell: Pack 1 Cell 1 -> ID:1(1)
        assert(((info61[17] << 8) | info61[18]) == 103); // Min Cell: Pack 1 Cell 3 -> ID:1(3)
        assert(((info61[23] << 8) | info61[24]) == 101); // Temp pos: Pack 1 Cell 1 -> ID:1(1)

        // 6a. Leading TX->RX turnaround glitch bytes prepended to 140-byte TLV frame still parse cleanly
        uint8_t glitch_tlv[2 + sizeof(tlv_140b)];
        glitch_tlv[0] = 0x00;
        glitch_tlv[1] = 0xFF;
        std::memcpy(glitch_tlv + 2, tlv_140b, sizeof(tlv_140b));
        PackState pg{};
        assert(parse_tbd_binary_resp(glitch_tlv, sizeof(glitch_tlv), 1, 1000, lim, pg));
        assert(std::fabs(pg.core.soc - 84.22f) < 0.02f);
        assert(std::fabs(pg.core.bus_v - 50.03f) < 0.02f);

        // 6b. Leading turnaround glitch bytes prepended to 87-byte Modbus V1.2 frame still parse cleanly
        uint8_t glitch_mb[2 + sizeof(modbus_87b)];
        glitch_mb[0] = 0x00;
        glitch_mb[1] = 0xFF;
        std::memcpy(glitch_mb + 2, modbus_87b, sizeof(modbus_87b));
        PackState pmg{};
        assert(parse_shoto_modbus_v12_resp(glitch_mb, sizeof(glitch_mb), 214, 1000, lim, pmg));
        assert(std::fabs(pmg.core.soc - 84.22f) < 0.02f);
        assert(std::fabs(pmg.core.bus_v - 49.98f) < 0.02f);

        // 6c. Corrupted TLV frame where pack bus_v disagrees with sum of cells by >3V is rejected even with valid checksum
        uint8_t bad_tlv[sizeof(tlv_140b)];
        std::memcpy(bad_tlv, tlv_140b, sizeof(tlv_140b));
        // Tag 0x08 (bus_v) sits at bytes [84..85]: 0x13 0x8B (50.03V) -> overwrite to 0x17 0x70 (60.00V)
        bad_tlv[84] = 0x17;
        bad_tlv[85] = 0x70;
        bad_tlv[sizeof(bad_tlv) - 2] = tbd_checksum(bad_tlv, sizeof(bad_tlv) - 2);
        PackState p_bad{};
        assert(!parse_tbd_binary_resp(bad_tlv, sizeof(bad_tlv), 1, 1000, lim, p_bad));

        // 6d. Unapproved policy preserves raw_soc diagnostic while failing closed on safety core
        Policy unapproved_pol = pol;
        unapproved_pol.approved = false;
        BankExt unapproved_bank{};
        assert(!aggregate_bank(&p, 1, 1500, unapproved_pol, unapproved_bank));
        assert(!unapproved_bank.core.valid);
        assert(unapproved_bank.core.ccl == 0.0f);
        assert(unapproved_bank.core.dcl == 0.0f);
        assert(unapproved_bank.core.soc == 0.0f);
        assert(std::fabs(unapproved_bank.raw_soc - 84.22f) < 0.02f);

        // 6e. Corrupted/mismatched TLV header frame with valid outer checksum must NOT fall through into Format A
        uint8_t bad_tlv_plen[sizeof(tlv_140b)];
        std::memcpy(bad_tlv_plen, tlv_140b, sizeof(tlv_140b));
        bad_tlv_plen[3] = 0x84; // triggers Format B mismatch while keeping outer EOI 0x0D & valid tbd_checksum
        bad_tlv_plen[sizeof(bad_tlv_plen) - 2] = tbd_checksum(bad_tlv_plen, sizeof(bad_tlv_plen) - 2);
        PackState p_fallthrough{};
        assert(!parse_tbd_binary_resp(bad_tlv_plen, sizeof(bad_tlv_plen), 1, 1000, lim, p_fallthrough));

        // 6f. 1-pack Samoto V3.5 60H response (~201246600000FDAB -> LENID 8062 / 98 hex chars)
        size_t olen60_1 = handle_pylontech_request("~201246600000FDAB\r", 18, bank, out, sizeof(out));
        assert(olen60_1 > 0 && verify_ydt_checksum(out, olen60_1));
        assert(std::strncmp(out, "~201246008062", 13) == 0);

        // 6g. Normal -10A discharging (SD-BA430 tag 0x06 word 1 = 0x0002) must NOT trigger Pylontech 62H Cell UV alarm
        uint8_t dis_tlv[sizeof(tlv_140b)];
        std::memcpy(dis_tlv, tlv_140b, sizeof(tlv_140b));
        dis_tlv[38] = 0x79; dis_tlv[39] = 0x18; // -10.00A -> 31000
        dis_tlv[70] = 0x00; dis_tlv[71] = 0x02; // live tag 0x06 word 1 = 0x0002 (discharging)
        dis_tlv[sizeof(dis_tlv) - 2] = tbd_checksum(dis_tlv, sizeof(dis_tlv) - 2);
        PackState p_dis{};
        assert(parse_tbd_binary_resp(dis_tlv, sizeof(dis_tlv), 1, 1600, lim, p_dis));
        assert(p_dis.ext.warn_flags == 0u && p_dis.ext.prot_flags == 0u && p_dis.ext.status_flags == 0x02u);
        BankExt dis_bank{};
        assert(aggregate_bank(&p_dis, 1, 1600, pol, dis_bank));
        size_t olen62_ok = handle_pylontech_request("~200246620000FDAA\r", 18, dis_bank, out, sizeof(out));
        assert(olen62_ok > 0 && verify_ydt_checksum(out, olen62_ok));
        assert(std::strstr(out, "00000000") != nullptr && std::strstr(out, "10000000") == nullptr);

        // Genuine low cell (2750mV <= 2800mV) MUST still raise Pylontech 62H Cell UV alarm (a1 = 0x10)
        uint8_t uv_tlv[sizeof(dis_tlv)];
        std::memcpy(uv_tlv, dis_tlv, sizeof(dis_tlv));
        uv_tlv[6] = 0x0A; uv_tlv[7] = 0xBE; // cell 0 = 2750 mV
        uv_tlv[sizeof(uv_tlv) - 2] = tbd_checksum(uv_tlv, sizeof(uv_tlv) - 2);
        PackState p_uv{};
        assert(parse_tbd_binary_resp(uv_tlv, sizeof(uv_tlv), 1, 1600, lim, p_uv));
        assert((p_uv.ext.warn_flags & 0x0002u) != 0 && p_uv.ext.prot_flags == 0u);
        BankExt uv_bank{};
        assert(aggregate_bank(&p_uv, 1, 1600, pol, uv_bank));
        size_t olen62_uv = handle_pylontech_request("~200246620000FDAA\r", 18, uv_bank, out, sizeof(out));
        assert(olen62_uv > 0 && verify_ydt_checksum(out, olen62_uv));
        assert(std::strstr(out, "10000000") != nullptr);
    }

    // 7. 3-pack IHF6200 aggregation (300Ah, CCL=90A, DCL=150A) + Pylontech V3.5 60H 3-barcode response
    {
        PackState packs[3];
        for (int i = 0; i < 3; ++i) {
            packs[i].addr = static_cast<uint8_t>(i + 1);
            packs[i].core.complete = true;
            packs[i].core.identity_verified = true;
            packs[i].core.limits_verified = true;
            packs[i].core.allow_charge = true;
            packs[i].core.allow_discharge = true;
            packs[i].core.critical = false;
            packs[i].core.sampled_ms = 5000;
            packs[i].core.bus_v = 50.00f;
            packs[i].core.capacity_ah = 100.0f;
            packs[i].core.soc = 80.0f + 5.0f * i;       // 80, 85, 90% -> avg 85%
            packs[i].core.bus_a = -40.0f - 5.0f * i;    // -40, -45, -50A -> sum -135A
            packs[i].core.ccl = 90.0f;
            packs[i].core.dcl = 150.0f;
            packs[i].core.cvl = 53.6f;
            packs[i].core.dvl = 46.0f;
            packs[i].ext.cell_count = 15;
            packs[i].ext.min_cell_mv = static_cast<uint16_t>(3325 + i);
            packs[i].ext.min_cell_idx = static_cast<uint8_t>(4 + i);
            packs[i].ext.max_cell_mv = static_cast<uint16_t>(3335 + i);
            packs[i].ext.max_cell_idx = static_cast<uint8_t>(15 - i);
            packs[i].ext.soh = 100.0f;
            packs[i].ext.rem_cap_ah = packs[i].core.soc;
        }
        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 6000;
        pol.max_delta_v = 1.0f;
        pol.charge_cap = 90.0f;
        pol.discharge_cap = 150.0f;

        BankExt bank2{};
        assert(aggregate_bank(packs, 2, 6000, pol, bank2));
        assert(bank2.min_cell_pack == 1 && bank2.min_cell_idx == 4);
        assert(bank2.max_cell_pack == 2 && bank2.max_cell_idx == 14);

        BankExt bank3{};
        assert(aggregate_bank(packs, 3, 6000, pol, bank3));
        assert(bank3.pack_count == 3);
        assert(std::fabs(bank3.core.capacity_ah - 300.0f) < 0.01f);
        assert(std::fabs(bank3.core.soc - 85.0f) < 0.01f);
        assert(std::fabs(bank3.core.bus_a + 135.0f) < 0.01f);
        assert(std::fabs(bank3.core.ccl - 90.0f) < 0.01f);
        assert(std::fabs(bank3.core.dcl - 150.0f) < 0.01f);
        assert(bank3.min_cell_mv == 3325 && bank3.max_cell_mv == 3337);
        assert(bank3.min_cell_pack == 1 && bank3.min_cell_idx == 4);
        assert(bank3.max_cell_pack == 3 && bank3.max_cell_idx == 13);

        char out[400];
        size_t olen60 = handle_pylontech_request("~200246600000FDAC\r", 18, bank3, out, sizeof(out));
        assert(olen60 > 0 && verify_ydt_checksum(out, olen60));
        assert(std::strncmp(out, "~2002460040A2", 13) == 0);
        assert(std::strstr(out, "42343831303042323130544537303033") != nullptr);

        size_t olen61 = handle_pylontech_request("~200246610000FDAB\r", 18, bank3, out, sizeof(out));
        assert(olen61 > 18 && verify_ydt_checksum(out, olen61));
        char hex61_3[128];
        size_t hlen61_3 = olen61 - 18;
        assert(hlen61_3 < sizeof(hex61_3));
        std::memcpy(hex61_3, out + 13, hlen61_3);
        hex61_3[hlen61_3] = '\0';
        auto info61_3 = from_hex(hex61_3);
        assert(info61_3.size() == 49);
        assert(((info61_3[13] << 8) | info61_3[14]) == 313); // Max Cell: Pack 3 Cell 13 -> ID:3(13)
        assert(((info61_3[17] << 8) | info61_3[18]) == 104); // Min Cell: Pack 1 Cell 4  -> ID:1(4)

        // Fail-closed: Pack #3 delta-V > 1.0V must invalidate whole bank
        packs[2].core.bus_v = 51.5f;
        BankExt bad_v{};
        assert(!aggregate_bank(packs, 3, 6000, pol, bad_v));
        assert(!bad_v.core.valid);

        // Fail-closed: Pack #3 stale > 6000ms must invalidate whole bank
        packs[2].core.bus_v = 50.0f;
        BankExt stale3{};
        assert(!aggregate_bank(packs, 3, 12000, pol, stale3));
        assert(!stale3.core.valid);
    }

    // 8) Runtime dynamic pack scaling & hot-plug / hot-unplug transitions (0..4 packs)
    {
        auto approx = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
        DynamicLimits dl;
        dl.ccl_1pack_a = 45.0f;
        dl.dcl_1pack_a = 80.0f;
        dl.ccl_per_pack_a = 30.0f;
        dl.dcl_per_pack_a = 50.0f;

        float ccl = -1.0f, dcl = -1.0f;
        compute_dynamic_caps(0, dl, ccl, dcl);
        assert(approx(ccl, 0.0f) && approx(dcl, 0.0f));
        compute_dynamic_caps(1, dl, ccl, dcl);
        assert(approx(ccl, 45.0f) && approx(dcl, 80.0f));
        compute_dynamic_caps(2, dl, ccl, dcl);
        assert(approx(ccl, 60.0f) && approx(dcl, 100.0f));
        compute_dynamic_caps(3, dl, ccl, dcl);
        assert(approx(ccl, 90.0f) && approx(dcl, 150.0f));
        compute_dynamic_caps(4, dl, ccl, dcl);
        assert(approx(ccl, 120.0f) && approx(dcl, 200.0f));

        DynamicLimits bad_dl;
        bad_dl.ccl_1pack_a = -5.0f;
        bad_dl.dcl_1pack_a = std::numeric_limits<float>::quiet_NaN();
        compute_dynamic_caps(1, bad_dl, ccl, dcl);
        assert(approx(ccl, 0.0f) && approx(dcl, 0.0f));

        PackState packs[4]{};
        for (int i = 0; i < 4; ++i) {
            packs[i].addr = static_cast<uint8_t>(i + 1);
            packs[i].core.complete = true;
            packs[i].core.identity_verified = true;
            packs[i].core.limits_verified = true;
            packs[i].core.critical = false;
            packs[i].core.sampled_ms = 5000;
            packs[i].core.bus_v = 51.20f + 0.02f * static_cast<float>(i);
            packs[i].core.bus_a = 10.0f;
            packs[i].core.soc = 80.0f;
            packs[i].core.capacity_ah = 100.0f;
            packs[i].core.ccl = 120.0f;
            packs[i].core.dcl = 200.0f;
            packs[i].core.cvl = 53.6f;
            packs[i].core.dvl = 46.0f;
            packs[i].core.allow_charge = true;
            packs[i].core.allow_discharge = true;
            packs[i].ext.rem_cap_ah = 80.0f;
            packs[i].ext.soh = 100.0f;
            packs[i].ext.cell_count = 15;
            packs[i].ext.min_cell_mv = 3412;
            packs[i].ext.max_cell_mv = 3415;
            packs[i].ext.avg_temp_c = 30.0f;
        }

        Policy pol;
        pol.approved = true;
        pol.freshness_ms = 6000;
        pol.max_delta_v = 1.0f;

        auto verify_step = [&](const PackState* active, size_t n, float exp_cap, float exp_ccl, float exp_dcl) {
            compute_dynamic_caps(n, dl, pol.charge_cap, pol.discharge_cap);
            BankExt bank{};
            assert(aggregate_bank(active, n, 6000, pol, bank));
            assert(bank.core.valid);
            assert(bank.pack_count == static_cast<uint8_t>(n));
            assert(approx(bank.core.capacity_ah, exp_cap));
            assert(approx(bank.core.ccl, exp_ccl));
            assert(approx(bank.core.dcl, exp_dcl));

            char out[512];
            size_t olen60 = handle_pylontech_request("~200246600000FDAC\r", 18, bank, out, sizeof(out));
            assert(olen60 > 18 && verify_ydt_checksum(out, olen60));
            assert(out[olen60 - 1] == '\r');
            // Barcodes count matches runtime pack_count (33B device header = 66 hex + n * 16B barcode = 32 hex)
            size_t data_hex_len = olen60 - 1 - 13 - 4;
            assert(data_hex_len == 66u + n * 32u);
            if (n == 4) {
                assert(std::strstr(out, "42343831303042323130544537303034") != nullptr);
            }
        };

        // 1 -> 2 (ILS3600) -> 3 (IHF6200) -> 4 packs -> hot-unplug to 1 pack (slot #2)
        verify_step(packs, 1, 100.0f, 45.0f, 80.0f);
        verify_step(packs, 2, 200.0f, 60.0f, 100.0f);
        verify_step(packs, 3, 300.0f, 90.0f, 150.0f);
        verify_step(packs, 4, 400.0f, 120.0f, 200.0f);
        verify_step(&packs[1], 1, 100.0f, 45.0f, 80.0f);

        // Hot-unplug all -> 0 packs -> fail-closed silent boot state
        compute_dynamic_caps(0, dl, pol.charge_cap, pol.discharge_cap);
        BankExt zero_bank{};
        assert(!aggregate_bank(packs, 0, 6000, pol, zero_bank));
        assert(!zero_bank.core.valid);
        assert(!zero_bank.has_telemetry);
        assert(zero_bank.pack_count == 0);
        assert(approx(zero_bank.core.ccl, 0.0f) && approx(zero_bank.core.dcl, 0.0f));
        char out0[256];
        assert(handle_pylontech_request("~200246600000FDAC\r", 18, zero_bank, out0, sizeof(out0)) == 0);
        assert(handle_pylontech_request("~200246630000FDA9\r", 18, zero_bank, out0, sizeof(out0)) == 0);

        // Hot-plug voltage mismatch > 1.0V -> fail-closed 0A inhibit
        PackState mismatch[2] = {packs[0], packs[1]};
        mismatch[0].core.bus_v = 50.00f;
        mismatch[1].core.bus_v = 51.60f;
        compute_dynamic_caps(2, dl, pol.charge_cap, pol.discharge_cap);
        BankExt mm_bank{};
        assert(!aggregate_bank(mismatch, 2, 6000, pol, mm_bank));
        assert(!mm_bank.core.valid);
        assert(approx(mm_bank.core.ccl, 0.0f) && approx(mm_bank.core.dcl, 0.0f));
        char out_mm[256];
        size_t olen63 = handle_pylontech_request("~200246630000FDA9\r", 18, mm_bank, out_mm, sizeof(out_mm));
        assert(olen63 > 18 && verify_ydt_checksum(out_mm, olen63));
        char info_hex[64];
        size_t hlen = olen63 - 18;
        assert(hlen < sizeof(info_hex));
        std::memcpy(info_hex, out_mm + 13, hlen);
        info_hex[hlen] = '\0';
        auto info_mm = from_hex(info_hex);
        assert(info_mm.size() == 9 && info_mm[4] == 0x00 && info_mm[5] == 0x00 &&
               info_mm[6] == 0x00 && info_mm[7] == 0x00 && info_mm[8] == 0x00); // Charge & Discharge inhibit (9B 63H payload)
    }

    // 9) Read-only TBD protection & alarm parameter decoders (TianBangda baohucs / gaojcs_read)
    {
        auto build_param_resp = [](uint8_t addr, uint8_t cmd, const std::vector<uint8_t>& payload) {
            std::vector<uint8_t> f;
            f.push_back(0x7E);
            f.push_back(addr);
            f.push_back(cmd);
            f.push_back(static_cast<uint8_t>(payload.size()));
            f.insert(f.end(), payload.begin(), payload.end());
            f.push_back(tbd_checksum(f.data(), f.size()));
            f.push_back(0x0D);
            return f;
        };

        // 10-byte (plen=4): [0x2E, 0x01, hi, lo] for cmd=0x2E (43.20V=4320), cmd=0x2F (48.00V=4800), cmd=0x35 (56.00V=5600)
        auto f_cut = build_param_resp(1, 0x2E, {0x2E, 0x01, 0x10, 0xE0});
        auto f_rec = build_param_resp(1, 0x2F, {0x2F, 0x01, 0x12, 0xC0});
        auto f_chg = build_param_resp(1, 0x35, {0x35, 0x01, 0x15, 0xE0});
        auto f_short = build_param_resp(1, 0x32, {0x0C, 0x4E}); // 8-byte (plen=2): 3150 mV
        uint16_t v_cut = 0, v_rec = 0, v_chg = 0, v_short = 0;
        assert(parse_tbd_param_u16(f_cut.data(), f_cut.size(), 1, 0x2E, v_cut) && v_cut == 4320u);
        assert(parse_tbd_param_u16(f_rec.data(), f_rec.size(), 1, 0x2F, v_rec) && v_rec == 4800u);
        assert(parse_tbd_param_u16(f_chg.data(), f_chg.size(), 1, 0x35, v_chg) && v_chg == 5600u);
        assert(parse_tbd_param_u16(f_short.data(), f_short.size(), 1, 0x32, v_short) && v_short == 3150u);

        auto f_bad = f_cut;
        f_bad[f_bad.size() - 2] ^= 0x55u;
        assert(!parse_tbd_param_u16(f_bad.data(), f_bad.size(), 1, 0x2E, v_cut));

        // cmd=0x43 alarm parameter table (4 bytes per record: tag, pad, hi, lo)
        std::vector<uint8_t> p43;
        auto add_tag = [&](uint8_t tag, uint16_t val) {
            p43.push_back(tag);
            p43.push_back(0x01);
            p43.push_back(static_cast<uint8_t>((val >> 8) & 0xFFu));
            p43.push_back(static_cast<uint8_t>(val & 0xFFu));
        };
        add_tag(0x00, 3650u);
        add_tag(0x02, 3350u);
        add_tag(0x03, 2650u);
        add_tag(0x05, 2900u);
        add_tag(0x06, 5700u);
        add_tag(0x08, 5460u);
        add_tag(0x09, 4600u);
        add_tag(0x0B, 5120u);
        add_tag(0x21, 30u);
        add_tag(0x22, 40u);
        add_tag(0x23, 800u);
        add_tag(0x24, 500u);
        auto f43 = build_param_resp(1, 0x43, p43);
        TbdAlarmParams ap{};
        assert(parse_tbd_alarm_params_43(f43.data(), f43.size(), 1, ap));
        assert(ap.valid && ap.tag_count == 12u);
        assert(ap.cell_ov_alarm_mv == 3650u && ap.cell_ov_alarm_rec_mv == 3350u);
        assert(ap.cell_uv_alarm_mv == 2650u && ap.cell_uv_alarm_rec_mv == 2900u);
        assert(ap.pack_ov_alarm_cv == 5700u && ap.pack_ov_alarm_rec_cv == 5460u);
        assert(ap.pack_uv_alarm_cv == 4600u && ap.pack_uv_alarm_rec_cv == 5120u);
        assert(ap.low_soc_alarm_pct == 30u && ap.low_soc_alarm_rec_pct == 40u);
        assert(ap.cell_diff_alarm_mv == 800u && ap.cell_diff_alarm_rec_mv == 500u);

        auto f43_bad = f43;
        f43_bad[f43_bad.size() - 2] ^= 0xFFu;
        TbdAlarmParams ap_bad{};
        assert(!parse_tbd_alarm_params_43(f43_bad.data(), f43_bad.size(), 1, ap_bad) && !ap_bad.valid);
    }

    // 10) Bank-level CCL/DCL caps (IHF6200 90A/120A) + 63H frame + InhibitReason classifier
    {
        auto approx = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
        DynamicLimits dl_cap;
        dl_cap.ccl_1pack_a = 45.0f;
        dl_cap.dcl_1pack_a = 80.0f;
        dl_cap.ccl_per_pack_a = 30.0f;
        dl_cap.dcl_per_pack_a = 50.0f;
        dl_cap.ccl_max_a = 90.0f;
        dl_cap.dcl_max_a = 120.0f;

        float ccl = -1.0f, dcl = -1.0f;
        compute_dynamic_caps(0, dl_cap, ccl, dcl);
        assert(approx(ccl, 0.0f) && approx(dcl, 0.0f));
        compute_dynamic_caps(1, dl_cap, ccl, dcl);
        assert(approx(ccl, 45.0f) && approx(dcl, 80.0f));
        compute_dynamic_caps(2, dl_cap, ccl, dcl);
        assert(approx(ccl, 60.0f) && approx(dcl, 100.0f));
        compute_dynamic_caps(3, dl_cap, ccl, dcl);
        assert(approx(ccl, 90.0f) && approx(dcl, 120.0f));
        compute_dynamic_caps(4, dl_cap, ccl, dcl);
        assert(approx(ccl, 90.0f) && approx(dcl, 120.0f));

        DynamicLimits dl_uncapped;
        dl_uncapped.ccl_1pack_a = 45.0f;
        dl_uncapped.dcl_1pack_a = 80.0f;
        dl_uncapped.ccl_per_pack_a = 30.0f;
        dl_uncapped.dcl_per_pack_a = 50.0f;
        compute_dynamic_caps(3, dl_uncapped, ccl, dcl);
        assert(approx(ccl, 90.0f) && approx(dcl, 150.0f));
        compute_dynamic_caps(4, dl_uncapped, ccl, dcl);
        assert(approx(ccl, 120.0f) && approx(dcl, 200.0f));

        PackState packs[3]{};
        for (int i = 0; i < 3; ++i) {
            packs[i].addr = static_cast<uint8_t>(i + 1);
            packs[i].core.complete = true;
            packs[i].core.identity_verified = true;
            packs[i].core.limits_verified = true;
            packs[i].core.allow_charge = true;
            packs[i].core.allow_discharge = true;
            packs[i].core.critical = false;
            packs[i].core.sampled_ms = 5000;
            packs[i].core.bus_v = 49.80f + 0.02f * static_cast<float>(i);
            packs[i].core.capacity_ah = 100.0f;
            packs[i].core.soc = 80.0f;
            packs[i].core.bus_a = -3.0f;
            packs[i].core.ccl = 120.0f;
            packs[i].core.dcl = 200.0f;
            packs[i].core.cvl = 53.6f;
            packs[i].core.dvl = 46.0f;
            packs[i].ext.cell_count = 15;
            packs[i].ext.min_cell_mv = 3315;
            packs[i].ext.max_cell_mv = 3325;
            packs[i].ext.soh = 99.0f;
        }
        Policy pol;
        pol.approved = true;
        pol.freshness_ms = 9000;
        pol.max_delta_v = 1.0f;
        compute_dynamic_caps(3, dl_cap, pol.charge_cap, pol.discharge_cap);

        BankExt b3{};
        float dv = -1.0f;
        uint32_t age = 999999u;
        assert(aggregate_bank(packs, 3, 6000, pol, b3));
        assert(classify_bank_inhibit(packs, 3, 6000, pol, &dv, &age) == INHIBIT_NONE);
        assert(approx(dv, 0.04f) && age == 1000u);
        assert(approx(b3.core.ccl, 90.0f) && approx(b3.core.dcl, 120.0f));

        char out63[256];
        size_t o63 = handle_pylontech_request("~200246630000FDA9\r", 18, b3, out63, sizeof(out63));
        assert(o63 > 18 && verify_ydt_checksum(out63, o63));
        assert(std::strstr(out63, "D160B3B0038404B0C0") != nullptr); // 53.6V, 46.0V, 90.0A, 120.0A, 0xC0

        // Classify all 8 InhibitReason cases + 1:1 agreement with aggregate_bank()
        assert(std::strcmp(inhibit_reason_name(INHIBIT_NONE), "NONE") == 0);
        assert(classify_bank_inhibit(packs, 0, 6000, pol, &dv, &age) == INHIBIT_NO_PACKS);
        assert(approx(dv, 0.0f) && age == 0u);
        assert(std::strcmp(inhibit_reason_name(INHIBIT_NO_PACKS), "NO_PACKS") == 0);

        Policy pol_bad = pol;
        pol_bad.approved = false;
        assert(classify_bank_inhibit(packs, 3, 6000, pol_bad) == INHIBIT_POLICY);
        assert(!aggregate_bank(packs, 3, 6000, pol_bad, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_POLICY), "POLICY") == 0);

        PackState p_crit[3] = {packs[0], packs[1], packs[2]};
        p_crit[1].core.critical = true;
        assert(classify_bank_inhibit(p_crit, 3, 6000, pol) == INHIBIT_CRITICAL);
        assert(!aggregate_bank(p_crit, 3, 6000, pol, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_CRITICAL), "CRITICAL") == 0);

        assert(classify_bank_inhibit(packs, 3, 15001, pol, &dv, &age) == INHIBIT_STALE);
        assert(age == 10001u);
        assert(!aggregate_bank(packs, 3, 15001, pol, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_STALE), "STALE") == 0);

        PackState p_inc[3] = {packs[0], packs[1], packs[2]};
        p_inc[2].core.complete = false;
        assert(classify_bank_inhibit(p_inc, 3, 6000, pol) == INHIBIT_INCOMPLETE);
        assert(!aggregate_bank(p_inc, 3, 6000, pol, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_INCOMPLETE), "INCOMPLETE") == 0);

        PackState p_cross[2] = {packs[0], packs[1]};
        p_cross[0].core.cvl = 50.0f; p_cross[0].core.dvl = 46.0f;
        p_cross[1].core.cvl = 53.6f; p_cross[1].core.dvl = 51.0f;
        assert(classify_bank_inhibit(p_cross, 2, 6000, pol) == INHIBIT_LIMITS);
        assert(!aggregate_bank(p_cross, 2, 6000, pol, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_LIMITS), "LIMITS") == 0);

        PackState p_dv[3] = {packs[0], packs[1], packs[2]};
        p_dv[2].core.bus_v = 51.20f; // delta_v = 51.20 - 49.80 = 1.40V > 1.0V
        assert(classify_bank_inhibit(p_dv, 3, 6000, pol, &dv, &age) == INHIBIT_DELTA_V);
        assert(approx(dv, 1.40f));
        assert(!aggregate_bank(p_dv, 3, 6000, pol, b3));
        assert(std::strcmp(inhibit_reason_name(INHIBIT_DELTA_V), "DELTA_V") == 0);
    }

    // 11) Full 43-tag cmd 0x43 EEPROM decoder & TbdProtParams + PackEepromSnapshot
    {
        static const uint8_t rx43_live[178] = {
            0x7E,0x01,0x43,0xAC,0x00,0x02,0x0E,0x74,0x01,0x02,0x0B,0xB8,0x02,0x02,0x0E,0x42,
            0x03,0x02,0x09,0xC4,0x04,0x02,0x0B,0xB8,0x05,0x02,0x0C,0x80,0x06,0x02,0x15,0x18,
            0x07,0x02,0x0B,0xB8,0x08,0x02,0x14,0x82,0x09,0x02,0x10,0x68,0x0A,0x02,0x0B,0xB8,
            0x0B,0x02,0x12,0xC0,0x0C,0x02,0x29,0x04,0x0D,0x02,0x0B,0xB8,0x0E,0x02,0x27,0x10,
            0x0F,0x02,0x29,0x04,0x10,0x02,0x0B,0xB8,0x11,0x02,0x27,0x10,0x12,0x02,0x00,0x6E,
            0x13,0x02,0x0B,0xB8,0x14,0x02,0x00,0x69,0x15,0x02,0x00,0x2D,0x16,0x02,0x0B,0xB8,
            0x17,0x02,0x00,0x2F,0x18,0x02,0x00,0x87,0x19,0x02,0x0B,0xB8,0x1A,0x02,0x00,0x82,
            0x1B,0x02,0x00,0x1E,0x1C,0x02,0x0B,0xB8,0x1D,0x02,0x00,0x23,0x1E,0x02,0x00,0xA0,
            0x1F,0x02,0x0B,0xB8,0x20,0x02,0x00,0x96,0x21,0x02,0x00,0x14,0x22,0x02,0x00,0x19,
            0x23,0x02,0x03,0xE8,0x24,0x02,0x01,0xF4,0x25,0x02,0x00,0x73,0x26,0x02,0x0B,0xB8,
            0x27,0x02,0x00,0x6E,0x28,0x02,0x00,0x1E,0x29,0x02,0x0B,0xB8,0x2A,0x02,0x00,0x20,
            0x66,0x0D
        };
        TbdAlarmParams ap{};
        assert(parse_tbd_alarm_params_43(rx43_live, sizeof(rx43_live), 1, ap));
        assert(ap.valid && ap.tag_count == 43);
        assert(ap.cell_ov_alarm_mv == 3700 && ap.cell_ov_delay_ms == 3000 && ap.cell_ov_alarm_rec_mv == 3650);
        assert(ap.cell_uv_alarm_mv == 2500 && ap.cell_uv_delay_ms == 3000 && ap.cell_uv_alarm_rec_mv == 3200);
        assert(ap.pack_ov_alarm_cv == 5400 && ap.pack_ov_delay_ms == 3000 && ap.pack_ov_alarm_rec_cv == 5250);
        assert(ap.pack_uv_alarm_cv == 4200 && ap.pack_uv_delay_ms == 3000 && ap.pack_uv_alarm_rec_cv == 4800);
        assert(ap.chg_oc_ca == 10500 && ap.chg_oc_delay_ms == 3000 && ap.chg_oc_rec_ca == 10000);
        assert(ap.dsg_oc_ca == 10500 && ap.dsg_oc_delay_ms == 3000 && ap.dsg_oc_rec_ca == 10000);
        assert(ap.chg_ot_c == 60 && ap.chg_ot_delay_ms == 3000 && ap.chg_ot_rec_c == 55);
        assert(ap.chg_ut_c == -5 && ap.chg_ut_delay_ms == 3000 && ap.chg_ut_rec_c == -3);
        assert(ap.dsg_ot_c == 85 && ap.dsg_ot_delay_ms == 3000 && ap.dsg_ot_rec_c == 80);
        assert(ap.dsg_ut_c == -20 && ap.dsg_ut_delay_ms == 3000 && ap.dsg_ut_rec_c == -15);
        assert(ap.mos_ot_c == 110 && ap.mos_ot_delay_ms == 3000 && ap.mos_ot_rec_c == 100);
        assert(ap.low_soc_alarm_pct == 20 && ap.low_soc_alarm_rec_pct == 25);
        assert(ap.cell_diff_alarm_mv == 1000 && ap.cell_diff_alarm_rec_mv == 500);
        assert(ap.env_ot_c == 65 && ap.env_ot_delay_ms == 3000 && ap.env_ot_rec_c == 60);
        assert(ap.env_ut_c == -20 && ap.env_ut_delay_ms == 3000 && ap.env_ut_rec_c == -18);

        PackEepromSnapshot snap{};
        assert(!snap.valid && snap.addr == 0 && snap.audited_ms == 0);
        assert(!snap.prot.valid && snap.prot.audited_ms == 0 && snap.prot.cell_ov_prot_mv == 0);
        snap.addr = 1;
        snap.alarm = ap;
        snap.prot.cell_ov_prot_mv = 3750;
        snap.prot.cell_ov_rec_mv = 3600;
        snap.prot.cell_uv_prot_mv = 2400;
        snap.prot.cell_uv_rec_mv = 3100;
        snap.prot.pack_ov_prot_cv = 5500;
        snap.prot.pack_ov_rec_cv = 5300;
        snap.prot.pack_uv_prot_cv = 4000;
        snap.prot.pack_uv_rec_cv = 4600;
        snap.prot.const_chg_cv = 5200;
        snap.prot.const_chg_ci = 1000;
        snap.prot.cell_sleep_mv = 3150;
        snap.prot.uv_off_interval = 30;
        snap.prot.sleep_time_min = 60;
        snap.prot.valid = true;
        snap.prot.audited_ms = 1234;
        snap.audited_ms = 1234;
        snap.valid = snap.prot.valid && snap.alarm.valid;
        assert(snap.valid && snap.prot.const_chg_cv == 5200 && snap.prot.sleep_time_min == 60);
    }

    // 12) Directional OV/UV protection & anti-glitch recheck helper (SD-BA430 140B TLV)
    {
        const uint8_t tlv_base[140] = {
            0x7e,0x01,0x01,0x86,
            0x01,0x0f,0x0d,0x08,0x0d,0x06,0x0d,0x05,0x0d,0x06,0x0d,0x07,0x0d,0x05,0x0d,0x07,
            0x0d,0x07,0x0d,0x06,0x0d,0x06,0x0d,0x07,0x0d,0x08,0x0d,0x08,0x0d,0x07,0x0d,0x06,
            0x02,0x01,0x75,0x30,0x03,0x01,0x20,0xe6,0x04,0x01,0x27,0x10,0x05,0x08,0x00,0x54,
            0x00,0x54,0x00,0x54,0x00,0x54,0x20,0x57,0x20,0x55,0x20,0x54,0x20,0x54,0x06,0x05,
            0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x07,0x01,0x00,0x05,0x08,0x01,
            0x13,0x8b,0x09,0x01,0x27,0x10,0x0a,0x01,0x00,0x00,0x0b,0x01,0x00,0x00,0x01,0xe9,
            0x0c,0x01,0x00,0x00,0x01,0xd4,0x0d,0x01,0x00,0x02,0xf6,0x70,0x0e,0x01,0x00,0x02,
            0xb2,0x00,0x0f,0x01,0x00,0x00,0x61,0xcd,0x10,0x01,0x00,0x00,0x5c,0xca,0x11,0x01,
            0x13,0x8d,0x12,0x01,0x00,0x00,0xec,0x0d
        };
        PolicyLimits lim{};
        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 9000;
        pol.max_delta_v = 1.0f;
        pol.charge_cap = 90.0f;
        pol.discharge_cap = 120.0f;
        char out[256];

        // 12a. Healthy baseline pack does NOT need prot recheck
        PackState p_ok{};
        assert(parse_tbd_binary_resp(tlv_base, sizeof(tlv_base), 1, 10000, lim, p_ok));
        assert(!pack_needs_prot_recheck(p_ok));
        assert(p_ok.core.allow_charge && p_ok.core.allow_discharge && !p_ok.core.critical);

        // 12b. Single-cell 2250mV UV needle spike -> blocks discharge ONLY, keeps charge & real SOC, flags recheck
        uint8_t tlv_uv[sizeof(tlv_base)];
        std::memcpy(tlv_uv, tlv_base, sizeof(tlv_base));
        tlv_uv[6] = 0x08; tlv_uv[7] = 0xCA; // cell 1 = 2250 mV
        tlv_uv[sizeof(tlv_uv) - 2] = tbd_checksum(tlv_uv, sizeof(tlv_uv) - 2);
        PackState p_uv{};
        assert(parse_tbd_binary_resp(tlv_uv, sizeof(tlv_uv), 1, 10000, lim, p_uv));
        assert(p_uv.ext.prot_flags == 0x0004u);
        assert(!p_uv.core.critical);
        assert(p_uv.core.allow_charge);
        assert(!p_uv.core.allow_discharge);
        assert(pack_needs_prot_recheck(p_uv));

        uint8_t tlv_p2[sizeof(tlv_base)];
        std::memcpy(tlv_p2, tlv_base, sizeof(tlv_base));
        tlv_p2[1] = 0x02;
        tlv_p2[sizeof(tlv_p2) - 2] = tbd_checksum(tlv_p2, sizeof(tlv_p2) - 2);
        PackState p2{};
        assert(parse_tbd_binary_resp(tlv_p2, sizeof(tlv_p2), 2, 10000, lim, p2));
        uint8_t tlv_p3[sizeof(tlv_base)];
        std::memcpy(tlv_p3, tlv_base, sizeof(tlv_base));
        tlv_p3[1] = 0x03;
        tlv_p3[sizeof(tlv_p3) - 2] = tbd_checksum(tlv_p3, sizeof(tlv_p3) - 2);
        PackState p3{};
        assert(parse_tbd_binary_resp(tlv_p3, sizeof(tlv_p3), 3, 10000, lim, p3));
        PackState bank_uv_packs[3] = {p_uv, p2, p3};
        BankExt b_uv{};
        assert(aggregate_bank(bank_uv_packs, 3, 10100, pol, b_uv));
        assert(classify_bank_inhibit(bank_uv_packs, 3, 10100, pol) == INHIBIT_NONE);
        assert(b_uv.core.valid && b_uv.core.charge && !b_uv.core.discharge);
        assert(b_uv.core.ccl > 0.0f && b_uv.core.dcl == 0.0f);
        assert(std::fabs(b_uv.core.soc - 84.22f) < 0.1f);

        size_t o63_uv = handle_pylontech_request("~200246630000FDA9\r", 18, b_uv, out, sizeof(out));
        assert(o63_uv > 0 && verify_ydt_checksum(out, o63_uv));
        // 63H ends with allow status 0x80 (Allow Charge=Yes, Allow Discharge=No) before 4-hex checksum + '\r'
        assert(std::strncmp(out + o63_uv - 7, "80", 2) == 0);
        size_t o61_uv = handle_pylontech_request("~200246610000FDAB\r", 18, b_uv, out, sizeof(out));
        assert(o61_uv > 18 && verify_ydt_checksum(out, o61_uv));
        auto info61_uv = from_hex(std::string(out + 13, o61_uv - 18).c_str());
        assert(info61_uv.size() == 49 && info61_uv[4] == 84u); // real SOC preserved (NOT 0%)
        size_t o62_uv = handle_pylontech_request("~200246620000FDAA\r", 18, b_uv, out, sizeof(out));
        assert(o62_uv > 0 && verify_ydt_checksum(out, o62_uv));
        assert(std::strncmp(out + 13, "10001000", 8) == 0); // p1 Cell UV prot (0x10), p2 NO System Fault (0x00)

        // 12c. Single-cell soft OV (3660mV) & hard OV (3760mV) -> blocks charge ONLY, keeps discharge & real SOC
        uint8_t tlv_sov[sizeof(tlv_base)];
        std::memcpy(tlv_sov, tlv_base, sizeof(tlv_base));
        tlv_sov[6] = 0x0E; tlv_sov[7] = 0x4C; // 3660 mV
        tlv_sov[sizeof(tlv_sov) - 2] = tbd_checksum(tlv_sov, sizeof(tlv_sov) - 2);
        PackState p_sov{};
        assert(parse_tbd_binary_resp(tlv_sov, sizeof(tlv_sov), 1, 10000, lim, p_sov));
        assert((p_sov.ext.warn_flags & 0x0001u) != 0u && p_sov.ext.prot_flags == 0u);
        assert(!p_sov.core.critical && !p_sov.core.allow_charge && p_sov.core.allow_discharge);
        assert(pack_needs_prot_recheck(p_sov));

        uint8_t tlv_ov[sizeof(tlv_base)];
        std::memcpy(tlv_ov, tlv_base, sizeof(tlv_base));
        tlv_ov[6] = 0x0E; tlv_ov[7] = 0xB0; // 3760 mV
        tlv_ov[sizeof(tlv_ov) - 2] = tbd_checksum(tlv_ov, sizeof(tlv_ov) - 2);
        PackState p_ov{};
        assert(parse_tbd_binary_resp(tlv_ov, sizeof(tlv_ov), 1, 10000, lim, p_ov));
        assert((p_ov.ext.prot_flags & 0x0001u) != 0u);
        assert(!p_ov.core.critical && !p_ov.core.allow_charge && p_ov.core.allow_discharge);
        assert(pack_needs_prot_recheck(p_ov));

        PackState bank_ov_packs[3] = {p_ov, p2, p3};
        BankExt b_ov{};
        assert(aggregate_bank(bank_ov_packs, 3, 10100, pol, b_ov));
        assert(b_ov.core.valid && !b_ov.core.charge && b_ov.core.discharge);
        assert(b_ov.core.ccl == 0.0f && b_ov.core.dcl > 0.0f);
        assert(std::fabs(b_ov.core.soc - 84.22f) < 0.1f);
        size_t o63_ov = handle_pylontech_request("~200246630000FDA9\r", 18, b_ov, out, sizeof(out));
        assert(o63_ov > 0 && verify_ydt_checksum(out, o63_ov));
        assert(std::strncmp(out + o63_ov - 7, "40", 2) == 0); // 0x40 = Allow Charge=No, Allow Discharge=Yes
        size_t o61_ov = handle_pylontech_request("~200246610000FDAB\r", 18, b_ov, out, sizeof(out));
        assert(o61_ov > 18 && verify_ydt_checksum(out, o61_ov));
        auto info61_ov = from_hex(std::string(out + 13, o61_ov - 18).c_str());
        assert(info61_ov.size() == 49 && info61_ov[4] == 84u);
        size_t o62_ov = handle_pylontech_request("~200246620000FDAA\r", 18, b_ov, out, sizeof(out));
        assert(o62_ov > 0 && verify_ydt_checksum(out, o62_ov));
        assert(std::strncmp(out + 13, "20002000", 8) == 0); // a1=0x20 p1=0x20 p2=0x00 (NO System Fault)

        // 12d. Extreme thermal fault (OT 66C / UT -15C) & contradictory OV+UV MUST stay fail-closed CRITICAL
        uint8_t tlv_ot[sizeof(tlv_base)];
        std::memcpy(tlv_ot, tlv_base, sizeof(tlv_base));
        tlv_ot[59] = 0x74; // 116 - 50 = 66 C (>= 65C)
        tlv_ot[sizeof(tlv_ot) - 2] = tbd_checksum(tlv_ot, sizeof(tlv_ot) - 2);
        PackState p_ot{};
        assert(parse_tbd_binary_resp(tlv_ot, sizeof(tlv_ot), 1, 10000, lim, p_ot));
        assert(p_ot.ext.prot_flags == 0x0200u && p_ot.core.critical);
        assert(!p_ot.core.allow_charge && !p_ot.core.allow_discharge);
        assert(pack_needs_prot_recheck(p_ot));

        PackState bank_ot_packs[3] = {p_ot, p2, p3};
        BankExt b_ot{};
        assert(!aggregate_bank(bank_ot_packs, 3, 10100, pol, b_ot));
        assert(classify_bank_inhibit(bank_ot_packs, 3, 10100, pol) == INHIBIT_CRITICAL);
        assert(!b_ot.core.valid && b_ot.core.ccl == 0.0f && b_ot.core.dcl == 0.0f);
        size_t o63_ot = handle_pylontech_request("~200246630000FDA9\r", 18, b_ot, out, sizeof(out));
        assert(o63_ot > 0 && std::strncmp(out + o63_ot - 7, "00", 2) == 0);
        size_t o62_ot = handle_pylontech_request("~200246620000FDAA\r", 18, b_ot, out, sizeof(out));
        assert(o62_ot > 0 && std::strncmp(out + 13, "08000808", 8) == 0); // p2 = 0x08 System Fault

        uint8_t tlv_ut[sizeof(tlv_base)];
        std::memcpy(tlv_ut, tlv_base, sizeof(tlv_base));
        tlv_ut[51] = 0x23; // 35 - 50 = -15 C (<= -10C)
        tlv_ut[sizeof(tlv_ut) - 2] = tbd_checksum(tlv_ut, sizeof(tlv_ut) - 2);
        PackState p_ut{};
        assert(parse_tbd_binary_resp(tlv_ut, sizeof(tlv_ut), 1, 10000, lim, p_ut));
        assert(p_ut.ext.prot_flags == 0x0400u && p_ut.core.critical);

        uint8_t tlv_ovuv[sizeof(tlv_base)];
        std::memcpy(tlv_ovuv, tlv_base, sizeof(tlv_base));
        tlv_ovuv[6] = 0x0E; tlv_ovuv[7] = 0xB0; // cell 1 = 3760 mV
        tlv_ovuv[8] = 0x08; tlv_ovuv[9] = 0xCA; // cell 2 = 2250 mV
        tlv_ovuv[sizeof(tlv_ovuv) - 2] = tbd_checksum(tlv_ovuv, sizeof(tlv_ovuv) - 2);
        PackState p_ovuv{};
        assert(parse_tbd_binary_resp(tlv_ovuv, sizeof(tlv_ovuv), 1, 10000, lim, p_ovuv));
        assert(p_ovuv.ext.prot_flags == 0x0005u && p_ovuv.core.critical);
        assert(!p_ovuv.core.allow_charge && !p_ovuv.core.allow_discharge);
    }

    // 13. Per-pack freshness eviction prevents dying pack(s) from triggering INHIBIT_STALE across healthy packs (v3.2.1)
    {
        assert(!should_evict_missed_pack(1u, 3u, 4000u, 16000u, 2500u));
        assert(!should_evict_missed_pack(2u, 3u, 9300u, 16000u, 2500u));
        assert(should_evict_missed_pack(3u, 3u, 9000u, 16000u, 2500u));
        assert(should_evict_missed_pack(2u, 3u, 13500u, 16000u, 2500u));
        assert(should_evict_missed_pack(2u, 3u, 14800u, 16000u, 2500u));
        // Unsigned underflow safety when freshness_ms <= guard_margin_ms
        assert(!should_evict_missed_pack(1u, 3u, 100u, 2000u, 2500u));
        assert(should_evict_missed_pack(3u, 3u, 100u, 2000u, 2500u));

        // Simulate 3-pack bank where Pack 1 & Pack 2 miss (age 14800 ms) while Pack 3 is fresh (age 1500 ms)
        const uint8_t tlv_base[140] = {
            0x7e,0x01,0x01,0x86,
            0x01,0x0f,0x0d,0x08,0x0d,0x06,0x0d,0x05,0x0d,0x06,0x0d,0x07,0x0d,0x05,0x0d,0x07,
            0x0d,0x07,0x0d,0x06,0x0d,0x06,0x0d,0x07,0x0d,0x08,0x0d,0x08,0x0d,0x07,0x0d,0x06,
            0x02,0x01,0x75,0x30,0x03,0x01,0x20,0xe6,0x04,0x01,0x27,0x10,0x05,0x08,0x00,0x54,
            0x00,0x54,0x00,0x54,0x00,0x54,0x20,0x57,0x20,0x55,0x20,0x54,0x20,0x54,0x06,0x05,
            0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x07,0x01,0x00,0x05,0x08,0x01,
            0x13,0x8b,0x09,0x01,0x27,0x10,0x0a,0x01,0x00,0x00,0x0b,0x01,0x00,0x00,0x01,0xe9,
            0x0c,0x01,0x00,0x00,0x01,0xd4,0x0d,0x01,0x00,0x02,0xf6,0x70,0x0e,0x01,0x00,0x02,
            0xb2,0x00,0x0f,0x01,0x00,0x00,0x61,0xcd,0x10,0x01,0x00,0x00,0x5c,0xca,0x11,0x01,
            0x13,0x8d,0x12,0x01,0x00,0x00,0xec,0x0d
        };
        PolicyLimits lim{};
        lim.cvl_v = 53.6f; lim.dvl_v = 46.0f; lim.ccl_a = 90.0f; lim.dcl_a = 120.0f;
        PackState sim_packs[3]{};
        for (uint8_t idx = 0; idx < 3u; ++idx) {
            uint8_t buf[140];
            std::memcpy(buf, tlv_base, sizeof(buf));
            buf[1] = static_cast<uint8_t>(idx + 1u);
            buf[sizeof(buf) - 2] = tbd_checksum(buf, sizeof(buf) - 2);
            uint32_t ts = (idx < 2u) ? 20000u : 33300u;
            assert(parse_tbd_binary_resp(buf, sizeof(buf), idx + 1u, ts, lim, sim_packs[idx]));
        }
        bool sim_online[3] = {true, true, true};
        uint8_t sim_miss[3] = {2u, 2u, 0u};
        const uint32_t now_ms = 34800u;

        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 16000u;
        pol.max_delta_v = 1.0f;
        DynamicLimits dl{};
        dl.ccl_1pack_a = 45.0f;
        dl.dcl_1pack_a = 80.0f;
        dl.ccl_per_pack_a = 30.0f;
        dl.dcl_per_pack_a = 50.0f;
        dl.ccl_max_a = 90.0f;
        dl.dcl_max_a = 120.0f;

        for (uint8_t idx = 0; idx < 3u; ++idx) {
            if (sim_online[idx] && sim_miss[idx] > 0u) {
                uint32_t age = now_ms - sim_packs[idx].core.sampled_ms;
                if (should_evict_missed_pack(sim_miss[idx], 3u, age, pol.freshness_ms, 1500u)) {
                    sim_online[idx] = false;
                    sim_miss[idx] = 0u;
                }
            }
        }
        assert(!sim_online[0] && !sim_online[1] && sim_online[2]);

        PackState active_packs[3]{};
        size_t active_n = 0u;
        for (uint8_t idx = 0; idx < 3u; ++idx) {
            if (sim_online[idx]) active_packs[active_n++] = sim_packs[idx];
        }
        assert(active_n == 1u);
        compute_dynamic_caps(active_n, dl, pol.charge_cap, pol.discharge_cap);
        BankExt bank_ok{};
        assert(aggregate_bank(active_packs, active_n, now_ms, pol, bank_ok));
        assert(bank_ok.core.valid && bank_ok.pack_count == 1u);
        assert(std::fabs(bank_ok.core.ccl - 45.0f) < 0.01f && std::fabs(bank_ok.core.dcl - 80.0f) < 0.01f);
        assert(classify_bank_inhibit(active_packs, active_n, now_ms, pol) == INHIBIT_NONE);

        // If the remaining pack also fails and all packs are evicted, bank fails closed (0A / INHIBIT)
        compute_dynamic_caps(0u, dl, pol.charge_cap, pol.discharge_cap);
        BankExt bank_empty{};
        assert(!aggregate_bank(active_packs, 0u, now_ms, pol, bank_empty));
        assert(!bank_empty.core.valid && !bank_empty.has_telemetry);
        assert(std::fabs(bank_empty.core.ccl - 0.0f) < 0.01f && std::fabs(bank_empty.core.dcl - 0.0f) < 0.01f);
    }

    // 14. Full-charge anti-flapping: CCL tapering, OV charge hysteresis (3650 -> 3450 mV), & top-of-charge DELTA_V guard (v3.3.0)
    {
        // 14a. Dynamic CCL tapering math (3-pack 90A, 2-pack 60A, 1-pack 45A, no-cell pass-through)
        assert(std::fabs(compute_tapered_ccl(90.0f, 3400u, 3u) - 90.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(90.0f, 3450u, 3u) - 20.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(90.0f, 3520u, 3u) - 10.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(90.0f, 3580u, 3u) - 5.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(90.0f, 3650u, 3u) - 0.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(45.0f, 3480u, 1u) - 10.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(45.0f, 3530u, 1u) - 5.0f) < 0.01f);
        assert(std::fabs(compute_tapered_ccl(60.0f, 0u, 2u) - 60.0f) < 0.01f);

        Policy pol{};
        pol.approved = true;
        pol.freshness_ms = 16000u;
        pol.max_delta_v = 1.0f;
        pol.charge_cap = 90.0f;
        pol.discharge_cap = 120.0f;

        auto make_full_pack = [](uint8_t addr, float v, uint16_t max_cmv) {
            PackState p{};
            p.detected_proto = PROTO_TBD_BINARY;
            p.addr = addr;
            p.core.complete = true;
            p.core.identity_verified = true;
            p.core.limits_verified = true;
            p.core.sampled_ms = 10000u;
            p.core.bus_v = v;
            p.core.bus_a = 1.5f;
            p.core.soc = 100.0f;
            p.core.capacity_ah = 100.0f;
            p.core.ccl = 90.0f;
            p.core.dcl = 120.0f;
            p.core.cvl = 53.2f;
            p.core.dvl = 46.0f;
            p.core.allow_charge = (max_cmv < CELL_OV_CUTOFF_MV);
            p.core.allow_discharge = true;
            p.core.critical = false;
            p.ext.rem_cap_ah = 100.0f;
            p.ext.soh = 100.0f;
            p.ext.cell_count = 15u;
            p.ext.min_cell_mv = 3400u;
            p.ext.max_cell_mv = max_cmv;
            p.ext.avg_temp_c = 34.0f;
            return p;
        };

        // 14b. OV Hysteresis (3655mV -> OFF -> 3648mV stays OFF -> 3460mV stays OFF -> 3450mV ON @ 20A)
        ChargeGateState cg{};
        PackState p3[3] = {
            make_full_pack(1u, 53.15f, 3655u),
            make_full_pack(2u, 53.14f, 3550u),
            make_full_pack(3u, 53.16f, 3540u)
        };
        BankExt b{};
        assert(aggregate_bank(p3, 3u, 11000u, pol, b));
        apply_bank_charge_control(b, p3, 3u, pol, cg);
        assert(cg.ov_charge_latched && !b.core.charge && b.core.discharge && b.core.valid);
        assert(std::fabs(b.core.ccl - 0.0f) < 0.01f && std::fabs(b.core.dcl - 120.0f) < 0.01f);

        char out63[128];
        size_t n63 = handle_pylontech_request("~200246630000FDA9\r", 18, b, out63, sizeof(out63));
        assert(n63 > 18 && std::strncmp(out63 + n63 - 7, "40", 2) == 0); // Charge=NO, Discharge=YES

        // Cell drops just below 3650mV -> MUST stay OFF (anti-flapping!)
        p3[0] = make_full_pack(1u, 53.10f, 3648u);
        assert(aggregate_bank(p3, 3u, 11000u, pol, b));
        apply_bank_charge_control(b, p3, 3u, pol, cg);
        assert(cg.ov_charge_latched && !b.core.charge && b.core.discharge);
        assert(std::fabs(b.core.ccl - 0.0f) < 0.01f);

        // Still above 3450mV (e.g. 3460mV) -> MUST stay OFF
        p3[0] = make_full_pack(1u, 52.80f, 3460u);
        assert(aggregate_bank(p3, 3u, 11000u, pol, b));
        apply_bank_charge_control(b, p3, 3u, pol, cg);
        assert(cg.ov_charge_latched && !b.core.charge);

        // Drops to <= 3450mV -> hysteresis clears and permits gently tapered 20A charge
        p3[0] = make_full_pack(1u, 52.40f, 3450u);
        p3[1] = make_full_pack(2u, 52.38f, 3440u);
        p3[2] = make_full_pack(3u, 52.42f, 3435u);
        assert(aggregate_bank(p3, 3u, 11000u, pol, b));
        apply_bank_charge_control(b, p3, 3u, pol, cg);
        assert(!cg.ov_charge_latched && b.core.charge && b.core.discharge);
        assert(std::fabs(b.core.ccl - 20.0f) < 0.01f);

        // 14c. Top-of-charge DELTA_V (1.40V spread @ 51.8V vs 53.2V) on 3-pack IHF6200 & 2-pack ILS6300
        // MUST block charge ONLY (63H=0x40, SOC=100%, DCL=120A/100A), NOT trip INHIBIT_DELTA_V to PLN!
        PackState toc3[3] = {
            make_full_pack(1u, 51.80f, 3500u),
            make_full_pack(2u, 53.20f, 3550u),
            make_full_pack(3u, 53.18f, 3540u)
        };
        assert(classify_bank_inhibit(toc3, 3u, 11000u, pol) == INHIBIT_NONE);
        assert(aggregate_bank(toc3, 3u, 11000u, pol, b));
        apply_bank_charge_control(b, toc3, 3u, pol, cg);
        assert(cg.dv_charge_latched && b.core.valid && !b.core.charge && b.core.discharge);
        assert(std::fabs(b.core.ccl - 0.0f) < 0.01f && std::fabs(b.core.dcl - 120.0f) < 0.01f);
        assert(std::fabs(b.core.soc - 100.0f) < 0.01f);
        n63 = handle_pylontech_request("~200246630000FDA9\r", 18, b, out63, sizeof(out63));
        assert(n63 > 18 && std::strncmp(out63 + n63 - 7, "40", 2) == 0);

        // 2-pack ILS6300 top-of-charge DELTA_V
        ChargeGateState cg2{};
        Policy pol2 = pol;
        pol2.charge_cap = 60.0f;
        pol2.discharge_cap = 100.0f;
        PackState toc2[2] = {
            make_full_pack(1u, 51.90f, 3490u),
            make_full_pack(2u, 53.20f, 3540u)
        };
        toc2[0].core.ccl = 60.0f; toc2[0].core.dcl = 100.0f;
        toc2[1].core.ccl = 60.0f; toc2[1].core.dcl = 100.0f;
        assert(classify_bank_inhibit(toc2, 2u, 11000u, pol2) == INHIBIT_NONE);
        assert(aggregate_bank(toc2, 2u, 11000u, pol2, b));
        apply_bank_charge_control(b, toc2, 2u, pol2, cg2);
        assert(cg2.dv_charge_latched && b.core.valid && !b.core.charge && b.core.discharge);
        assert(std::fabs(b.core.ccl - 0.0f) < 0.01f && std::fabs(b.core.dcl - 100.0f) < 0.01f);

        // Hysteresis recovery for dv_charge_latched only when dv <= 0.5V (0.5 * max_delta_v)
        toc2[0].core.bus_v = 52.30f; // dv = 0.90V -> still latched!
        assert(aggregate_bank(toc2, 2u, 11000u, pol2, b));
        apply_bank_charge_control(b, toc2, 2u, pol2, cg2);
        assert(cg2.dv_charge_latched && !b.core.charge);
        toc2[0].core.bus_v = 52.80f; // dv = 0.40V <= 0.50V -> clears latch!
        assert(aggregate_bank(toc2, 2u, 11000u, pol2, b));
        apply_bank_charge_control(b, toc2, 2u, pol2, cg2);
        assert(!cg2.dv_charge_latched && b.core.charge);

        // 14d. Severe spread (>2.5V even @ high V, or discharged <50.5V) MUST STILL fail-closed INHIBIT_DELTA_V
        toc3[0].core.bus_v = 50.60f; // dv = 2.60V > 2.5V
        assert(classify_bank_inhibit(toc3, 3u, 11000u, pol) == INHIBIT_DELTA_V);
        assert(!aggregate_bank(toc3, 3u, 11000u, pol, b));
        assert(!b.core.valid && std::fabs(b.core.ccl - 0.0f) < 0.01f && std::fabs(b.core.dcl - 0.0f) < 0.01f);

        toc2[0].core.bus_v = 49.50f; // min_v < 50.5V, dv = 3.70V
        assert(classify_bank_inhibit(toc2, 2u, 11000u, pol2) == INHIBIT_DELTA_V);
        assert(!aggregate_bank(toc2, 2u, 11000u, pol2, b));

        // 14e. A high-SOC pack stops charging without losing discharge or falsifying SOC.
        for (size_t count = 1u; count <= 4u; ++count) {
            PackState packs[4]{};
            for (size_t i = 0u; i < count; ++i) {
                packs[i] = make_full_pack(static_cast<uint8_t>(i + 1u), 50.8f, 3400u);
                packs[i].core.soc = 96.0f;
            }
            DynamicLimits limits{};
            limits.ccl_max_a = 90.0f;
            limits.dcl_max_a = 120.0f;
            Policy charge_policy = pol;
            compute_dynamic_caps(count, limits, charge_policy.charge_cap, charge_policy.discharge_cap);
            ChargeGateState voltage_gate{};
            ChargeSocGateState soc_gate{};
            const auto sample = [&](float highest_soc, uint8_t limit_pct) {
                packs[count - 1u].core.soc = highest_soc;
                assert(aggregate_bank(packs, count, 11000u, charge_policy, b));
                apply_bank_charge_control(b, packs, count, charge_policy, voltage_gate);
                apply_charge_soc_limit(b, limit_pct, soc_gate);
            };

            const uint8_t limit = CHARGE_SOC_LIMIT_DEFAULT_PCT;
            sample(98.99f, limit);
            assert(b.core.charge && !b.soc_charge_held);

            sample(99.0f, limit);
            assert(b.max_pack_soc == 99.0f);
            assert(count == 1u || b.core.soc < 99.0f);
            assert(b.core.valid && b.soc_charge_held && !b.core.charge && b.core.discharge);
            assert(b.core.ccl == 0.0f && b.core.dcl == charge_policy.discharge_cap);
            assert(classify_bank_inhibit(packs, count, 11000u, charge_policy) == INHIBIT_NONE);

            char expected_limits[19];
            std::snprintf(expected_limits, sizeof(expected_limits), "CFD0B3B00000%04X40",
                          static_cast<unsigned>(b.core.dcl * 10.0f));
            n63 = handle_pylontech_request("~200246630000FDA9\r", 18, b, out63, sizeof(out63));
            assert(n63 > 18 && verify_ydt_checksum(out63, n63));
            assert(std::strstr(out63, expected_limits) != nullptr);

            BankExt unheld{};
            assert(aggregate_bank(packs, count, 11000u, charge_policy, unheld));
            for (const char* request : {"~200246610000FDAB\r", "~200246620000FDAA\r"}) {
                char baseline[128], held[128];
                const size_t n = handle_pylontech_request(request, 18, unheld, baseline, sizeof(baseline));
                assert(n > 18 && handle_pylontech_request(request, 18, b, held, sizeof(held)) == n);
                assert(std::memcmp(baseline, held, n) == 0);
            }

            sample(97.01f, limit);
            assert(b.soc_charge_held && !b.core.charge);

            // Invalid or missing samples leave the SOC hold pending and preserve fail-closed output.
            assert(!aggregate_bank(packs, count, 27000u, charge_policy, b));
            apply_charge_soc_limit(b, limit, soc_gate);
            assert(soc_gate.held && !b.core.valid && b.core.ccl == 0.0f && b.core.dcl == 0.0f);
            assert(!aggregate_bank(packs, 0u, 27000u, charge_policy, b));
            apply_charge_soc_limit(b, limit, soc_gate);
            assert(soc_gate.held && handle_pylontech_request("~200246630000FDA9\r", 18, b, out63, sizeof(out63)) == 0);
            sample(98.0f, limit);
            assert(b.soc_charge_held && !b.core.charge);
            sample(97.0f, limit);
            assert(!b.soc_charge_held && b.core.charge && b.core.ccl == charge_policy.charge_cap);

            sample(100.0f, limit);
            assert(b.soc_charge_held && !b.core.charge);
            sample(100.0f, CHARGE_SOC_LIMIT_DISABLED_PCT);
            assert(!b.soc_charge_held && b.core.charge);

            packs[0].core.allow_discharge = false;
            packs[0].ext.max_cell_mv = CELL_OV_CUTOFF_MV;
            sample(96.0f, CHARGE_SOC_LIMIT_DISABLED_PCT);
            assert(!b.soc_charge_held && !b.core.charge && !b.core.discharge);
            assert(b.core.ccl == 0.0f && b.core.dcl == 0.0f);
        }
    }

    // 15. OLED 0.96-inch (SSD1306 128x64) Battery SOC giant-character rendering
    {
        char txt[8];
        assert(oled_soc::format_soc_text(false, 79.0f, txt, sizeof(txt)) == 3u && std::strcmp(txt, "--%") == 0);
        assert(oled_soc::format_soc_text(true, NAN, txt, sizeof(txt)) == 3u && std::strcmp(txt, "--%") == 0);
        assert(oled_soc::format_soc_text(true, -5.0f, txt, sizeof(txt)) == 2u && std::strcmp(txt, "0%") == 0);
        assert(oled_soc::format_soc_text(true, 78.4f, txt, sizeof(txt)) == 3u && std::strcmp(txt, "78%") == 0);
        assert(oled_soc::format_soc_text(true, 78.6f, txt, sizeof(txt)) == 3u && std::strcmp(txt, "79%") == 0);
        assert(oled_soc::format_soc_text(true, 99.6f, txt, sizeof(txt)) == 4u && std::strcmp(txt, "100%") == 0);
        assert(oled_soc::format_soc_text(true, 120.0f, txt, sizeof(txt)) == 4u && std::strcmp(txt, "100%") == 0);

        auto measure_bounds = [](const oled_soc::SocFramebuffer& fb, int& min_x, int& max_x, int& min_y, int& max_y, int& lit) {
            min_x = oled_soc::kWidth;
            max_x = -1;
            min_y = oled_soc::kHeight;
            max_y = -1;
            lit = 0;
            for (int y = 0; y < oled_soc::kHeight; ++y) {
                for (int x = 0; x < oled_soc::kWidth; ++x) {
                    if (fb.getPixel(x, y)) {
                        if (x < min_x) min_x = x;
                        if (x > max_x) max_x = x;
                        if (y < min_y) min_y = y;
                        if (y > max_y) max_y = y;
                        ++lit;
                    }
                }
            }
        };

        oled_soc::SocFramebuffer fb{};
        int min_x = 0, max_x = 0, min_y = 0, max_y = 0, lit = 0;

        oled_soc::render_soc_screen(false, 0.0f, fb);
        measure_bounds(fb, min_x, max_x, min_y, max_y, lit);
        assert(min_x >= 1 && max_x <= 126 && (max_x - min_x + 1) >= 120);
        assert(min_y >= 1 && max_y <= 62 && (max_y - min_y + 1) >= 58);

        oled_soc::render_soc_screen(true, 8.0f, fb);
        measure_bounds(fb, min_x, max_x, min_y, max_y, lit);
        assert(min_x >= 1 && max_x <= 126 && (max_x - min_x + 1) >= 112);
        assert(min_y == 1 && max_y == 62);

        oled_soc::render_soc_screen(true, 79.0f, fb);
        measure_bounds(fb, min_x, max_x, min_y, max_y, lit);
        assert(min_x == 2 && max_x >= 122 && max_x <= 126);
        assert(min_y == 1 && max_y == 62);

        oled_soc::render_soc_screen(true, 100.0f, fb);
        measure_bounds(fb, min_x, max_x, min_y, max_y, lit);
        assert(min_x >= 1 && max_x <= 127 && (max_x - min_x + 1) >= 122);
        assert(min_y == 1 && max_y == 62);

        // Ensure every digit 0..9 produces a distinct 128x64 framebuffer.
        oled_soc::SocFramebuffer digit_fbs[10]{};
        for (int d = 0; d < 10; ++d) {
            oled_soc::render_soc_screen(true, static_cast<float>(d), digit_fbs[d]);
            measure_bounds(digit_fbs[d], min_x, max_x, min_y, max_y, lit);
            assert(min_y == 1 && max_y == 62 && lit > 900);
            for (int prev = 0; prev < d; ++prev) {
                assert(std::memcmp(digit_fbs[d].buf, digit_fbs[prev].buf, oled_soc::kBufferBytes) != 0);
            }
        }
    }

    std::cout << "ALL 15 C++17 bridge protocol, safety & OLED SOC suites PASS\n";
    return 0;
}
