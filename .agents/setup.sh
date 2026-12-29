#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

ZEPHYR_VERSION="v4.3.1"
ZEPHYR_SDK_VERSION="0.17.4"
WEST_VERSION="1.5.0"
GRAPHIFYY_VERSION="0.9.137"

SDK_DIR="${HOME}/zephyr-sdk-${ZEPHYR_SDK_VERSION}"
ZEPHYR_WS="${HOME}/zephyrproject"
ZEPHYR_VENV="${HOME}/zephyr-venv"
ENV_FILE="${HOME}/.config/takt/env.sh"

TMP_DIR=""
cleanup() {
  if [ -n "${TMP_DIR}" ] && [ -d "${TMP_DIR}" ]; then
    rm -rf "${TMP_DIR}"
  fi
}
trap cleanup EXIT

# 1. Install Zephyr host build dependencies (and curl) if missing.
MISSING_PKGS=()
command -v curl >/dev/null 2>&1 || MISSING_PKGS+=(curl)
command -v ninja >/dev/null 2>&1 || MISSING_PKGS+=(ninja-build)
command -v dtc >/dev/null 2>&1 || MISSING_PKGS+=(device-tree-compiler)
command -v gperf >/dev/null 2>&1 || MISSING_PKGS+=(gperf)
command -v xz >/dev/null 2>&1 || MISSING_PKGS+=(xz-utils)
python3 -c "import venv" >/dev/null 2>&1 || MISSING_PKGS+=(python3-venv)

if [ "${#MISSING_PKGS[@]}" -gt 0 ]; then
  sudo DEBIAN_FRONTEND=noninteractive apt-get update -qq
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${MISSING_PKGS[@]}"
fi

# 2. Install minimal Zephyr SDK (arm-zephyr-eabi) with arch detection,
#    SHA-256 verification, and atomic extraction.
if [ ! -x "${SDK_DIR}/arm-zephyr-eabi/bin/arm-zephyr-eabi-gcc" ]; then
  OS="$(uname -s)"
  ARCH="$(uname -m)"
  if [ "${OS}" != "Linux" ]; then
    echo "ERROR: Unsupported OS '${OS}'. Expected Linux." >&2
    exit 1
  fi
  case "${ARCH}" in
    x86_64) SDK_ARCH="linux-x86_64" ;;
    aarch64|arm64) SDK_ARCH="linux-aarch64" ;;
    *)
      echo "ERROR: Unsupported architecture '${ARCH}'. Expected x86_64 or aarch64." >&2
      exit 1
      ;;
  esac

  TMP_DIR="$(mktemp -d)"
  TARBALL="zephyr-sdk-${ZEPHYR_SDK_VERSION}_${SDK_ARCH}_minimal.tar.xz"
  BASE_URL="https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${ZEPHYR_SDK_VERSION}"

  curl -fsSL --retry 3 -o "${TMP_DIR}/${TARBALL}" "${BASE_URL}/${TARBALL}"
  curl -fsSL --retry 3 -o "${TMP_DIR}/sha256.sum" "${BASE_URL}/sha256.sum"

  EXPECTED_LINE="$(grep -E "[[:space:]]${TARBALL}$" "${TMP_DIR}/sha256.sum" || true)"
  if [ -z "${EXPECTED_LINE}" ]; then
    echo "ERROR: Checksum entry for ${TARBALL} not found in sha256.sum." >&2
    exit 1
  fi
  (cd "${TMP_DIR}" && printf '%s\n' "${EXPECTED_LINE}" | sha256sum -c -)

  mkdir -p "${TMP_DIR}/extract"
  tar -xf "${TMP_DIR}/${TARBALL}" -C "${TMP_DIR}/extract"
  EXTRACTED_DIR="${TMP_DIR}/extract/zephyr-sdk-${ZEPHYR_SDK_VERSION}"
  if [ ! -d "${EXTRACTED_DIR}" ]; then
    echo "ERROR: Expected directory ${EXTRACTED_DIR} missing after extraction." >&2
    exit 1
  fi

  rm -rf "${SDK_DIR}"
  mv "${EXTRACTED_DIR}" "${SDK_DIR}"
  (cd "${SDK_DIR}" && ./setup.sh -t arm-zephyr-eabi -c)
else
  (cd "${SDK_DIR}" && ./setup.sh -c)
fi

# 3. Setup Zephyr workspace (Nordic minimal modules) and Python venv.
#    Each phase is gated on its completion condition so partial failures recover on re-run.
if [ ! -x "${ZEPHYR_VENV}/bin/python3" ]; then
  python3 -m venv "${ZEPHYR_VENV}"
fi

if [ ! -x "${ZEPHYR_VENV}/bin/west" ]; then
  "${ZEPHYR_VENV}/bin/pip" install --upgrade pip "west==${WEST_VERSION}"
