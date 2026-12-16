#!/usr/bin/env bash
set -euo pipefail

# OTA compile & upload helper untuk macOS (tanpa bergantung pada mDNS Arduino IDE).
# Memakai arduino-cli bawaan Arduino IDE dan espota.py dari Arduino15 ESP32 core.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

FQBN="esp32:esp32:esp32:FlashMode=dio,FlashFreq=40"
OTA_PORT="3232"
OTA_AUTH="${OTA_AUTH:-}"
HOST_IP=""
COMPILE_FIRST=1
COMPILE_ONLY=0
CUSTOM_BIN=""

usage() {
  cat <<'EOF'
Pemakaian:
  ./tools/ota_upload_mac.sh <target> <ip_esp32> [opsi]

Target singkat (atau path folder sketch):
  energy-ils6300   ils6300/firmware/samoto_energy_monitor_ils6300
  energy-ihf6200   ihf6200/firmware/samoto_energy_monitor_ihf6200
  bridge-ils6300   ils6300/firmware/shoto_samoto_bridge_ils6300
  bridge-ihf6200   ihf6200/firmware/shoto_samoto_bridge_ihf6200

Opsi:
  -p, --port <port>       Port TCP ArduinoOTA (default: 3232)
  -a, --auth <password>   Password OTA (atau set env OTA_AUTH=...)
  -I, --host-ip <ip>      IP Mac pengirim jika ada >1 interface jaringan
      --fqbn <fqbn>       Board FQBN (default: esp32:esp32:esp32:FlashMode=dio,FlashFreq=40)
      --no-compile        Skip compile, langsung upload .bin dari cache/path
      --bin <file.bin>    Path .bin khusus (dipakai bersama --no-compile)
      --compile-only      Compile saja tanpa upload OTA (untuk uji build)
  -h, --help              Tampilkan bantuan ini

Contoh:
  ./tools/ota_upload_mac.sh energy-ils6300 192.168.0.91
  ./tools/ota_upload_mac.sh energy-ihf6200 192.168.0.92 -a rahasia
  ./tools/ota_upload_mac.sh bridge-ils6300 192.168.0.90 --compile-only
EOF
}

if [[ $# -lt 1 ]]; then
  usage
  exit 1
fi

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
  usage
  exit 0
fi

TARGET_ARG="$1"
shift

TARGET_IP=""
if [[ $# -ge 1 && "${1:-}" != -* ]]; then
  TARGET_IP="$1"
  shift
fi

while [[ $# -gt 0 ]]; do
  case "$1" in
    -p|--port)
      OTA_PORT="${2:-}"
      shift 2
      ;;
    -a|--auth)
      OTA_AUTH="${2:-}"
      shift 2
      ;;
    -I|--host-ip)
      HOST_IP="${2:-}"
      shift 2
      ;;
    --fqbn)
      FQBN="${2:-}"
      shift 2
      ;;
    --no-compile)
      COMPILE_FIRST=0
      shift
      ;;
    --bin)
      CUSTOM_BIN="${2:-}"
      shift 2
      ;;
    --compile-only)
      COMPILE_ONLY=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "[GAGAL] Opsi tidak dikenal: $1" >&2
      usage
      exit 1
      ;;
  esac
done

case "$TARGET_ARG" in
  energy-ils6300)
    SKETCH_DIR="${REPO_ROOT}/ils6300/firmware/samoto_energy_monitor_ils6300"
    ;;
  energy-ihf6200)
    SKETCH_DIR="${REPO_ROOT}/ihf6200/firmware/samoto_energy_monitor_ihf6200"
    ;;
  bridge-ils6300)
    SKETCH_DIR="${REPO_ROOT}/ils6300/firmware/shoto_samoto_bridge_ils6300"
    ;;
  bridge-ihf6200)
    SKETCH_DIR="${REPO_ROOT}/ihf6200/firmware/shoto_samoto_bridge_ihf6200"
    ;;
  *)
    if [[ -d "$TARGET_ARG" ]]; then
      SKETCH_DIR="$(cd "$TARGET_ARG" && pwd)"
    elif [[ -d "${REPO_ROOT}/${TARGET_ARG}" ]]; then
      SKETCH_DIR="$(cd "${REPO_ROOT}/${TARGET_ARG}" && pwd)"
    else
      echo "[GAGAL] Target/folder sketch tidak ditemukan: $TARGET_ARG" >&2
      exit 1
    fi
    ;;
