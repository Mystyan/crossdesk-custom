#!/usr/bin/env bash
# Runs inside the published CrossDesk Linux build image.
# Replicates the build-linux job steps without using a GitHub Actions
# job container, so the runner can free disk space before pulling the image.
set -euo pipefail
export XMAKE_ROOT=y

: "${LEGAL_VERSION:?LEGAL_VERSION is required}"
: "${PACKAGE_SCRIPT:?PACKAGE_SCRIPT is required}"
EXPECTED_ARCH="${EXPECTED_ARCH:-amd64}"
XMAKE_MIN_VERSION="${XMAKE_MIN_VERSION:-3.1.1}"

git config --global --add safe.directory "$PWD" >/dev/null 2>&1 || true

# The image's Ubuntu 20.04 archives (archive/security.ubuntu.com) are not
# reachable from GitHub-hosted Docker networks, so switch to a reachable mirror.
UBUNTU_MIRRORS=(
  "https://azure.archive.ubuntu.com/ubuntu"
  "https://mirrors.edge.kernel.org/ubuntu"
  "https://mirror.math.princeton.edu/pub/ubuntu"
)
UBUNTU_BASE=""
for mirror in "${UBUNTU_MIRRORS[@]}"; do
  if curl -fs --max-time 10 -o /dev/null -r 0-0 "${mirror}/dists/focal/Release"; then
    UBUNTU_BASE="${mirror}"
    break
  fi
done
if [[ -z "${UBUNTU_BASE}" ]]; then
  echo "No reachable Ubuntu mirror found" >&2
  exit 1
fi
echo "Using Ubuntu mirror: ${UBUNTU_BASE}"
for list in /etc/apt/sources.list /etc/apt/sources.list.d/*.list; do
  [[ -f "${list}" ]] || continue
  sed -i -E "s#https?://(archive|security|ports)\.ubuntu\.com/ubuntu#${UBUNTU_BASE}#g" "${list}"
done

# --- Ensure minimum Xmake version ----------------------------------------
current="$(XMAKE_ROOT=y xmake --version 2>&1 | sed -nE 's/.*xmake v([0-9]+\.[0-9]+\.[0-9]+)(\+.*|,.*|[[:space:]].*|$)/\1/p' | head -n 1)"
if [[ -z "${current}" ]] || ! dpkg --compare-versions "${current}" ge "${XMAKE_MIN_VERSION}"; then
  echo "Upgrading Xmake: found '${current:-none}', need >= ${XMAKE_MIN_VERSION}"
  # The prebuilt linux.x86_64 bundle now requires glibc 2.38, but this image is
  # Ubuntu 20.04 (glibc 2.31). The generic installer builds Xmake from source
  # with the image's own toolchain, so it stays compatible.
  tmp="$(mktemp -d)"
  installer="xmake-v${XMAKE_MIN_VERSION}.gz.run"
  curl -fsSL --retry 3 -o "${tmp}/${installer}" \
    "https://github.com/xmake-io/xmake/releases/download/v${XMAKE_MIN_VERSION}/${installer}"
  echo "Downloaded Xmake generic installer: $(stat -c%s "${tmp}/${installer}") bytes"
  sh "${tmp}/${installer}" --noexec --target "${tmp}/src" >/dev/null
  ( cd "${tmp}/src" && bash ./scripts/get.sh __local__ )
  rm -rf "${tmp}"
  hash -r
fi
echo "xmake resolves to: $(command -v xmake)"
XMAKE_ROOT=y xmake --version

# --- Verify build image ---------------------------------------------------
EXPECTED_ARCH="${EXPECTED_ARCH}" bash docker/linux-build/verify-build-image.sh

# --- Ensure desktop build dependencies -----------------------------------
if ! pkg-config --exists dbus-1 fribidi libdrm fuse fuse3 wayland-client libsystemd; then
  apt-get update
  apt-get install -y --no-install-recommends \
    libdbus-1-dev libfribidi-dev libdrm-dev libfuse-dev libfuse3-dev \
    libwayland-dev libxkbcommon-dev libsystemd-dev
  rm -rf /var/lib/apt/lists/*
fi
if [[ ! -f /opt/crossdesk-pipewire-sdk/include/pipewire-0.3/pipewire/pipewire.h ||
      ! -f /opt/crossdesk-pipewire-sdk/include/spa-0.2/spa/param/video/format-utils.h ]]; then
  install-crossdesk-pipewire-sdk
fi
pkg-config --exists dbus-1 fribidi libdrm fuse fuse3 wayland-client libsystemd
test -f /opt/crossdesk-pipewire-sdk/include/pipewire-0.3/pipewire/pipewire.h
test -f /opt/crossdesk-pipewire-sdk/include/spa-0.2/spa/param/video/format-utils.h

# --- Build ----------------------------------------------------------------
export CUDA_PATH=/usr/local/cuda
export XMAKE_GLOBALDIR=/data
echo "=== resources before build ==="
free -m || true
df -h / /data || true
xmake f -v --CROSSDESK_VERSION="${LEGAL_VERSION}" --USE_CUDA=true --USE_WAYLAND=true \
  --cc=gcc-10 --cxx=g++-10 --root -y
# Limit parallelism: the Slint UI translation units are memory hungry and
# oversubscribing the 16 GB runner caused it to be shut down mid-compile.
xmake b -j2 -vy --root crossdesk
echo "=== resources after build ==="
free -m || true
df -h / /data || true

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
