/*
 * @Author: DI JUNKUN
 * @Date: 2025-11-11
 * Copyright (c) 2025 by DI JUNKUN, All Rights Reserved.
 */

#include "version_checker.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "rd_log.h"
#ifndef __OHOS__
#include "updater/update_core.h"
#include "updater/update_platform.h"
#endif

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace crossdesk {

namespace {

// This fork publishes its manifest and assets from GitHub releases.
constexpr const char* kManifestOrigin = "https://github.com";
constexpr const char* kManifestPath =
    "/Mystyan/crossdesk-custom/releases/latest/download/version.json";
constexpr const char* kReleasePageUrl =
    "https://github.com/Mystyan/crossdesk-custom/releases/latest";
constexpr const char* kAssetPrefix =
    "https://github.com/Mystyan/crossdesk-custom/releases/download/";

void LogHttpError(const httplib::Result& result) {
  LOG_WARN("Failed to fetch version.json: error={}, message={}",
           static_cast<int>(result.error()), httplib::to_string(result.error()));
  // The 0.22 header used on Win32 has neither the version-number macro
  // nor the per-request OpenSSL diagnostics.
#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(CPPHTTPLIB_VERSION_NUM)
  LOG_WARN("version.json SSL error={}, OpenSSL error={}", result.ssl_error(),
           result.ssl_openssl_error());
#endif
}

#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(__linux__)
bool PathExists(const std::string& path) {
  if (path.empty()) {
    return false;
  }

  std::error_code ec;
  return std::filesystem::exists(path, ec);
}

std::string GetEnvPathIfExists(const char* key) {
  const char* value = std::getenv(key);
  if (!value) {
    return "";
  }

  const std::string path = value;
  return PathExists(path) ? path : "";
}

std::string FindFirstExistingPath(const std::vector<std::string>& candidates) {
  for (const auto& candidate : candidates) {
    if (PathExists(candidate)) {
      return candidate;
    }
  }
  return "";
}

void ConfigureLinuxCaCerts(httplib::Client* cli) {
  const std::string ca_file = [&]() {
    const std::string env_path = GetEnvPathIfExists("SSL_CERT_FILE");
    if (!env_path.empty()) {
      return env_path;
    }

    return FindFirstExistingPath({
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/cert.pem",
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    });
  }();

  const std::string ca_dir = [&]() {
    const std::string env_path = GetEnvPathIfExists("SSL_CERT_DIR");
    if (!env_path.empty()) {
      return env_path;
    }

    return FindFirstExistingPath({
        "/etc/ssl/certs",
        "/etc/pki/tls/certs",
        "/etc/openssl/certs",
    });
  }();

  if (ca_file.empty() && ca_dir.empty()) {
    LOG_WARN("No Linux CA bundle found for version.json request; relying on OpenSSL defaults");
    return;
  }

  cli->set_ca_cert_path(ca_file, ca_dir);
  LOG_DEBUG("Configured version.json TLS CA bundle: file={}, dir={}",
            ca_file.empty() ? "<none>" : ca_file,
            ca_dir.empty() ? "<none>" : ca_dir);
}
#endif

#if !defined(__OHOS__)
void FillDownloadInfo(const nlohmann::json& manifest,
                      const std::string& platform, VersionInfo* info) {
  if (!info || platform.empty()) {
    return;
  }
  try {
    const auto& download = manifest.at("downloads").at(platform);
    const auto url = download.value("url", std::string{});
    const auto filename = download.value("filename", std::string{});
    const auto sha256 = download.value("sha256", std::string{});
    const auto size = download.value("size", std::uint64_t{0});
    if (url.rfind(kAssetPrefix, 0) != 0 || filename.empty() ||
        url.size() < filename.size() ||
        url.compare(url.size() - filename.size(), filename.size(), filename) != 0) {
      LOG_WARN("version.json download entry for {} is not a repository asset",
               platform);
      return;
    }
    info->download_url = url;
    info->download_filename = filename;
    info->download_sha256 = sha256;
    info->download_size = size;
  } catch (const nlohmann::json::exception&) {
    LOG_WARN("version.json has no valid download entry for {}", platform);
  }
}
#endif

UpdateCheckResult ParseManifest(const std::string& body) {
  try {
    const auto manifest = nlohmann::json::parse(body);
    auto info = ParseVersionInfo(manifest);
    if (!info) {
      LOG_WARN("version.json does not contain a valid version");
      return UpdateCheckError::Failed;
    }
    info->download_url = kReleasePageUrl;
#ifndef __OHOS__
    const auto platform = updater::PlatformKey(
        updater::ExecutablePath(),
#if defined(CROSSDESK_PORTABLE)
        true
#else
        false
#endif
    );
    FillDownloadInfo(manifest, platform, &(*info));
#if !defined(CROSSDESK_PORTABLE)
    // Signed envelopes remain optional; this fork publishes assets only.
    info->update_envelope =
        updater::SignedDownload(manifest.dump(), platform);
#endif
#endif
    LOG_INFO("Fetched version.json: latest_version={}, releaseDate={}, patch={}",
             info->version, info->release_date, info->patch);
    return *info;
  } catch (const std::exception& e) {
    LOG_WARN("Failed to parse version.json: {}", e.what());
  }
  return UpdateCheckError::Failed;
}

}  // namespace

void ConfigureUpdateHttpClient(httplib::Client& client) {
#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(__linux__)
  ConfigureLinuxCaCerts(&client);
#elif defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(_WIN32)
  const auto bundle = updater::WindowsRootCaBundle();
  if (!bundle.empty()) {
    client.set_ca_cert_path(bundle);
  } else {
    LOG_WARN("No Windows root CA bundle for update requests");
  }
#else
  (void)client;
#endif
}

UpdateCheckResult CheckUpdateViaProxy(const HttpProxyRoute& proxy) {
  // The manifest is served from GitHub rather than the official version
  // service, so the official proxy route does not carry it. Keep the entry
  // point functional with the direct GitHub check.
  (void)proxy;
  return CheckUpdate();
}

UpdateCheckResult CheckUpdate() {
  // The GitHub release endpoint is intermittently unreachable behind some
  // networks (DNS, TLS or connect timeouts). A scheduled check should ride
  // over those transient failures instead of reporting a failed update.
  constexpr int kAttempts = 3;
  for (int attempt = 0; attempt < kAttempts; ++attempt) {
    if (attempt > 0) {
      std::this_thread::sleep_for(std::chrono::seconds(1u << (attempt - 1)));
    }

    httplib::Client cli(kManifestOrigin);

    cli.set_connection_timeout(5);
    cli.set_read_timeout(5);
    cli.set_write_timeout(5);
    cli.set_max_timeout(15000);
    cli.set_follow_location(true);

    ConfigureUpdateHttpClient(cli);

    auto res = cli.Get(kManifestPath);
    if (!res) {
      LogHttpError(res);
      if (res.error() == httplib::Error::SSLServerVerification ||
          res.error() == httplib::Error::SSLServerHostnameVerification) {
        return UpdateCheckError::CertificateVerification;
      }
      continue;
    }
    if (res->status != 200) {
      LOG_WARN("Failed to fetch version.json: HTTP status={}", res->status);
      // Retry only transient server/proxy responses. A missing manifest or a
      // rejected request stays a definitive failure for this check.
      if (res->status == 408 || res->status == 429 || res->status >= 500) {
        continue;
      }
      return UpdateCheckError::Failed;
    }
    return ParseManifest(res->body);
  }
  LOG_WARN("Failed to fetch version.json after {} attempts", kAttempts);
  return UpdateCheckError::Failed;
}

}  // namespace crossdesk
