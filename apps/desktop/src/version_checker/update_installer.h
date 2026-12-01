/*
 * @Author: DI JUNKUN
 * @Date: 2026-12-01
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _UPDATE_INSTALLER_H_
#define _UPDATE_INSTALLER_H_

#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <string>

#include <app_version.h>

namespace crossdesk {

// Downloads the release asset advertised by the GitHub update manifest,
// verifies its published SHA-256 digest, then hands it to the platform
// installer. Only the download runs on a worker; Start/Poll/Cancel are called
// from the UI thread.
class UpdateInstaller {
 public:
  enum class State { Idle, Downloading, Ready, Failed };

  explicit UpdateInstaller(std::filesystem::path cache);
  ~UpdateInstaller();

  UpdateInstaller(const UpdateInstaller&) = delete;
  UpdateInstaller& operator=(const UpdateInstaller&) = delete;

  // False for portable builds and platforms whose assets cannot be installed.
  bool Available(const VersionInfo& latest) const;
  void Start(const VersionInfo& latest);
  void Cancel();
  // Consumes a finished download; returns true after the installer is launched.
  bool Poll();

  bool busy() const { return state_ == State::Downloading; }
  State state() const { return state_; }
  int progress() const { return progress_.load(); }
  const std::string& error() const { return error_; }

 private:
  std::filesystem::path cache_;
  std::future<void> pending_;
  State state_ = State::Idle;
  std::string error_;
  std::atomic<int> progress_{0};
  std::atomic<bool> cancel_{false};
};

}  // namespace crossdesk

#endif
