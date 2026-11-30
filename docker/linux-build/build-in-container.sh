#!/usr/bin/env bash
# Runs inside the published CrossDesk Linux build image.
# Replicates the build-linux job steps without using a GitHub Actions
# job container, so the runner can free disk space before pulling the image.
set -euo pipefail

: "${LEGAL_VERSION:?LEGAL_VERSION is required}"
: "${PACKAGE_SCRIPT:?PACKAGE_SCRIPT is required}"
EXPECTED_ARCH="${EXPECTED_ARCH:-amd64}"
XMAKE_MIN_VERSION="${XMAKE_MIN_VERSION:-3.1.1}"

git config --global --add safe.directory "$PWD" >/dev/null 2>&1 || true

# --- Ensure minimum Xmake version ----------------------------------------
current="$(xmake --version 2>&1 | sed -nE 's/.*xmake v([0-9]+\.[0-9]+\.[0-9]+)(\+.*|,.*|[[:space:]].*|$)/\1/p' | head -n 1)"
if [[ -z "${current}" ]] || ! dpkg --compare-versions "${current}" ge "${XMAKE_MIN_VERSION}"; then
  echo "Upgrading Xmake: found '${current:-none}', need >= ${XMAKE_MIN_VERSION}"
  arch="$(uname -m)"
  case "${arch}" in
    x86_64) asset="xmake-bundle-v${XMAKE_MIN_VERSION}.linux.x86_64" ;;
    *) echo "unsupported architecture for Xmake bundle: ${arch}" >&2; exit 1 ;;
  esac
  tmp="$(mktemp -d)"
  curl -fsSL --retry 3 -o "${tmp}/${asset}" \
    "https://github.com/xmake-io/xmake/releases/download/v${XMAKE_MIN_VERSION}/${asset}"
  echo "Downloaded Xmake bundle: $(stat -c%s "${tmp}/${asset}") bytes"
  chmod +x "${tmp}/${asset}"
  # Replace the xmake that PATH actually resolves to; the image may install
  # it outside /usr/local/bin, which is why installing there alone is not enough.
  existing="$(command -v xmake || true)"
  if [[ -n "${existing}" ]]; then
    echo "Replacing ${existing}"
    install -m 0755 "${tmp}/${asset}" "${existing}"
  fi
  install -m 0755 "${tmp}/${asset}" /usr/local/bin/xmake
  hash -r
  rm -rf "${tmp}"
fi
echo "xmake resolves to: $(command -v xmake)"
xmake --version

# --- Verify build image ---------------------------------------------------
EXPECTED_ARCH="${EXPECTED_ARCH}" bash docker/linux-build/verify-build-image.sh

# --- Ensure desktop build dependencies -----------------------------------
if ! pkg-config --exists dbus-1 fribidi libdrm fuse fuse3; then
  apt-get update
  apt-get install -y --no-install-recommends \
    libdbus-1-dev libfribidi-dev libdrm-dev libfuse-dev libfuse3-dev
  rm -rf /var/lib/apt/lists/*
fi
if [[ ! -f /opt/crossdesk-pipewire-sdk/include/pipewire-0.3/pipewire/pipewire.h ||
      ! -f /opt/crossdesk-pipewire-sdk/include/spa-0.2/spa/param/video/format-utils.h ]]; then
  install-crossdesk-pipewire-sdk
fi
pkg-config --exists dbus-1 fribidi libdrm fuse fuse3
test -f /opt/crossdesk-pipewire-sdk/include/pipewire-0.3/pipewire/pipewire.h
test -f /opt/crossdesk-pipewire-sdk/include/spa-0.2/spa/param/video/format-utils.h

# --- Build ----------------------------------------------------------------
export CUDA_PATH=/usr/local/cuda
export XMAKE_GLOBALDIR=/data
xmake f -v --CROSSDESK_VERSION="${LEGAL_VERSION}" --USE_CUDA=true --USE_WAYLAND=true \
  --cc=gcc-10 --cxx=g++-10 --root -y
xmake b -vy --root crossdesk

# --- Package --------------------------------------------------------------
apt-get update
apt-get install -y --no-install-recommends xvfb xfce4 dbus

chmod +x "${PACKAGE_SCRIPT}"
bash "${PACKAGE_SCRIPT}" "${LEGAL_VERSION}"

# --- Verify packages ------------------------------------------------------
apt-get update
for PACKAGE in crossdesk crossdesk-virtual-desktop-xfce; do
  apt-get install --simulate "${PWD}/${PACKAGE}-linux-${EXPECTED_ARCH}-${LEGAL_VERSION}.deb"
done

VERIFY_ROOT="${RUNNER_TEMP:-/tmp}/glibc-verify"
for PACKAGE in crossdesk crossdesk-virtual-desktop-xfce; do
  PACKAGE_FILE="${PWD}/${PACKAGE}-linux-${EXPECTED_ARCH}-${LEGAL_VERSION}.deb"
  VERIFY_DIR="${VERIFY_ROOT}/${PACKAGE}"
  rm -rf "${VERIFY_DIR}"
  install -d "${VERIFY_DIR}"
  dpkg-deb --extract "${PACKAGE_FILE}" "${VERIFY_DIR}"
  verify-crossdesk-glibc-baseline "${VERIFY_DIR}" 2.31
done

echo "Linux ${EXPECTED_ARCH} build complete: ${LEGAL_VERSION}"
