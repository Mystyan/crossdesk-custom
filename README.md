<div align="center">
  <img src="docs/images/crossdesk-banner.svg" width="420" alt="CrossDesk logo with the icon on the left and a two-tone wordmark on the right" />
  <p>CrossDesk Custom: a self-hosted fork of CrossDesk with sponsor content and the official public service removed. The default server is <code>crossdesk.mystyan.com:19090</code>.</p>
  <p><a href="https://github.com/Mystyan/crossdesk-custom/releases">Download</a> · <a href="#build">Build guide</a> · <a href="#update">Updates and signing</a> · <a href="#self-hosting">Self-hosting</a> · <a href="README_ZH.md">中文</a> · <a href="README_RU.md">Русский</a> · <a href="README_JA.md">日本語</a></p>
</div>

<div align="center">

[![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux%20%7C%20iOS%20%7C%20Android%20%7C%20HarmonyOS-blue?style=flat)](#download)

[![Clients](https://img.shields.io/badge/client-Desktop%20%7C%20Mobile%20%7C%20CLI-2ea44f?style=flat)](#download)

[![Release](https://img.shields.io/github/v/release/Mystyan/crossdesk-custom?style=flat)](https://github.com/Mystyan/crossdesk-custom/releases)
[![Build](https://img.shields.io/github/actions/workflow/status/Mystyan/crossdesk-custom/build.yml?style=flat&label=build)](https://github.com/Mystyan/crossdesk-custom/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/license-GPL--3.0-blue?style=flat)](LICENSE)
[![Stars](https://img.shields.io/github/stars/Mystyan/crossdesk-custom?style=flat&label=stars)](https://github.com/Mystyan/crossdesk-custom/stargazers)

</div>



## Overview

CrossDesk Custom is a self-hosted fork of [CrossDesk](https://github.com/kunkundi/crossdesk) based on upstream v1.7.8, with Windows, macOS, Linux, Android, iOS and HarmonyOS clients. It is built on [MiniRTC](https://github.com/kunkundi/minirtc) and keeps only the self-hosted connection mode.

[Features](#features) · [Customization and updates](#update) · [Download and platforms](#download) · [Build guide](#build) · [Quick start](#quick-start) · [Terminal CLI](#cli) · [Agent / MCP](#mcp) · [Direct IP](#lan-direct) · [Trusted devices](#trusted-devices) · [Preview](#preview) · [User guide](docs/USER_GUIDE_EN.md) · [Self-hosting](#self-hosting) · [Documentation and feedback](#development)

<a id="update"></a>

## Customization and updates

This repository publishes self-hosted builds only and never connects to the official public service:

- Sponsor, advertising and promotion entries are removed.
- Official/public identity and connection logic is removed; only self-hosted identities remain. The default server is prefilled as `crossdesk.mystyan.com:19090`.
- The desktop client checks `version.json` from the latest release of this repository at startup and every 6 hours, downloads the installer, verifies its SHA-256, then launches the system installer.
- Android, iOS and HarmonyOS show the new version and open the release download page; those systems do not allow in-app self-installation.
- [publish-build.yml](https://github.com/Mystyan/crossdesk-custom/blob/main/.github/workflows/publish-build.yml) assembles standardized assets, `SHA256SUMS` and `version.json` for every release.
- The default branch is `main`; the manifest URL is `https://github.com/Mystyan/crossdesk-custom/releases/latest/download/version.json`.

See [signing](#signing) for signing status and limitations.

<a id="features"></a>

## Features

- **Cross-platform access:** control Windows, macOS, and Linux desktops from computers, browsers, or native iOS / Android clients. HarmonyOS PC and mobile clients are in development.
- **Direct IP over LAN:** connect to a desktop from Android, iOS, HarmonyOS, or another desktop using an IP address, port, and six-character password without a cloud signaling service. You can change the port, remember passwords, and view recent devices separately by mode.
- **Terminal controller:** view and control remote desktops by device ID, with ANSI / Kitty / Sixel rendering, zoom and pan, persistent local command mode, a Pi extension, and a build independent of the desktop GUI.
- **DeskHub:** live multi-device previews, groups, enlarged control, group input, and batch file distribution.
- **Video and audio:** The default desktop setting prefers H.265 when both peers support it and falls back to H.264. You can also select AV1. Compatible Windows and CUDA-enabled Linux x86-64 systems can encode and decode AV1 in hardware. Supported Macs can decode it in hardware. Native mobile clients with hardware HEVC decoding can receive H.265. Web controllers can receive H.265 or AV1 when the browser supports the host’s selected codec, with H.264 as the fallback. Session controls include remote audio, quality, capture rates up to 144 FPS on supported hosts, and remote display resolution.
- **Everyday controls:** monitor switching, keyboard and mouse input, shortcuts, and text clipboard. A dual-pane file browser supports directory navigation, bidirectional file and folder transfers, drag and drop, and transfer management.
- **Agent / MCP:** authorize an Agent through a local MCP service to observe and operate remote computers, with live monitoring, manual takeover, multiple sessions, clipboard, and file tools. Install the package for your local platform.
- **Trusted devices:** optionally restrict desktop access to trusted device identities in addition to the connection password. Copy and paste pairing information to approve devices before they connect.
- **Deployment:** direct P2P connections, TURN relay, SRTP media encryption, self-hosting, Windows access before sign-in, and Linux headless operation.

<a id="download"></a>

## Download and platform support

Download the package matching your OS and CPU architecture from [GitHub Releases](https://github.com/Mystyan/crossdesk-custom/releases). This custom repository does not ship a web client; deploy the upstream web client against the same self-hosted service if you need browser access.

| Platform | Support and installation |
| --- | --- |
| Windows | **Control + host**. Windows 10+, x64; `.exe` installer and portable package, signed with a fixed self-signed certificate |
| macOS | **Control + host**. macOS 14.0+; x64 / arm64 `.pkg` for Intel / Apple Silicon, ad-hoc signed and not notarized |
| Linux | **Control + host**. Ubuntu 20.04+, glibc 2.31 baseline; amd64 `.deb` |
| iOS / iPadOS | **Control only**. Unsigned zip that must be signed with Xcode; the App Store build is not provided |
| Android | **Control only**. Android 8.0+, arm64; APK signed with the fixed project key |
| HarmonyOS PC (development) | **Control + host**. API 26, arm64; build and sign a HAP with DevEco; physical-device validation is ongoing |
| HarmonyOS phones / tablets (development) | **Control only**. API 20+, arm64; build and sign a HAP with DevEco; physical-device validation is ongoing |
| Terminal CLI (development) | **Control only**. macOS / Linux (x64, arm64) and Windows (x64); install npm tarballs from the release or build from source |
| MCP (development) | **Control only**. Operate and watch a remote computer in Codex or DSH; install the tarballs from the release. See [installation and usage](apps/mcp/README.md) (Chinese) |

Choose the package for your operating system and processor. Some development features may not be available in released packages; check the release notes for your download.

- **Linux:** use `CrossDesk-v<version>-linux-x64.deb` for an existing desktop, or `CrossDesk-v<version>-linux-x64-virtual-desktop.deb` for a server needing a separate Xfce desktop. Choose one. See [installation details](docs/USER_GUIDE_EN.md#installation) and [headless operation](docs/HEADLESS_EN.md).
- **macOS:** grant Screen Recording and Accessibility when prompted on first launch. These enable desktop capture and remote keyboard/mouse input. The package is ad-hoc signed and not notarized, so Gatekeeper may require opening it from the context menu. See [permissions](docs/USER_GUIDE_EN.md#installation).
- **iOS / HarmonyOS:** the iOS zip in the release is unsigned and requires Xcode signing; see the [iOS build guide](apps/ios/README.md). HarmonyOS requires a signed DevEco build; see the [HarmonyOS guide](apps/harmony/README.md) (Chinese).

<a id="build"></a>

## Build guide

The desktop client is built with Xmake. Install Git, Xmake 3.1.1 or newer, and the platform toolchain, then clone this repository with submodules:

```bash
git clone --recurse-submodules https://github.com/Mystyan/crossdesk-custom.git
cd crossdesk-custom
```

The default branch is `main`. Signing material, release automation and the fixed build keys are documented in [.github/signing/README.md](.github/signing/README.md).

- **Desktop:** follow the [Windows](docs/BUILD_EN.md#windows), [macOS](docs/BUILD_EN.md#macos), or [Linux](docs/BUILD_EN.md#linux) steps to configure, build, and run. See the [full build guide](docs/BUILD_EN.md) for packaging, signing, and CI configuration.
- **Mobile and HarmonyOS:** [iOS / iPadOS](apps/ios/README.md), [Android](apps/android/README.md), [HarmonyOS phones / tablets](apps/harmony/README.md), and [HarmonyOS PC](apps/harmony/desktop-port/README.md) (Chinese).
- **Terminal and integrations:** [CLI build and usage](apps/cli/README.md) and [MCP build and integration](apps/mcp/DEVELOPMENT.md) (Chinese).

<a id="quick-start"></a>

## Quick start

### Connect by device ID

1. **Prepare the host.** Install and run CrossDesk on the computer to control, select ID mode, and wait for the server-connected status, then find its ID and password under **Local Desktop**.
2. **Connect.** On another computer, enter the host's 9-digit ID and click **Connect**. Native mobile clients can also connect.
3. **Verify the password.** Enter the host's current connection password and wait for the desktop to appear. On desktop, select **Remember password** to reconnect later from **Recent Connections**.

This custom build uses `crossdesk.mystyan.com:19090` by default, so no server setup is needed after installation. To use another self-hosted service, change it under **Settings → General → Self-Hosted Config**. For self-hosting, connect both ends to the same service and update the server before upgrading clients. See the [user guide](docs/USER_GUIDE_EN.md#quick-start) for connection steps and the [FAQ](docs/FAQ.md#english) for connection, video, and input problems.

<a id="lan-direct"></a>

### Connect directly over LAN

On a phone or tablet, paste the address shown by the host into **Device ID, IP or hostname** on the home screen and enter the host’s **Direct IP password**. For a desktop controller, follow these steps.

1. **Switch modes.** Open the desktop client on both computers. Click the top-left mode button to select **Direct IP mode**. If the button is hidden, select **Enable direct IP** under **Settings → General → Network** and save.
2. **Enter the address.** On the controller, enter the host's displayed `IP:port`, for example `192.168.1.20:52888` or `[2001:db8::20]:52888`, and click **Connect**. Omitting the port uses **52888**; use the actual port shown on the host.
3. **Enter the password.** Use the host's **six-character ASCII letter/digit password** shown in Direct IP mode. You can select **Remember password**. Switching modes also switches the recent device list.

The controller and host must be mutually reachable over a LAN or VPN. Internet access may be available or absent; direct sessions do not depend on a cloud signaling service. The main window lets you select the local IP, edit its port, and change the password. **Listen on all IP interfaces** is enabled by default for IPv4, IPv6, VPN, and other local interfaces on a shared port; change it under **Settings → General → Network**. Disabling **Enable direct IP** stops listeners, disconnects direct IP sessions, and hides the mode button. See the [direct IP guide](docs/USER_GUIDE_EN.md#lan-direct).

<a id="trusted-devices"></a>

### Allow only trusted devices (optional)

The desktop trusted-device restriction is **off by default** and applies to both ID and direct IP connections. When enabled, the controller must pass the existing password verification and prove possession of a pairing private key recognized by the host. Knowing the ID and password alone does not satisfy this restriction.

1. **Copy pairing information on the controller.** Open **Settings → General → Privacy → Manage trusted devices**. Under **This device’s pairing info**, click **Copy pairing info**.
2. **Add the controller on the host.** Open the same management dialog, paste the information into **Add a trusted device**, and click **Add**. It is saved immediately, with no second confirmation or prior remote connection required.
3. **Enable the restriction on the host.** Return to settings, select **Only allow trusted devices**, and save. Connect by ID or IP and verify the password as usual.

Pairing information contains only the public key, device name, and ID, with no private key or password. Exchange it through a trusted channel. After adding a device, use **View fingerprint** to compare it with the controller. You can also add the local device; the same public key is not added twice. Trust is one-way: to control each other, add the other device on both computers.

Adding or removing a device takes effect immediately. With the restriction enabled, **Remove trust** disconnects that device’s sessions, and an empty list rejects all controllers. The dialog also lets you add connected controllers that have completed identity verification.

**Compatibility:** Use a recent desktop, iOS, Android, or HarmonyOS mobile client with pairing support. On a phone or tablet, copy the pairing information under **Settings → This device’s pairing info** and add it on the host computer. Older clients, the current terminal CLI and MCP cannot connect to a host with this restriction enabled.

Before reinstalling, clearing application data, or moving to another computer, see [identity backup and migration](docs/CONNECTIONS.md#backup) (Chinese). An ID and password alone cannot restore a bound desktop identity; a changed identity must be paired again.

<a id="preview"></a>

## Preview

### Desktop client

Local credentials, remote connections, and recent devices share the main window. The top-left controls switch connection modes and open DeskHub.

<p align="center">
  <img src="docs/images/desktop-main-en.png" width="800" alt="CrossDesk ID mode with the mode switch, local ID, remote connection controls, and recent devices" />
</p>

### Direct IP mode

Select the local IP, edit its port and password, and connect using the other desktop's address. Recent LAN devices have their own list below.

<p align="center">
  <img src="docs/images/desktop-lan-en.png" width="800" alt="CrossDesk Direct IP mode with local IP and port editing, a six-character password, remote address input, and recent LAN devices" />
</p>

<a id="deskhub"></a>

### DeskHub

Choose **Add → Add by device ID** or **Add → Add by IP** to build a wall of devices. For a LAN host, enter its address and direct IP password. View devices by group, click a preview to enlarge it, and take control when needed. Batch actions include connecting, muting, and sending files.

<p align="center">
  <img src="docs/images/desktop-deskhub-en.png" width="960" alt="DeskHub with six remote desktops and its management toolbar" />
</p>

Group control sends input to all connected devices; closing DeskHub disconnects all remote connections. See the [DeskHub user guide](docs/USER_GUIDE_EN.md#deskhub) for exact scopes and controls.

### Dual-pane file transfers

Open file transfer from the session toolbar to browse local and remote directories side by side. Send selected files or folders, or drag them between panes; the task list shows progress and lets you cancel unfinished transfers. Remote directory browsing requires a compatible host.

<p align="center">
  <img src="docs/images/desktop-files-en.png" width="960" alt="Dual-pane file transfer with local and remote paths, file lists, send controls, and a transfer task" />
</p>

<a id="session"></a>
<a id="settings"></a>

## Session controls and settings

Remote sessions support monitor switching, video quality and frame-rate controls, audio, text clipboard synchronization, and bidirectional file transfers. The toolbar also provides network statistics and privacy screen controls. Desktop settings configure direct IP availability, trusted-device restrictions, codecs, relay, self-hosting, video pausing when minimized, and the DeskHub video budget.

For Windows, macOS, and Linux X11 hosts, **Video settings → Resolution** selects a mode supported by the current remote display without reconnecting. Desktop and native mobile controllers remember confirmed choices and reapply them on reconnection when still supported. When the last controller disconnects, the host restores the display mode used before the first change in that connection period. Linux requires X11 capture and RandR; Wayland / XWayland resolution changes are not currently supported.

<p align="center">
  <img src="docs/images/desktop-stream-video-settings-en.png" width="960" alt="Session video settings: quality, frame rate, remote display resolution, and video preference" />
</p>

- [Session controls](docs/USER_GUIDE_EN.md#session): toolbar, text clipboard, received files, and privacy screens.
- [Client settings and updates](docs/USER_GUIDE_EN.md#settings): general options, DeskHub video settings, and version checks.
- [DeskHub guide](docs/deskhub.md) (Chinese): organize devices, use group control, distribute files, and reduce bandwidth use.

<a id="cli"></a>

## Terminal client CLI

`crossdesk-cli` connects to a host by its 9-digit device ID and starts in read-only, silent mode. Standard terminals use ANSI character rendering; terminals supporting the Kitty or Sixel graphics protocol can display pixel graphics. The CLI supports monitor selection, quality settings, detail zoom, panning, and optional keyboard/mouse control. It builds independently of the desktop GUI. The host still needs CrossDesk and a capturable graphical session, and the signaling service must support temporary `cli` identities.

### Display preview

<table>
  <tr>
    <th width="50%">ANSI character rendering</th>
    <th width="50%">Kitty pixel graphics</th>
  </tr>
  <tr>
    <td><img src="docs/images/cli-ansi-overview.png" width="480" alt="CrossDesk CLI ANSI quadrant overview, with read-only mode and connection status at the top and shortcuts at the bottom" /></td>
    <td><img src="docs/images/cli-kitty-overview.png" width="480" alt="CrossDesk CLI Kitty protocol overview of the same remote desktop, rendered as pixels with the status bar and shortcuts" /></td>
  </tr>
  <tr>
    <td>Colored characters show the desktop in standard terminals; use <code>+/-</code> or the wheel to zoom at the mouse position.</td>
    <td>Pixel graphics display the desktop in terminals supporting the Kitty graphics protocol, such as Ghostty.</td>
  </tr>
</table>

ANSI displays characters; Kitty displays pixels. Appearance depends on terminal support, font, and window size.

<a id="cli-npm"></a>

### Install from the release

The terminal CLI is published as npm tarballs in this repository's releases. Install **Node.js 22 or later** and npm, download the entry package and the platform package for the same version, then run:

```sh
npm install -g ./CrossDesk-CLI-v0.2.0-base.tgz ./CrossDesk-CLI-v0.2.0-<platform>.tgz
crossdesk-cli doctor --json
crossdesk-cli 123456789
```

Platform packages: `linux-x64`, `linux-arm64`, `macos-x64`, `macos-arm64`, `windows-x64`. Replace `123456789` with the host's 9-digit device ID and enter its password at the hidden prompt. Connections start in read-only, silent mode; `doctor` checks the local environment without connecting.

This custom repository does not publish CLI or MCP packages to the upstream npm registry; use the release attachments. See the [CLI guide](apps/cli/README.md) (Chinese) for runtime requirements and troubleshooting.

### Everyday controls

Connections start read-only and silent. Press `c` in read-only mode to enable keyboard and mouse input, `+/-` or the wheel to zoom, and `f` to restore the full desktop. **To quit while controlling the host, press `Ctrl+]`, then `q`**; ordinary keys otherwise go to the remote computer.

```sh
# Character graphics in a standard terminal
crossdesk-cli 123456789 --renderer ansi

# Pixel graphics in a terminal supporting the Kitty graphics protocol
crossdesk-cli 123456789 --renderer kitty
```

The CLI connects by device ID. Direct IP, audio playback, file transfer, clipboard synchronization, and hosts with trusted-device restrictions are not currently supported. The host needs CrossDesk and an available desktop session. Self-hosted servers must support CLI connections.

[Complete CLI guide](apps/cli/README.md) · [Options, Pi extension, and source builds](apps/cli/docs/terminal-client.md) · [Installation troubleshooting](apps/cli/docs/npm-distribution.md) (Chinese)

<a id="mcp"></a>

## Agents and MCP

[CrossDesk MCP](apps/mcp/README.md) lets you request remote tasks in a Codex or DeepSeek Harness chat and watch the remote screen on the right. Run CrossDesk on the remote computer, follow the installation guide for your local app below, then choose and authorize the device in the panel.

<p align="center">
  <img src="docs/images/mcp-minesweeper.gif" width="784" alt="Codex uses CrossDesk MCP to connect to a remote Mac mini and win a game of Intermediate Minesweeper in its browser" />
</p>

| Host | Installation and configuration | Remote video |
| --- | --- | --- |
| Codex desktop | [Codex setup](apps/mcp/README.md#install-codex) (Chinese): register the MCP server; no extra plugin | The Agent opens the built-in browser on the right |
| DeepSeek Harness desktop (DSH) | [DSH setup](apps/mcp/README.md#install-dsh) (Chinese): install one platform plugin package; MCP registration is automatic | The plugin opens the current chat's browser sidebar automatically |

1. [Download the platform package for your local computer](apps/mcp/README.md#install-package), then follow the guide for your app above.
2. Ask the Agent to open CrossDesk. Choose a device and enter its password in the local monitoring panel, then grant view-only or control access. Saving a password and allowing future automatic connections are separate choices.
3. The Agent uses screenshots, keyboard and mouse actions, and structured desktop tools. You can watch live, pause the Agent, take over manually, or disconnect.

The service supports up to 8 concurrent device sessions, multi-display observation, remote text clipboard, file browsing and transfers, audio, system locking, and unlocking with a password entered locally. Window and accessibility actions depend on the remote platform and permissions; some tools require an updated host. Browser, terminal, and MCP Apps panels have different host requirements. See the [MCP guide](apps/mcp/README.md) (Chinese) for configuration and compatibility.

<a id="mobile"></a>

## Mobile and HarmonyOS

On iOS, Android and HarmonyOS phones and tablets, open the floating session menu to use **Native touch** with a compatible host. Pinching then zooms inside a remote app that supports the gesture. **Game mode** provides a configurable stick and action buttons. See [mobile input modes and host requirements](docs/USER_GUIDE_EN.md#mobile-input).

<a id="ios"></a>

### iOS / iPadOS

This custom build does not provide an App Store version. The iOS controller in the release is an unsigned zip that must be signed with Xcode. It supports touch and a virtual mouse, multiple monitors, remote audio, file transfers, and text clipboard. Tap **Clipboard** in the floating menu to send local text, up to 128 KiB per transfer. Video settings can change supported remote display resolutions and remember confirmed choices. iPhone and iPad cannot currently act as remote hosts; in-app update checks still point to the App Store.

[User guide](docs/USER_GUIDE_EN.md#ios) · [Build and signing](apps/ios/README.md)

<a id="android"></a>

### Android

The native controller supports touch, external keyboards and mice, monitor switching, file transfers, text clipboard, and video settings. The APK is signed with the fixed project key, so later custom versions install over it. Switching apps uses Picture in Picture when available, with a background notification as a fallback. Use the floating menu to toggle the computer’s privacy screen. Android phones and tablets cannot currently act as hosts.

[User guide](docs/USER_GUIDE_EN.md#android) · [Build from source](apps/android/README.md) (Chinese)

<a id="harmonyos"></a>

### HarmonyOS (development)

The PC client acts as both controller and host, sharing the desktop UI and DeskHub. Phones and tablets use a native ArkUI controller with touch, external input devices, monitors, text clipboard, and file transfers. PC screen capture and input control require system authorization. Physical-device and long-session validation are ongoing.

[Usage and limits](docs/USER_GUIDE_EN.md#harmonyos) · [Build and signing](apps/harmony/README.md) · [PC guide](apps/harmony/desktop-port/README.md) · [Mobile features](apps/harmony/MOBILE_PARITY.md) (platform guides in Chinese)

<a id="windows-service"></a>

## Unattended and headless access

- **Windows:** CrossDesk Service supports lock screens, sign-in, and secure desktops. Enabling **Auto Start** in an installed Release build uses the same device ID and password before and after sign-in. After sign-in, the client starts in the system tray, and the existing remote connection continues. Portable and Debug builds do not offer this switch. Without a monitor, the host attempts to prepare a virtual display and restore a previously recorded resolution. See the [Windows unattended guide](docs/USER_GUIDE_EN.md#windows-service) for capabilities, limits, and commands.
- On **macOS**, CrossDesk can automatically create a virtual display on a signed-in Mac with no monitor attached. This feature is built into CrossDesk and uses code adapted from [Snug 2.8.0](https://github.com/zephyr4123/snug/tree/v2.8.0).
- **Linux:** reuse an existing desktop or create an independent Xvfb / Xfce session. See [Linux headless operation](docs/HEADLESS_EN.md).

<a id="self-hosting"></a>

## Self-hosting

Host your own signaling and TURN services, then enable them under **Settings → General → Self-Hosted Config**. Both the controller and host must use the same service. This custom build defaults to `crossdesk.mystyan.com:19090`, keeps only self-hosted identities, and never connects to the official public service.

[Deployment guide](docs/SELF_HOSTING_EN.md) · [Client setup](docs/USER_GUIDE_EN.md#self-hosting) · [Server source](https://github.com/kunkundi/crossdesk-server)

<a id="development"></a>

## Documentation and feedback

- [Documentation index](docs/README.md) (Chinese): find help by task.
- [User guide](docs/USER_GUIDE_EN.md): installation, connections, session controls, settings, and unattended access.
- [FAQ](docs/FAQ.md#english): connection failures, blank video, permissions, and received files.
- [Connections and trusted devices](docs/CONNECTIONS.md) (Chinese): connection modes, pairing, and identity migration.
- [Client updates](docs/UPDATER.md) (Chinese): check, install, and recover from update failures.
- [Build from source](docs/BUILD_EN.md): dependencies, compilation, packaging, and signing.
- [Architecture and integration](docs/README.md#构建与集成) (Chinese): GUI and connection architecture, CLI / MCP interfaces, and platform support.
- [Versions and releases](docs/VERSIONING.md) (Chinese): component version synchronization, release numbering, and update manifests.

Open **Feedback & suggestions** from the desktop main menu to export diagnostic logs and [report an issue](https://github.com/Mystyan/crossdesk-custom/issues). Include both operating systems, client versions, connection mode, error message, and reproduction steps. Review logs and screenshots for private information before sharing. See [feedback and diagnostic logs](docs/USER_GUIDE_EN.md#feedback).

## Acknowledgements and license

This project is based on [CrossDesk](https://github.com/kunkundi/crossdesk) by JUNKUN DI and [MiniRTC](https://github.com/kunkundi/minirtc). Thanks to the upstream authors and community. Customized and maintained by [Mystyan](https://github.com/Mystyan).

Copyright (c) 2026 JUNKUN DI.

CrossDesk is licensed under [GPL-3.0-only](LICENSE). See the [Privacy Policy](PRIVACY.md#english).

<a id="signing"></a>

## Signing

- **Windows:** the installer and executables are signed with a fixed self-signed certificate. The release includes `CrossDesk-Custom-CodeSigning.cer`; import it into Trusted Root Certification Authorities / Trusted Publishers to remove the unknown-publisher prompt.
- **Android:** the release APK is signed with the fixed project key, so later custom versions install over it.
- **macOS:** the app is ad-hoc signed and the package is not notarized. Removing the Gatekeeper prompt requires an Apple Developer ID certificate and notarization.
- **iOS / HarmonyOS:** these require Apple or Huawei developer certificates, which cannot be generated by CI.
- **Security note:** signing material lives in the public `.github/signing/` directory. It keeps builds consistent and upgradeable but is not a security boundary. Move it to Actions Secrets before distributing to untrusted users. See [signing material](.github/signing/README.md).