fi

if [ ! -d "${ZEPHYR_WS}/.west" ]; then
  "${ZEPHYR_VENV}/bin/west" init \
    -m https://github.com/zephyrproject-rtos/zephyr \
    --mr "${ZEPHYR_VERSION}" \
    "${ZEPHYR_WS}"
fi

WEST_UPDATE_STAMP="${ZEPHYR_WS}/.takt-west-update-${ZEPHYR_VERSION}"
if [ ! -f "${WEST_UPDATE_STAMP}" ]; then
  (
    cd "${ZEPHYR_WS}"
    "${ZEPHYR_VENV}/bin/west" config manifest.project-filter -- "-.*,+cmsis,+cmsis_6,+hal_nordic"
    "${ZEPHYR_VENV}/bin/west" update --narrow -o=--depth=1
  )
  touch "${WEST_UPDATE_STAMP}"
fi

ZEPHYR_REQS_STAMP="${ZEPHYR_VENV}/.takt-zephyr-reqs-${ZEPHYR_VERSION}"
if [ ! -f "${ZEPHYR_REQS_STAMP}" ]; then
  "${ZEPHYR_VENV}/bin/pip" install -r "${ZEPHYR_WS}/zephyr/scripts/requirements-base.txt"
  touch "${ZEPHYR_REQS_STAMP}"
fi

(
  cd "${ZEPHYR_WS}"
  "${ZEPHYR_VENV}/bin/west" zephyr-export
)

# 4. Install pinned Graphify CLI (graphifyy) if missing.
if ! command -v graphify >/dev/null 2>&1 && [ ! -x "${HOME}/.local/bin/graphify" ]; then
  if command -v uv >/dev/null 2>&1; then
    uv tool install "graphifyy==${GRAPHIFYY_VERSION}"
  elif command -v pipx >/dev/null 2>&1; then
    pipx install "graphifyy==${GRAPHIFYY_VERSION}"
  else
    python3 -m venv "${HOME}/.local/share/graphify-venv"
    "${HOME}/.local/share/graphify-venv/bin/pip" install --upgrade pip "graphifyy==${GRAPHIFYY_VERSION}"
    mkdir -p "${HOME}/.local/bin"
    ln -sfn "${HOME}/.local/share/graphify-venv/bin/graphify" "${HOME}/.local/bin/graphify"
  fi
fi

# 5. Write exports to a dedicated env file and source it from the top of ~/.bashrc
#    (before any interactive-only guard) without modifying existing bashrc logic.
mkdir -p "$(dirname "${ENV_FILE}")"
cat > "${ENV_FILE}" <<EOF
# Managed by takt/.agents/setup.sh — safe to overwrite on version bumps.
export ZEPHYR_SDK_INSTALL_DIR="\${HOME}/zephyr-sdk-${ZEPHYR_SDK_VERSION}"
export ZEPHYR_TOOLCHAIN_VARIANT="zephyr"
export ZEPHYR_BASE="\${HOME}/zephyrproject/zephyr"
export PATH="\${HOME}/zephyr-sdk-${ZEPHYR_SDK_VERSION}/arm-zephyr-eabi/bin:\${HOME}/zephyr-venv/bin:\${HOME}/.local/bin:\${PATH}"
EOF

MARKER_BEGIN="# >>> takt env >>>"
MARKER_END="# <<< takt env <<<"
touch "${HOME}/.bashrc"
if ! grep -qxF "${MARKER_BEGIN}" "${HOME}/.bashrc"; then
  BASHRC_TMP="$(mktemp)"
  {
    printf '%s\n' "${MARKER_BEGIN}"
    printf '[ -f "${HOME}/.config/takt/env.sh" ] && source "${HOME}/.config/takt/env.sh"\n'
    printf '%s\n' "${MARKER_END}"
    printf '\n'
    cat "${HOME}/.bashrc"
  } > "${BASHRC_TMP}"
  cat "${BASHRC_TMP}" > "${HOME}/.bashrc"
  rm -f "${BASHRC_TMP}"
fi

# 6. Build deterministic code-only AST knowledge graph if missing.
GRAPHIFY_BIN="$(command -v graphify || echo "${HOME}/.local/bin/graphify")"
if [ -x "${GRAPHIFY_BIN}" ] && [ ! -f "${REPO_ROOT}/graphify-out/graph.json" ]; then
  "${GRAPHIFY_BIN}" extract "${REPO_ROOT}" --code-only --no-gitignore
  "${GRAPHIFY_BIN}" cluster-only "${REPO_ROOT}" --no-label
  "${GRAPHIFY_BIN}" export html --graph "${REPO_ROOT}/graphify-out/graph.json"
fi

echo "takt environment setup complete."