esac

if [[ "$COMPILE_ONLY" -eq 0 && -z "$TARGET_IP" ]]; then
  echo "[GAGAL] IP ESP32 wajib diisi (kecuali --compile-only)." >&2
  usage
  exit 1
fi

SKETCH_NAME="$(basename "$SKETCH_DIR")"
BUILD_DIR="/tmp/ota_build_${SKETCH_NAME}"

find_arduino_cli() {
  local candidates=(
    "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
    "$HOME/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
  )
  for c in "${candidates[@]}"; do
    if [[ -x "$c" ]]; then
      echo "$c"
      return 0
    fi
  done
  if command -v arduino-cli >/dev/null 2>&1; then
    command -v arduino-cli
    return 0
  fi
  return 1
}

find_espota() {
  local esp32_dir="$HOME/Library/Arduino15/packages/esp32/hardware/esp32"
  if [[ ! -d "$esp32_dir" ]]; then
    return 1
  fi
  find "$esp32_dir" -name "espota.py" 2>/dev/null | sort | tail -n 1
}

echo "[INFO] Target : ${SKETCH_NAME} (${SKETCH_DIR})"
if [[ "$COMPILE_ONLY" -eq 0 ]]; then
  echo "[INFO] OTA    : ${TARGET_IP}:${OTA_PORT}"
  if ! ping -c 1 -W 1000 "$TARGET_IP" >/dev/null 2>&1; then
    echo "[GAGAL] ${TARGET_IP} tidak merespons ping. Cek Wi-Fi / catu ESP32." >&2
    exit 1
  fi
fi

BIN_FILE="$CUSTOM_BIN"
if [[ "$COMPILE_FIRST" -eq 1 ]]; then
  ACLI="$(find_arduino_cli || true)"
  if [[ -z "$ACLI" ]]; then
    echo "[GAGAL] arduino-cli tidak ditemukan. Pastikan Arduino IDE atau arduino-cli terpasang." >&2
    exit 1
  fi
  echo "[COMPILE] Memakai: ${ACLI}"
  echo "[COMPILE] Cache build: ${BUILD_DIR}"
  "$ACLI" compile -b "$FQBN" --build-path "$BUILD_DIR" "$SKETCH_DIR"
  BIN_FILE="${BUILD_DIR}/${SKETCH_NAME}.ino.bin"
elif [[ -z "$BIN_FILE" ]]; then
  BIN_FILE="${BUILD_DIR}/${SKETCH_NAME}.ino.bin"
fi

if [[ ! -f "$BIN_FILE" ]]; then
  echo "[GAGAL] File .bin tidak ditemukan: ${BIN_FILE}" >&2
  echo "        Jalankan tanpa --no-compile terlebih dahulu atau beri path via --bin." >&2
  exit 1
fi

BIN_BYTES="$(wc -c < "$BIN_FILE" | tr -d ' ')"
echo "[BIN] ${BIN_FILE} (${BIN_BYTES} bytes)"

if [[ "$COMPILE_ONLY" -eq 1 ]]; then
  echo "[OK] Compile-only selesai."
  exit 0
fi

ESPOTA="$(find_espota || true)"
if [[ -z "$ESPOTA" || ! -f "$ESPOTA" ]]; then
  echo "[GAGAL] espota.py tidak ditemukan di ~/Library/Arduino15/packages/esp32/." >&2
  exit 1
fi

OTA_ARGS=(-r -i "$TARGET_IP" -p "$OTA_PORT" -f "$BIN_FILE")
if [[ -n "$OTA_AUTH" ]]; then
  OTA_ARGS+=(-a "$OTA_AUTH")
fi
if [[ -n "$HOST_IP" ]]; then
  OTA_ARGS+=(-I "$HOST_IP")
fi

echo "[OTA] Mengunggah ke ${TARGET_IP}:${OTA_PORT}..."
python3 "$ESPOTA" "${OTA_ARGS[@]}"
echo "[SUKSES] OTA selesai & ESP32 rebooting."
