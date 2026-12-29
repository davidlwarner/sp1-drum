#!/usr/bin/env bash
set -euo pipefail

ZEPHYR_VERSION="v4.3.1"
ZEPHYR_SDK_VERSION="0.17.4"
SDK_DIR="${HOME}/zephyr-sdk-${ZEPHYR_SDK_VERSION}"
ZEPHYR_WS="${HOME}/zephyrproject"
ZEPHYR_VENV="${HOME}/zephyr-venv"

# Allow non-interactive shells (BASH_ENV=~/.bashrc) to pick up exported vars.
if [ -f "${HOME}/.bashrc" ]; then
  sed -i '/case \$- in/,/esac/d' "${HOME}/.bashrc" 2>/dev/null || true
fi

# 1. Install Zephyr host build dependencies if missing.
MISSING_PKGS=()
command -v ninja >/dev/null 2>&1 || MISSING_PKGS+=(ninja-build)
command -v dtc >/dev/null 2>&1 || MISSING_PKGS+=(device-tree-compiler)
command -v gperf >/dev/null 2>&1 || MISSING_PKGS+=(gperf)
command -v xz >/dev/null 2>&1 || MISSING_PKGS+=(xz-utils)
python3 -c "import venv" >/dev/null 2>&1 || MISSING_PKGS+=(python3-venv)

if [ "${#MISSING_PKGS[@]}" -gt 0 ]; then
  sudo DEBIAN_FRONTEND=noninteractive apt-get update -qq
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${MISSING_PKGS[@]}"
fi

# 2. Install minimal Zephyr SDK (arm-zephyr-eabi).
if [ ! -d "${SDK_DIR}" ]; then
  TARBALL="zephyr-sdk-${ZEPHYR_SDK_VERSION}_linux-x86_64_minimal.tar.xz"
  curl -fsSL --retry 3 -o "/tmp/${TARBALL}" \
    "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${ZEPHYR_SDK_VERSION}/${TARBALL}"
  tar -xf "/tmp/${TARBALL}" -C "${HOME}"
  rm -f "/tmp/${TARBALL}"
  (cd "${SDK_DIR}" && ./setup.sh -t arm-zephyr-eabi -c)
else
  (cd "${SDK_DIR}" && ./setup.sh -c)
fi

# 3. Setup Zephyr workspace (Nordic minimal modules) and Python venv.
if [ ! -d "${ZEPHYR_VENV}" ]; then
  python3 -m venv "${ZEPHYR_VENV}"
  "${ZEPHYR_VENV}/bin/pip" install --upgrade pip west
fi

if [ ! -d "${ZEPHYR_WS}/zephyr" ]; then
  "${ZEPHYR_VENV}/bin/west" init \
    -m https://github.com/zephyrproject-rtos/zephyr \
    --mr "${ZEPHYR_VERSION}" \
    "${ZEPHYR_WS}"
  (
    cd "${ZEPHYR_WS}"
    "${ZEPHYR_VENV}/bin/west" config manifest.project-filter -- "-.*,+cmsis,+cmsis_6,+hal_nordic"
    "${ZEPHYR_VENV}/bin/west" update --narrow -o=--depth=1
  )
  "${ZEPHYR_VENV}/bin/pip" install -r "${ZEPHYR_WS}/zephyr/scripts/requirements-base.txt"
fi

(
  cd "${ZEPHYR_WS}"
  "${ZEPHYR_VENV}/bin/west" zephyr-export
)

# 4. Install Graphify CLI (graphifyy) if missing.
if ! command -v graphify >/dev/null 2>&1 && [ ! -x "${HOME}/.local/bin/graphify" ]; then
  if command -v uv >/dev/null 2>&1; then
    uv tool install graphifyy
  elif command -v pipx >/dev/null 2>&1; then
    pipx install graphifyy
  else
    python3 -m venv "${HOME}/.local/share/graphify-venv"
    "${HOME}/.local/share/graphify-venv/bin/pip" install --upgrade pip graphifyy
    mkdir -p "${HOME}/.local/bin"
    ln -sfn "${HOME}/.local/share/graphify-venv/bin/graphify" "${HOME}/.local/bin/graphify"
  fi
fi

# 5. Persist environment variables idempotently in ~/.bashrc.
touch "${HOME}/.bashrc"
for line in \
  "export ZEPHYR_SDK_INSTALL_DIR=\"\$HOME/zephyr-sdk-${ZEPHYR_SDK_VERSION}\"" \
  'export ZEPHYR_TOOLCHAIN_VARIANT="zephyr"' \
  'export ZEPHYR_BASE="$HOME/zephyrproject/zephyr"' \
  "export PATH=\"\$HOME/zephyr-sdk-${ZEPHYR_SDK_VERSION}/arm-zephyr-eabi/bin:\$HOME/zephyr-venv/bin:\$HOME/.local/bin:\$PATH\""; do
  grep -qxF "${line}" "${HOME}/.bashrc" || echo "${line}" >> "${HOME}/.bashrc"
done

# 6. Build deterministic code-only AST knowledge graph if missing.
GRAPHIFY_BIN="$(command -v graphify || echo "${HOME}/.local/bin/graphify")"
if [ -x "${GRAPHIFY_BIN}" ] && [ ! -f "graphify-out/graph.json" ]; then
  "${GRAPHIFY_BIN}" extract . --code-only --no-gitignore
  "${GRAPHIFY_BIN}" cluster-only . --no-label
  "${GRAPHIFY_BIN}" export html --graph graphify-out/graph.json
fi

echo "takt environment setup complete."
