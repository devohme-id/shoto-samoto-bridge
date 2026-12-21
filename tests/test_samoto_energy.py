import re
import unittest
import xml.etree.ElementTree as ET

from test_ha_artifacts import REPO_ROOT, load_yaml_file


class TestSamotoEnergy(unittest.TestCase):
    def test_dashboard_entities_and_sources(self):
        codec_text = (
            REPO_ROOT / "ihf6200" / "firmware" / "samoto_energy_monitor_ihf6200" / "energy_console_codec.hpp"
        ).read_text(encoding="utf-8")
        edisc_map = {
            "EDISC_BINARY_SENSOR": "binary_sensor",
            "EDISC_SENSOR": "sensor",
            "EDISC_TEXT": "text",
            "EDISC_SELECT": "select",
            "EDISC_SWITCH": "switch",
            "EDISC_BUTTON": "button",
        }
        disc_items = re.findall(r'\{\s*(EDISC_[A-Z_]+)\s*,\s*"([a-z0-9_]+)"\s*,', codec_text)
        self.assertEqual(len(disc_items), 8)

        all_ids = set()
        for site in ("ihf6200", "ils6300"):
            with self.subTest(site=site):
                prefix = f"samoto_energy_{site}"
                topics = f"samoto_energy/{site}"
                site_ha = REPO_ROOT / site / "homeassistant"
                package = load_yaml_file(site_ha / "packages" / f"{prefix}.yaml")
                dashboard = load_yaml_file(site_ha / "dashboards" / f"{prefix}_dashboard.yaml")
                sensors = {item["default_entity_id"]: item for item in package["mqtt"]["sensor"]}
                self.assertEqual(len(sensors), len(package["mqtt"]["sensor"]))
                tmpl_sensors = {
                    sensor["default_entity_id"]: sensor
                    for block in package.get("template", [])
                    for sensor in block.get("sensor", [])
                }
                discovery_supplied = {f"{edisc_map[t]}.{prefix}_{obj}" for t, obj in disc_items}
                supplied = (
                    set(sensors)
                    | set(tmpl_sensors)
                    | {f"sensor.{key}" for key in package["utility_meter"]}
                    | {f"input_number.{key}" for key in package.get("input_number", {})}
                    | discovery_supplied
                )
                self.assertFalse(all_ids & supplied)
                all_ids.update(supplied)

                def inspect(value):
                    if isinstance(value, dict):
                        if "entity" in value:
                            self.assertIn(value["entity"], supplied)
                        for child in value.values():
                            inspect(child)
                    elif isinstance(value, list):
                        for child in value:
                            inspect(child)

                inspect(dashboard)
                dash_text = (site_ha / "dashboards" / f"{prefix}_dashboard.yaml").read_text(encoding="utf-8")
                for eid in discovery_supplied:
                    self.assertIn(eid, dash_text, f"{site} energy dashboard missing discovery entity {eid}")
                for channel in ("grid", "load", "pv"):
                    source = f"sensor.{prefix}_{channel}_energy"
                    self.assertEqual(sensors[source]["state_topic"], f"{topics}/{channel}")
                    self.assertEqual(sensors[source]["device_class"], "energy")
                    self.assertEqual(sensors[source]["state_class"], "total_increasing")
                    self.assertEqual(sensors[source]["unit_of_measurement"], "kWh")
                    int_sensors = {
                        item["name"]: item
                        for item in package.get("sensor", [])
                        if item.get("platform") == "integration"
                    }
                    int_name = f"{prefix}_{channel}_energy_integrated"
                    self.assertIn(int_name, int_sensors)
                    self.assertEqual(int_sensors[int_name]["source"], f"sensor.{prefix}_{channel}_power")
                    self.assertEqual(int_sensors[int_name]["method"], "left")
                    self.assertEqual(int_sensors[int_name]["unit_prefix"], "k")
                    self.assertEqual(int_sensors[int_name]["unit_time"], "h")
                    self.assertEqual(int_sensors[int_name]["max_sub_interval"], {"minutes": 1})
                    for cycle in ("daily", "monthly", "yearly"):
                        meter = package["utility_meter"][f"{prefix}_{channel}_{cycle}"]
                        self.assertEqual(meter["source"], f"sensor.{int_name}")
                        self.assertEqual(meter["cycle"], cycle)
                        self.assertFalse(meter["periodically_resetting"])

                battery = sensors[f"sensor.{prefix}_battery_power"]
                self.assertEqual(battery["state_topic"], f"shoto_bridge/{site}/bank")
                self.assertEqual(battery["expire_after"], 15)
                self.assertIn("value_json.valid is sameas true", battery["availability"][1]["value_template"])
                grid_status = sensors[f"sensor.{prefix}_grid_status"]
                self.assertEqual(grid_status["state_topic"], f"{topics}/grid")
                self.assertEqual(grid_status["expire_after"], 20)
                self.assertIn("value_json.ok is sameas true", grid_status["value_template"])
                pv_status = sensors[f"sensor.{prefix}_pv_status"]
                self.assertEqual(pv_status["state_topic"], f"{topics}/pv")
                self.assertEqual(pv_status["expire_after"], 20)
                load_status = sensors[f"sensor.{prefix}_load_status"]
                self.assertEqual(load_status["state_topic"], f"{topics}/load")
                self.assertEqual(load_status["expire_after"], 20)
                self.assertIn("value_json.ok is sameas true", load_status["value_template"])
                gap_sensor = tmpl_sensors[f"sensor.{prefix}_grid_load_gap_power"]
                bal_sensor = tmpl_sensors[f"sensor.{prefix}_grid_load_balance_status"]
                self.assertIn("unit_of_measurement", gap_sensor["state"])
                self.assertIn(f"{prefix}_pln_tariff_rp", package.get("input_number", {}))
                for cycle in ("daily", "monthly"):
                    for metric in (
                        f"plts_saved_energy_{cycle}",
                        f"plts_share_{cycle}",
                        f"plts_savings_{cycle}_idr",
                        f"grid_cost_{cycle}_idr",
                        f"baseline_cost_{cycle}_idr",
                    ):
                        eid = f"sensor.{prefix}_{metric}"
                        self.assertIn(eid, tmpl_sensors)
                        self.assertIn(eid, dash_text)
                        if metric.endswith("_idr"):
                            self.assertEqual(tmpl_sensors[eid]["device_class"], "monetary")
                            self.assertEqual(tmpl_sensors[eid]["unit_of_measurement"], "IDR")
                            self.assertNotIn("state_class", tmpl_sensors[eid])
                self.assertIn("unit_of_measurement", bal_sensor["state"])
                flow_entities = dashboard["views"][0]["sections"][0]["cards"][1]["entities"]
                self.assertEqual(flow_entities["grid"]["name"], "Grid Power")
                self.assertEqual(flow_entities["solar"]["name"], "PV Power")
                self.assertEqual(flow_entities["battery"]["name"], "Battery Power")
                home_cfg = flow_entities["home"]
                self.assertEqual(home_cfg["name"], "Load Power")
                self.assertEqual(home_cfg["entity"], f"sensor.{prefix}_load_power")
                self.assertTrue(home_cfg["override_state"])
                self.assertIn("Catatan Counter Energi", dash_text)
                self.assertIn("Catatan Debug `LOAD` Power", dash_text)

    def test_profile_topics_and_default_meter_gates(self):
        firmware = REPO_ROOT / "ihf6200" / "firmware" / "samoto_energy_monitor_ihf6200"
        example_cfg = (firmware / "energy_local.example.h").read_text()
        for channel in ("GRID", "PV"):
            self.assertIn(f"#define ENERGY_ENABLE_{channel} 0", example_cfg)
        self.assertIn("#define ENERGY_ENABLE_LOAD 1", example_cfg)
        self.assertIn("#define ENERGY_PV_SHUNT_AMPS 200", example_cfg)
        self.assertIn("#define ENERGY_AC_TRANSIENT_RETRIES 1", example_cfg)
        self.assertIn("#define ENERGY_GRID_CT_SCALE 1.0f", example_cfg)
        self.assertIn("#define ENERGY_LOAD_CT_SCALE 1.0f", example_cfg)
        for site in ("ihf6200", "ils6300"):
            site_fw = REPO_ROOT / site / "firmware" / f"samoto_energy_monitor_{site}"
            settings_txt = (site_fw / "energy_settings.hpp").read_text()
            proto_txt = (site_fw / "pzem_protocol.hpp").read_text()
            ino_txt = (site_fw / "energy_monitor_source.hpp").read_text()
            self.assertIn("#define ENERGY_ENABLE_LOAD 1", settings_txt)
            self.assertIn("#define ENERGY_GRID_RX 33", settings_txt)
            self.assertIn("#define ENERGY_GRID_TX 32", settings_txt)
            self.assertIn("#define ENERGY_LOAD_RX 17", settings_txt)
            self.assertIn("#define ENERGY_LOAD_TX 16", settings_txt)
            self.assertIn("#define ENERGY_PV_RX kDefaultPvRx", settings_txt)
            self.assertIn("#define ENERGY_PV_TX kDefaultPvTx", settings_txt)
            self.assertIn("#define ENERGY_PV_SHUNT_AMPS 200", settings_txt)
            self.assertIn("#define ENERGY_AC_TRANSIENT_RETRIES 1", settings_txt)
            self.assertIn("#define ENERGY_GRID_CT_SCALE 1.0f", settings_txt)
            self.assertIn("#define ENERGY_LOAD_CT_SCALE 1.0f", settings_txt)
            self.assertIn("shuntCodeRatedAmps", proto_txt)
            self.assertIn("shuntScaleFactor", proto_txt)
            self.assertIn("applyAcScale", proto_txt)
            self.assertIn("shuntCodeRatedAmps", ino_txt)
            self.assertIn("[BALANCE] grid=", ino_txt)
            self.assertIn('kSwVersion[] = "2.4.7"', ino_txt)
            self.assertIn("pvNoteFailure()", ino_txt)
            profile_txt = (site_fw / "profiles" / f"{site}.h").read_text()
            # Hasil uji live ILS6300 dipakai konsisten di kedua model: PV RX=18 / TX=19
            self.assertIn("kDefaultPvRx = 18", profile_txt)
            self.assertIn("kDefaultPvTx = 19", profile_txt)
        for site in ("ihf6200", "ils6300"):
            with self.subTest(site=site):
                profile = (firmware / "profiles" / f"{site}.h").read_text()
                package = load_yaml_file(REPO_ROOT / site / "homeassistant" / "packages" / f"samoto_energy_{site}.yaml")
                sensor = package["mqtt"]["sensor"][0]
                self.assertEqual(sensor["device"]["identifiers"], [f"samoto_energy_{site}"])
                self.assertIn(f'"{sensor["device"]["identifiers"][0]}"', profile)
                self.assertIn(f'"{sensor["device"]["name"]}"', profile)
                self.assertIn(f'"samoto_energy/{site}"', profile)
                self.assertIn(f'"samoto-energy-{site}"', profile)

    def test_obsolete_removed_and_no_shared_tree(self):
        for obsolete in (
            REPO_ROOT / "firmware",
            REPO_ROOT / "shared",
            REPO_ROOT / "docs" / "diagrams" / "samoto-four-uart-sc16is752.svg",
            REPO_ROOT / "docs" / "guides" / "GUIDE-UNO-R3-WIFI.md",
            REPO_ROOT / "docs" / "guides" / "GUIDE-A-DIY-PRINT.pdf",
        ):
            self.assertFalse(obsolete.exists(), f"Obsolete artifact should be removed: {obsolete}")

        for site in ("ihf6200", "ils6300"):
            for folder_prefix in ("shoto_samoto_bridge", "samoto_energy_monitor"):
                site_dir = REPO_ROOT / site / "firmware" / f"{folder_prefix}_{site}"
                self.assertTrue(site_dir.is_dir(), f"Missing firmware folder: {site_dir}")
                symlinks = [item for item in site_dir.rglob("*") if item.is_symlink()]
                self.assertEqual(symlinks, [], f"Symlinks must be real files in {site_dir}")

    def test_energy_firmware_cli_commands_and_nonblocking_loop(self):
        firmware = REPO_ROOT / "ihf6200" / "firmware" / "samoto_energy_monitor_ihf6200"
        ino = (firmware / "energy_monitor_source.hpp").read_text(encoding="utf-8")
        settings = (firmware / "energy_settings.hpp").read_text(encoding="utf-8")
        self.assertIn("#define ENERGY_PV_DE_PIN -1", settings)

        for cmd in (
            '"help"',
            '"status"',
            '"diag"',
            '"pins"',
            '"net"',
            '"mqtt"',
            '"mqtt republish"',
            '"poll"',
            '"loadpoll"',
            '"loaddbg"',
            '"raw"',
            '"autolog"',
            '"resetdiag"',
            '"reboot"',
            '"grid"',
            '"gridswap"',
            '"gridburst"',
            '"load"',
            '"loadswap"',
            '"loadburst"',
            '"pv"',
            '"scan"',
        ):
            self.assertIn(cmd, ino, f"Missing Serial CLI command handler: {cmd}")
        self.assertIn("POLL_LOAD_RX", ino)

        # Ensure loop() handles Serial CLI before network checks and does not early-return on disconnected Wi-Fi/MQTT.
        loop_match = re.search(r"void\s+loop\s*\(\s*\)\s*\{(.*?)\n\}", ino, re.DOTALL)
        self.assertIsNotNone(loop_match)
        loop_body = loop_match.group(1)
        self.assertIn("handleSerialCli();", loop_body)
        self.assertLess(loop_body.index("handleSerialCli();"), loop_body.index("runPollCycle();"))
        self.assertNotIn("return;", loop_body, "loop() must not early-return when Wi-Fi/MQTT is down")

    def test_energy_firmware_ota_support_across_models(self):
        for site in ("ihf6200", "ils6300"):
            with self.subTest(site=site):
                fw = REPO_ROOT / site / "firmware" / f"samoto_energy_monitor_{site}"
                src = (fw / "energy_monitor_source.hpp").read_text(encoding="utf-8")
                settings = (fw / "energy_settings.hpp").read_text(encoding="utf-8")
                example = (fw / "energy_local.example.h").read_text(encoding="utf-8")
                pio = (fw / "platformio.ini").read_text(encoding="utf-8")

                for token in ("ENERGY_ENABLE_OTA", "ENERGY_OTA_PORT", "ENERGY_OTA_PASSWORD"):
                    self.assertIn(token, settings)
                    self.assertIn(token, example)
                for token in ("#include <ArduinoOTA.h>", "ArduinoOTA.setHostname(kClientId);",
                              "ArduinoOTA.begin();", "ArduinoOTA.handle();"):
                    self.assertIn(token, src)
                self.assertIn(f"[env:energy_{site}_ota]", pio)
                self.assertIn("upload_protocol = espota", pio)
                self.assertIn(f"samoto-energy-{site}.local", pio)

    def test_energy_svg_diagrams_valid_xml_standardized_and_links_exist(self):
        for site, other in (("ihf6200", "ils6300"), ("ils6300", "ihf6200")):
            diagrams_dir = REPO_ROOT / site / "docs" / "diagrams"
            expected_svgs = (
                f"{site}-bridge.svg",
                f"{site}-energy-monitor.svg",
                f"{site}-pzem-004t-pln.svg",
                f"{site}-pzem-004t-load.svg",
                f"{site}-pzem-017-pv.svg",
                f"{site}-pzem-017-bench-xy-k485.svg",
            )
            for svg_name in expected_svgs:
                svg_path = diagrams_dir / svg_name
                with self.subTest(site=site, svg=svg_name):
                    self.assertTrue(svg_path.is_file(), f"Missing SVG diagram: {svg_path}")
                    raw = svg_path.read_text(encoding="utf-8")
                    ET.fromstring(raw)  # Validate well-formed XML
                    self.assertIn("#0f2740", raw, f"{svg_name} must use standardized bridge header #0f2740")
                    self.assertIn("#f4f7fb", raw, f"{svg_name} must use standardized bridge background #f4f7fb")
                    self.assertNotIn(other, raw.lower(), f"Cross-site reference '{other}' found in {svg_path}")
                    for href in re.findall(r'href="([^"]+)"', raw):
                        if not href.startswith("#"):
                            self.assertTrue((diagrams_dir / href).resolve().is_file(), f"Broken SVG link {href} in {svg_name}")

        shared_diagrams_dir = REPO_ROOT / "docs" / "diagrams"
        for svg_name in ("samoto-energy-pzem-004t-pln-dua-xy-k485.svg", "samoto-energy-pzem-004t-xy-k485.svg"):
            svg_path = shared_diagrams_dir / svg_name
            with self.subTest(svg=svg_name):
                self.assertTrue(svg_path.is_file(), f"Missing SVG diagram: {svg_path}")
                raw = svg_path.read_text(encoding="utf-8")
                ET.fromstring(raw)
                self.assertIn("#0f2740", raw, f"{svg_name} must use standardized bridge header #0f2740")
                self.assertIn("#f4f7fb", raw, f"{svg_name} must use standardized bridge background #f4f7fb")
                for href in re.findall(r'href="([^"]+)"', raw):
                    if not href.startswith("#"):
                        self.assertTrue((shared_diagrams_dir / href).resolve().is_file(), f"Broken SVG link {href} in {svg_name}")
