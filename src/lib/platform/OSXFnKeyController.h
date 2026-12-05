/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

//! Descriptor for a Logitech HID++ 2.0 keyboard that supports Fn-key inversion.
struct LogitechFnTarget
{
  uint32_t productId = 0;
  int64_t locationId = 0;
  uint32_t usagePage = 0;
  uint8_t deviceIndex = 0;
  uint16_t fnFeatureId = 0;  // 0x40A3, 0x40A2, or 0x40A0
  uint8_t fnFeatureIdx = 0;
  uint8_t hostIndex = 0xff;  // Used for 0x40A3 (multi-host Fn inversion)
  std::string deviceName;

  std::string key() const;
};

//! Platform I/O abstraction for reading/writing macOS HIDFKeyMode and Logitech HID++ Fn inversion.
class IOSXFnKeyBackend
{
public:
  virtual ~IOSXFnKeyBackend() = default;

  //! Reads macOS system HIDFKeyMode. Sets standardFKeys=true if F1-F12 act as standard F-keys.
  virtual bool getSystemStandardFKeys(bool &standardFKeys) = 0;

  //! Writes macOS system HIDFKeyMode.
  virtual bool setSystemStandardFKeys(bool standardFKeys) = 0;

  //! Discovers connected Logitech HID++ 2.0 keyboards supporting Fn-key inversion.
  virtual std::vector<LogitechFnTarget> discoverLogitechTargets() = 0;

  //! Reads a Logitech target's current Fn mode. Sets standardFKeys=true if bare F1-F12 send F1-F12.
  virtual bool getLogitechStandardFKeys(const LogitechFnTarget &target, bool &standardFKeys) = 0;

  //! Writes a Logitech target's Fn mode.
  virtual bool setLogitechStandardFKeys(const LogitechFnTarget &target, bool standardFKeys) = 0;
};

//! Automatically switches Apple and Logitech keyboards to standard F1-F12 mode while the
//! cursor is on a remote screen, and restores the user's macOS mode when returning locally,
//! suspending, or shutting down.
class OSXFnKeyController
{
public:
  //! Returns true unless DESKFLOW_OSX_STANDARD_FKEYS_ON_REMOTE is explicitly set to 0/false/no/off.
  static bool isEnabledFromEnv();

  //! Evaluates an env value string (nullptr or empty defaults to true).
  static bool parseEnabledEnvValue(const char *value);

  OSXFnKeyController();
  explicit OSXFnKeyController(
      std::unique_ptr<IOSXFnKeyBackend> backend,
      std::chrono::milliseconds retryCooldown = std::chrono::seconds(3)
  );
  ~OSXFnKeyController();

  OSXFnKeyController(const OSXFnKeyController &) = delete;
  OSXFnKeyController &operator=(const OSXFnKeyController &) = delete;

  //! Asynchronously discovers Logitech devices (optionally invalidating cached descriptors)
  //! without changing any keyboard state.
  void warmUpAsync(bool invalidateCache = false);

  //! Requests standard F1-F12 mode when remoteActive=true, or restores macOS mode when false.
  //! Non-blocking; work executes on an internal background thread.
  void setRemoteScreenActive(bool remoteActive);

  //! Lock-free fast-path hook for key events while on a remote screen: if the last remote
  //! switch encountered a transient device failure (e.g., wireless keyboard asleep), triggers
  //! a rate-limited retry on the background worker.
  void retryIfNeeded();

  //! Restores local macOS mode and blocks until all pending transitions finish.
  void restoreAndWait();

  //! Waits until the background worker has processed all currently queued work (useful in tests).
  void waitUntilIdle();

private:
  void workerLoop();
  void handleWarmUp(bool invalidateCache);
  bool applyRemoteStandardFKeys(bool isRetry);
  void restoreLocalFKeys();
  void ensureLogitechTargets(bool forceRediscover);

  std::unique_ptr<IOSXFnKeyBackend> m_backend;
  std::chrono::milliseconds m_retryCooldown;

  std::mutex m_mutex;
  std::condition_variable m_cv;
  std::condition_variable m_idleCv;

  bool m_stop = false;
  bool m_busy = false;
  bool m_desiredRemote = false;
  bool m_appliedRemote = false;
  bool m_warmUpRequested = false;
  bool m_warmUpInvalidate = false;
  bool m_retryRequested = false;

  std::atomic<bool> m_needsRetry{false};
  std::chrono::steady_clock::time_point m_lastRetryDispatch{};
  std::chrono::steady_clock::time_point m_lastEmptyDiscovery{};

  // Worker-thread-only state
  bool m_targetsDiscovered = false;
  bool m_everHadLogitechTargets = false;
  std::vector<LogitechFnTarget> m_logiTargets;

  bool m_hasSavedSystemState = false;
  bool m_savedSystemStandardFKeys = false;
  bool m_overrodeSystemState = false;

  struct SavedLogitechState
  {
    LogitechFnTarget target;
    bool savedStandardFKeys = false;
    bool overrode = false;
  };
  std::map<std::string, SavedLogitechState> m_savedLogiStates;

  // Must be declared last so all members are initialized before workerLoop starts.
  std::thread m_worker;
};
