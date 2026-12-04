/*
 * @Author: DI JUNKUN
 * @Date: 2026-12-01
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#include "update_installer.h"

#include <httplib.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "rd_log.h"
#include "updater/update_core.h"
#include "version_checker.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#if defined(__OHOS__)
namespace crossdesk {

UpdateInstaller::UpdateInstaller(std::filesystem::path cache)
    : cache_(std::move(cache)) {}
UpdateInstaller::~UpdateInstaller() = default;
bool UpdateInstaller::Available(const VersionInfo&) const { return false; }
void UpdateInstaller::Start(const VersionInfo&) {
  state_ = State::Failed;
  error_ = "In-app updates are not supported on this platform";
}
void UpdateInstaller::Cancel() {}
bool UpdateInstaller::Poll() { return false; }

}  // namespace crossdesk

#else

namespace crossdesk {
namespace {

namespace fs = std::filesystem;

constexpr std::uint64_t kMaxPackageSize = 2ULL * 1024 * 1024 * 1024;
constexpr const char* kAssetPrefix =
    "https://github.com/Mystyan/crossdesk-custom/releases/download/";

struct Asset {
  std::string url;
  std::string filename;
  std::string sha256;
  std::uint64_t size = 0;
};

bool EndsWith(const std::string& value, const std::string& suffix) {
  return value.size() >= suffix.size() &&
         value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool SupportedPlatform() {
#if defined(_WIN32)
#if defined(CROSSDESK_PORTABLE)
  return false;
#else
  return true;
#endif
#elif defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  return true;
#else
  return false;
#endif
}

bool ExpectedInstallerName(const std::string& filename) {
#if defined(_WIN32)
  return EndsWith(filename, ".exe");
#elif defined(__APPLE__)
  return EndsWith(filename, ".pkg");
#elif defined(__linux__) && !defined(__OHOS__)
  return EndsWith(filename, ".deb");
#else
  (void)filename;
  return false;
#endif
}

bool IsSha256(const std::string& value) {
  return value.size() == 64 &&
         std::all_of(value.begin(), value.end(), [](unsigned char c) {
           return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
         });
}

// The installer process reads the package after this app exits. Keep recent
// packages, but remove abandoned downloads and installers that have already had
// time to finish. Called on every startup and before a new download.
void CleanupStalePackages(const fs::path& directory) {
  std::error_code error;
  if (!fs::is_directory(directory, error)) return;
  // An installer launched by the previous process is done once the app starts
  // again. Remove its package immediately instead of waiting for the age cap.
  const auto marker = directory / "pending-cleanup";
  if (fs::is_regular_file(marker, error)) {
    std::ifstream input(marker);
    std::string name;
    if (std::getline(input, name) && name.find('/') == std::string::npos &&
        name.find('\\') == std::string::npos && name != "." && name != "..")
      fs::remove(directory / name, error);
    input.close();
    fs::remove(marker, error);
  }
  const auto now = fs::file_time_type::clock::now();
  for (const auto& entry : fs::directory_iterator(directory, error)) {
    if (error) return;
    if (!entry.is_regular_file(error)) continue;
    const auto extension = entry.path().extension();
    if (extension != ".exe" && extension != ".pkg" && extension != ".deb" &&
        extension != ".zip")
      continue;
    std::error_code time_error;
    const auto modified = fs::last_write_time(entry.path(), time_error);
    if (time_error || now - modified < std::chrono::hours(24)) continue;
    fs::remove(entry.path(), error);
  }
}

bool ParseAsset(const VersionInfo& latest, Asset* asset) {
  if (!asset || !SupportedPlatform() || latest.download_url.empty() ||
      latest.download_filename.empty()) {
    return false;
  }
  const std::string& filename = latest.download_filename;
  if (filename == "." || filename == ".." ||
      filename.find('/') != std::string::npos ||
      filename.find('\\') != std::string::npos ||
      filename.find(':') != std::string::npos ||
      !ExpectedInstallerName(filename)) {
    return false;
  }
  if (latest.download_url.rfind(kAssetPrefix, 0) != 0 ||
      !EndsWith(latest.download_url, "/" + filename)) {
    return false;
  }
  if (!IsSha256(latest.download_sha256) || latest.download_size == 0 ||
      latest.download_size > kMaxPackageSize) {
    return false;
  }
  asset->url = latest.download_url;
  asset->filename = filename;
  asset->sha256 = latest.download_sha256;
  asset->size = latest.download_size;
  return true;
}

std::string OriginOf(const std::string& url, std::string* path) {
  const auto scheme = url.find("://");
  if (scheme == std::string::npos) {
    return {};
  }
  const auto slash = url.find('/', scheme + 3);
  if (slash == std::string::npos) {
    *path = "/";
    return url;
  }
  *path = url.substr(slash);
  return url.substr(0, slash);
}

void Download(const Asset& asset, const fs::path& destination,
              std::atomic<int>& progress, const std::atomic<bool>& cancel) {
  std::string path;
  const auto origin = OriginOf(asset.url, &path);
  if (origin.empty() || path.empty()) {
    throw std::runtime_error("Invalid update package URL");
  }

  httplib::Client client(origin);
  client.set_connection_timeout(10);
  client.set_read_timeout(30);
  client.set_write_timeout(10);
  client.set_max_timeout(30 * 60 * 1000);
  // GitHub redirects release assets to objects.githubusercontent.com.
  client.set_follow_location(true);
  ConfigureUpdateHttpClient(client);

  std::ofstream output(destination, std::ios::binary | std::ios::trunc);
  if (!output) {
    throw std::runtime_error("Cannot create the update package");
  }
  std::uint64_t received = 0;
  const auto response = client.Get(
      path.c_str(),
      [&](const httplib::Response& headers) {
        return headers.status == 200 && !cancel.load();
      },
      [&](const char* data, std::size_t length) {
        if (cancel.load() || length > asset.size - received) {
          return false;
        }
        output.write(data, static_cast<std::streamsize>(length));
        received += length;
        progress.store(static_cast<int>(received * 100 / asset.size));
        return static_cast<bool>(output);
      });
  output.close();
  if (!response || response->status != 200 || received != asset.size ||
      cancel.load()) {
    throw std::runtime_error(cancel.load() ? "Update cancelled"
                                           : "Update download failed");
  }
}

#if defined(_WIN32)
void RunInstaller(const fs::path& package) {
  const auto result = ShellExecuteW(nullptr, L"open", package.c_str(), nullptr,
                                    nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<INT_PTR>(result) <= 32) {
    throw std::runtime_error("Cannot start the installer");
  }
}
#else
void RunInstaller(const fs::path& package) {
#if defined(__APPLE__)
  const char* program = "/usr/bin/open";
#else
  const char* program = "/usr/bin/xdg-open";
#endif
  const std::string path = updater::PathUtf8(package);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                   O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null",
                                   O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null",
                                   O_WRONLY, 0);
  char* argv[] = {const_cast<char*>(program), const_cast<char*>(path.c_str()),
                  nullptr};
  pid_t child = 0;
  const int spawned =
      posix_spawn(&child, program, &actions, nullptr, argv, environ);
  posix_spawn_file_actions_destroy(&actions);
  if (spawned != 0) {
    throw std::runtime_error("Cannot start the installer");
  }
  int status = 0;
  pid_t waited;
  do {
    waited = waitpid(child, &status, 0);
  } while (waited < 0 && errno == EINTR);
  if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    throw std::runtime_error("The installer could not open the update package");
  }
}
#endif

}  // namespace

UpdateInstaller::UpdateInstaller(fs::path cache) : cache_(std::move(cache)) {
  CleanupStalePackages(cache_ / "updates");
}

UpdateInstaller::~UpdateInstaller() {
  cancel_ = true;
  if (pending_.valid()) {
    pending_.wait();
  }
}

bool UpdateInstaller::Available(const VersionInfo& latest) const {
  Asset asset;
  return ParseAsset(latest, &asset);
}

void UpdateInstaller::Start(const VersionInfo& latest) {
  if (busy() || state_ == State::Ready) {
    return;
  }
  Asset asset;
  if (!ParseAsset(latest, &asset)) {
    error_ = "The release does not provide an installable package";
    state_ = State::Failed;
    return;
  }

  error_.clear();
  progress_ = 0;
  cancel_ = false;
  state_ = State::Downloading;
  try {
    pending_ = std::async(std::launch::async, [this, asset] {
      const auto directory = cache_ / "updates";
      std::error_code error;
      fs::create_directories(directory, error);
      if (error) {
        throw std::runtime_error("Cannot create the update directory");
      }
      CleanupStalePackages(directory);
      const auto package = directory / asset.filename;
      std::error_code stale_error;
      fs::remove(package, stale_error);
      try {
        LOG_INFO("Downloading update package: {}", asset.url);
        Download(asset, package, progress_, cancel_);
        if (cancel_) {
          throw std::runtime_error("Update cancelled");
        }
        updater::Artifact verified;
        verified.size = asset.size;
        verified.sha256 = asset.sha256;
        updater::VerifyPackage(package, verified);
        if (cancel_) {
          throw std::runtime_error("Update cancelled");
        }
        RunInstaller(package);
        LOG_INFO("Update installer started: {}", updater::PathUtf8(package));
        // The installer reads this package after the app exits. Record it so
        // the next startup removes it immediately.
        {
          std::ofstream marker(directory / "pending-cleanup",
                               std::ios::binary | std::ios::trunc);
          marker << asset.filename;
        }
      } catch (...) {
        std::error_code cleanup_error;
        fs::remove(package, cleanup_error);
        throw;
      }
    });
  } catch (const std::exception& exception) {
    error_ = exception.what();
    state_ = State::Failed;
  }
}

void UpdateInstaller::Cancel() { cancel_ = true; }

bool UpdateInstaller::Poll() {
  if (!pending_.valid()) {
    return false;
  }
  if (pending_.wait_for(std::chrono::milliseconds(0)) !=
      std::future_status::ready) {
    return false;
  }
  try {
    pending_.get();
    state_ = State::Ready;
    return true;
  } catch (const std::exception& exception) {
    const bool cancelled = cancel_.load();
    error_ = cancelled ? std::string{} : exception.what();
    state_ = cancelled ? State::Idle : State::Failed;
    progress_ = 0;
    if (state_ == State::Failed) {
      LOG_WARN("Update installation failed: {}", error_);
    }
  } catch (...) {
    error_ = "Update installation failed";
    state_ = State::Failed;
    progress_ = 0;
  }
  return false;
}

}  // namespace crossdesk

#endif
