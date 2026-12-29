#!/usr/bin/env bash
set -euo pipefail

# Render compact MP3 audio previews for the takt GitHub Pages site directly
# from the C11 offline DSP simulators (sp1_sim and sp1_dub_sim).

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-host"
OUT_DIR="${ROOT_DIR}/site/assets/audio"
TMP_DIR="$(mktemp -d)"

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

echo "==> Rendering 48 kHz stereo WAV showcases..."
"${BUILD_DIR}/sp1_sim" \
  --wav "${TMP_DIR}/takt-drum-showcase.wav" \
  --duration-ms 10000 \
  --bpm 124 \
  --swing 58 \
  --fx-showcase \
  --quiet

"${BUILD_DIR}/sp1_dub_sim" \
  --wav "${TMP_DIR}/takt-dub-berlin.wav" \
  --kit 0 \
  --duration-ms 10000 \
  --quiet

"${BUILD_DIR}/sp1_dub_sim" \
  --wav "${TMP_DIR}/takt-dub-underwater.wav" \
  --kit 1 \
  --duration-ms 10000 \
  --quiet

encode_mp3() {
  local in_wav="$1"
  local out_mp3="$2"
  ffmpeg -y -hide_banner -loglevel error \
    -i "${in_wav}" \
    -af "afade=t=in:st=0:d=0.02,afade=t=out:st=9.80:d=0.20" \
    -c:a libmp3lame -b:a 160k -ar 48000 -ac 2 \
    "${out_mp3}"
}

echo "==> Encoding compact 160 kbps MP3 previews into site/assets/audio/..."
encode_mp3 "${TMP_DIR}/takt-drum-showcase.wav" "${OUT_DIR}/takt-drum-showcase.mp3"
encode_mp3 "${TMP_DIR}/takt-dub-berlin.wav" "${OUT_DIR}/takt-dub-berlin.mp3"
encode_mp3 "${TMP_DIR}/takt-dub-underwater.wav" "${OUT_DIR}/takt-dub-underwater.mp3"

echo "==> Rendered audio previews:"
ls -lh "${OUT_DIR}"/*.mp3
