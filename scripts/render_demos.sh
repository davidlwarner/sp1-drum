#!/usr/bin/env bash
set -euo pipefail

# Render compact MP3 audio previews for the takt GitHub Pages site directly
# from the C11 offline DSP simulators (sp1_sim and sp1_dub_sim).

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-host"
OUT_DIR="${ROOT_DIR}/site/assets/audio"
TMP_DIR="$(mktemp -d)"

DURATION_MS="${DURATION_MS:-10000}"
FADE_IN_SEC="0.02"
FADE_OUT_SEC="0.20"
FADE_OUT_START="$(awk -v ms="${DURATION_MS}" -v fade="${FADE_OUT_SEC}" 'BEGIN { s = (ms / 1000.0) - fade; if (s < 0) s = 0; printf "%.2f", s }')"

cleanup() {
  rm -rf "${TMP_DIR}"
}
trap cleanup EXIT

if ! command -v ffmpeg >/dev/null 2>&1; then
  echo "Error: ffmpeg is required to encode MP3 previews (e.g. sudo apt-get install -y ffmpeg)." >&2
  exit 1
fi

mkdir -p "${OUT_DIR}"

echo "==> Building host C11 simulators (sp1_sim, sp1_dub_sim)..."
CC="${CC:-gcc}" CXX="${CXX:-g++}" cmake -S "${ROOT_DIR}/tests" -B "${BUILD_DIR}"
cmake --build "${BUILD_DIR}" --target sp1_sim sp1_dub_sim --parallel

echo "==> Rendering ${DURATION_MS} ms 48 kHz stereo WAV showcases..."
"${BUILD_DIR}/sp1_sim" \
  --wav "${TMP_DIR}/takt-drum-showcase.wav" \
  --duration-ms "${DURATION_MS}" \
  --bpm 124 \
  --swing 58 \
  --fx-showcase \
  --quiet

"${BUILD_DIR}/sp1_dub_sim" \
  --wav "${TMP_DIR}/takt-dub-berlin.wav" \
  --kit 0 \
  --duration-ms "${DURATION_MS}" \
  --quiet

"${BUILD_DIR}/sp1_dub_sim" \
  --wav "${TMP_DIR}/takt-dub-underwater.wav" \
  --kit 1 \
  --duration-ms "${DURATION_MS}" \
  --quiet

encode_mp3() {
  local in_wav="$1"
  local out_mp3="$2"
  ffmpeg -y -hide_banner -loglevel error \
    -i "${in_wav}" \
    -af "afade=t=in:st=0:d=${FADE_IN_SEC},afade=t=out:st=${FADE_OUT_START}:d=${FADE_OUT_SEC}" \
    -c:a libmp3lame -b:a 160k -ar 48000 -ac 2 \
    "${out_mp3}"
}

echo "==> Encoding compact 160 kbps MP3 previews into site/assets/audio/..."
encode_mp3 "${TMP_DIR}/takt-drum-showcase.wav" "${OUT_DIR}/takt-drum-showcase.mp3"
encode_mp3 "${TMP_DIR}/takt-dub-berlin.wav" "${OUT_DIR}/takt-dub-berlin.mp3"
encode_mp3 "${TMP_DIR}/takt-dub-underwater.wav" "${OUT_DIR}/takt-dub-underwater.mp3"

echo "==> Rendered audio previews:"
ls -lh "${OUT_DIR}"/*.mp3
