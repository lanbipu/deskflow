/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXFnKeyControllerTests.h"

#include "platform/OSXFnKeyController.h"

#include <chrono>
#include <mutex>
#include <thread>

namespace {

class FakeFnKeyBackend final : public IOSXFnKeyBackend
{
public:
  struct State
  {
    std::mutex mutex;
    bool systemStandard = false;
    bool logiStandard = false;
    int systemSetCalls = 0;
    int logiSetCalls = 0;
    int discoverCalls = 0;
    int remainingLogiGetFailures = 0;
    int remainingLogiSetFailures = 0;
    int64_t currentLocationId = 0x140000;
    std::chrono::milliseconds logiSetDelay{0};
    std::chrono::milliseconds logiGetDelay{0};
    bool failOldLocation = false;
    bool logiOffline = false;
    bool failRemoteSetAfterApplying = false;
    bool logiGetEntered = false;
    bool logiGetWasCancelled = false;
    bool persistedSystemRestore = false;
    std::vector<LogitechFnTarget> persistedLogiTargets;
    int savePersistCalls = 0;
  };

  explicit FakeFnKeyBackend(std::shared_ptr<State> state) : m_state(std::move(state)) {}

  bool getSystemStandardFKeys(bool &standardFKeys) override
  {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    standardFKeys = m_state->systemStandard;
    return true;
  }

  bool setSystemStandardFKeys(bool standardFKeys) override
  {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->systemStandard = standardFKeys;
    ++m_state->systemSetCalls;
    return true;
  }

  std::vector<LogitechFnTarget> discoverLogitechTargets() override
  {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    ++m_state->discoverCalls;
    if (m_state->logiOffline) {
      return {};
    }
    LogitechFnTarget target;
    target.productId = 0xc548;
    target.locationId = m_state->currentLocationId;
    target.usagePage = 0xff00;
    target.deviceIndex = 1;
    target.fnFeatureId = 0x40a3;
    target.fnFeatureIdx = 0x0d;
    target.hostIndex = 0;
    target.deviceName = "MX Keys S";
    return {target};
  }

  bool getLogitechStandardFKeys(const LogitechFnTarget &target, bool &standardFKeys) override
  {
    return getLogitechStandardFKeys(target, standardFKeys, {});
  }

  bool getLogitechStandardFKeys(
      const LogitechFnTarget &target, bool &standardFKeys, const CancelCheck &shouldCancel
  ) override
  {
    std::chrono::milliseconds delay{0};
    {
      std::lock_guard<std::mutex> lock(m_state->mutex);
      delay = m_state->logiGetDelay;
    }
    if (delay.count() > 0) {
      {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        m_state->logiGetEntered = true;
      }
      const auto deadline = std::chrono::steady_clock::now() + delay;
      while (std::chrono::steady_clock::now() < deadline) {
        if (shouldCancel && shouldCancel()) {
          std::lock_guard<std::mutex> lock(m_state->mutex);
          m_state->logiGetWasCancelled = true;
          return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    }

    std::lock_guard<std::mutex> lock(m_state->mutex);
    if (m_state->logiOffline) {
      return false;
    }
    if (m_state->failOldLocation && target.locationId != m_state->currentLocationId) {
      return false;
    }
    if (m_state->remainingLogiGetFailures > 0) {
      --m_state->remainingLogiGetFailures;
      return false;
    }
    standardFKeys = m_state->logiStandard;
    return true;
  }

  bool setLogitechStandardFKeys(const LogitechFnTarget &target, bool standardFKeys) override
  {
    std::chrono::milliseconds delay{0};
    {
      std::lock_guard<std::mutex> lock(m_state->mutex);
      delay = m_state->logiSetDelay;
    }
    if (delay.count() > 0) {
      std::this_thread::sleep_for(delay);
    }

    std::lock_guard<std::mutex> lock(m_state->mutex);
    if (m_state->logiOffline) {
      return false;
    }
    if (m_state->failOldLocation && target.locationId != m_state->currentLocationId) {
      return false;
    }
    if (m_state->remainingLogiSetFailures > 0) {
      --m_state->remainingLogiSetFailures;
      return false;
    }
    m_state->logiStandard = standardFKeys;
    ++m_state->logiSetCalls;
    if (standardFKeys && m_state->failRemoteSetAfterApplying) {
      return false;
    }
    return true;
  }

  void savePendingRestoreState(bool systemNeedsRestore, const std::vector<LogitechFnTarget> &logiTargets) override
  {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->persistedSystemRestore = systemNeedsRestore;
    m_state->persistedLogiTargets = logiTargets;
    ++m_state->savePersistCalls;
  }

  bool loadPendingRestoreState(bool &systemNeedsRestore, std::vector<LogitechFnTarget> &logiTargets) override
  {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    systemNeedsRestore = m_state->persistedSystemRestore;
    logiTargets = m_state->persistedLogiTargets;
    return systemNeedsRestore || !logiTargets.empty();
  }

private:
  std::shared_ptr<State> m_state;
};

} // namespace

void OSXFnKeyControllerTests::initTestCase()
{
  m_arch.init();
  m_log.setFilter(LogLevel::Debug2);
}

void OSXFnKeyControllerTests::parseEnabledEnvValue()
{
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue(nullptr));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue(""));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue("   "));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue("1"));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue("true"));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue("YES"));
  QVERIFY(OSXFnKeyController::parseEnabledEnvValue("on"));

  QVERIFY(!OSXFnKeyController::parseEnabledEnvValue("0"));
  QVERIFY(!OSXFnKeyController::parseEnabledEnvValue("false"));
  QVERIFY(!OSXFnKeyController::parseEnabledEnvValue("FALSE"));
  QVERIFY(!OSXFnKeyController::parseEnabledEnvValue("no"));
  QVERIFY(!OSXFnKeyController::parseEnabledEnvValue(" off "));
}

void OSXFnKeyControllerTests::switchAndRestoreBothAppleAndLogitech()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10));

  controller.warmUpAsync(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 1);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
    QCOMPARE(state->systemSetCalls, 0);
    QCOMPARE(state->logiSetCalls, 0);
  }

  // Enter remote screen (lanPC) -> both switch to standard F1-F12.
  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, true);
    QCOMPARE(state->systemSetCalls, 1);
    QCOMPARE(state->logiSetCalls, 1);
    QCOMPARE(state->discoverCalls, 1); // reused cached discovery
  }

  // Return to local macOS screen -> both restored to special feature keys.
  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
    QCOMPARE(state->systemSetCalls, 2);
    QCOMPARE(state->logiSetCalls, 2);
  }
}

void OSXFnKeyControllerTests::preservesAlreadyStandardFKeysMode()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  state->systemStandard = true;
  state->logiStandard = true;

  OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10));

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, true);
    QCOMPARE(state->systemSetCalls, 0);
    QCOMPARE(state->logiSetCalls, 0);
  }

  // Returning locally must NOT flip pre-existing standard F-key mode off.
  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, true);
    QCOMPARE(state->systemSetCalls, 0);
    QCOMPARE(state->logiSetCalls, 0);
  }
}

void OSXFnKeyControllerTests::retriesAfterTransientLogitechFailure()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  // Warmup succeeds, then first GET + rediscover GET both fail while keyboard is deeply asleep.
  state->remainingLogiGetFailures = 2;

  OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10));
  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, false); // transient failure on Logitech
  }

  // Simulate key activity waking the wireless keyboard.
  controller.retryIfNeeded();
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, true);
  }

  // Returning locally must restore BOTH (including Apple HIDFKeyMode saved before retry).
  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
  }
}

void OSXFnKeyControllerTests::retriesAfterEmptyRediscoveryDuringSleep()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(40));

  // Initial warmup finds the Logitech keyboard.
  controller.warmUpAsync(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 1);
  }

  // Keyboard goes into deep sleep/offline before entering remote screen,
  // so both GET and rediscovery return empty.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->logiOffline = true;
  }

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 2);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, false);
  }

  // First retry while still offline triggers rediscovery once; an immediate second call
  // within cooldown should be rate-limited.
  controller.retryIfNeeded();
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 3);
  }
  controller.retryIfNeeded();
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 3);
  }

  // Keyboard wakes up; once cooldown expires, retry rediscovers and switches it.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->logiOffline = false;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  controller.retryIfNeeded();
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 4);
    QCOMPARE(state->logiStandard, true);
  }

  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
  }
}

void OSXFnKeyControllerTests::rediscoversLogitechTargetOnCachedFailure()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10));

  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  // Simulate USB receiver moved/re-enumerated at a new locationId.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->currentLocationId = 0x250000;
    state->failOldLocation = true;
  }

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 2); // initial warmup + automatic rediscovery
    QCOMPARE(state->logiStandard, true);
  }

  // Simulate another re-enumeration before restore.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->currentLocationId = 0x360000;
  }

  controller.restoreAndWait();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->discoverCalls, 3);
    QCOMPARE(state->logiStandard, false);
    QCOMPARE(state->systemStandard, false);
  }
}

void OSXFnKeyControllerTests::coalescesRapidTransitionsAndRestoresOnDestroy()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  state->logiSetDelay = std::chrono::milliseconds(30);

  {
    OSXFnKeyController controller(std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10));
    controller.warmUpAsync(true);
    controller.waitUntilIdle();

    // Rapidly toggle remote -> local -> remote; should end up on remote.
    controller.setRemoteScreenActive(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    controller.setRemoteScreenActive(false);
    controller.setRemoteScreenActive(true);
    controller.waitUntilIdle();
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      QCOMPARE(state->systemStandard, true);
      QCOMPARE(state->logiStandard, true);
    }
    // Destructor runs while remote is active and must synchronously restore local mode.
  }

  std::lock_guard<std::mutex> lock(state->mutex);
  QCOMPARE(state->systemStandard, false);
  QCOMPARE(state->logiStandard, false);
}

void OSXFnKeyControllerTests::retriesLocalRestoreOnKeyActivityWithoutPoisoningSavedState()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  // Disable periodic polling so we specifically verify key-triggered local retry and non-poisoning.
  OSXFnKeyController controller(
      std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(0)
  );

  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  // Enter remote -> switches both Apple and Logitech to standard F1-F12.
  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, true);
    QCOMPARE(state->logiStandard, true);
  }

  // Wireless keyboard enters deep sleep before returning to macOS.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->logiOffline = true;
  }

  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, true); // still stuck in standard F-keys because keyboard was asleep
    QCOMPARE(state->persistedLogiTargets.size(), static_cast<size_t>(1));
  }

  // Keyboard wakes up and user presses a key on macOS -> local retryIfNeeded() must restore it.
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->logiOffline = false;
  }
  controller.retryIfNeeded();
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->logiStandard, false);
    QVERIFY(state->persistedLogiTargets.empty());
  }

  // Now test the poisoning scenario: keyboard sleeps on return, then user revisits remote before
  // local restore completed, then returns locally once awake -> must STILL restore to false!
  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->logiStandard, true);
    state->logiOffline = true;
  }

  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->logiStandard, true);
    state->logiOffline = false;
  }

  // Go back to Windows while keyboard is awake (still at fLockState=0 / logiStandard=true):
  // controller must NOT overwrite savedStandardFKeys=false with true!
  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
    QVERIFY(state->persistedLogiTargets.empty());
  }
}

void OSXFnKeyControllerTests::retriesLocalRestoreAutomaticallyInBackground()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  OSXFnKeyController controller(
      std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(20)
  );

  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->logiStandard, true);
    state->logiOffline = true;
  }

  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->logiStandard, true);
    state->logiOffline = false;
  }

  // Without calling retryIfNeeded(), background retry must restore once the keyboard wakes up.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
  bool restored = false;
  while (std::chrono::steady_clock::now() < deadline) {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->logiStandard && state->persistedLogiTargets.empty()) {
        restored = true;
        break;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  QVERIFY(restored);
}

void OSXFnKeyControllerTests::restoresEvenIfRemoteSetTimedOutAfterLanding()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  state->failRemoteSetAfterApplying = true;

  OSXFnKeyController controller(
      std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(0)
  );

  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  controller.setRemoteScreenActive(true);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    // Packet landed on the keyboard even though SET returned false (simulated reply timeout).
    QCOMPARE(state->logiStandard, true);
  }

  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    QCOMPARE(state->systemStandard, false);
    QCOMPARE(state->logiStandard, false);
  }
}

void OSXFnKeyControllerTests::abortsInFlightRemoteSwitchWhenReturningLocally()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  state->logiGetDelay = std::chrono::milliseconds(200);

  OSXFnKeyController controller(
      std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(0)
  );

  controller.warmUpAsync(true);
  controller.waitUntilIdle();

  controller.setRemoteScreenActive(true);
  const auto enterDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
  while (std::chrono::steady_clock::now() < enterDeadline) {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->logiGetEntered) {
        break;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  controller.setRemoteScreenActive(false);
  controller.waitUntilIdle();

  std::lock_guard<std::mutex> lock(state->mutex);
  QVERIFY(state->logiGetWasCancelled);
  QCOMPARE(state->logiSetCalls, 0);
  QCOMPARE(state->systemStandard, false);
  QCOMPARE(state->logiStandard, false);
}

void OSXFnKeyControllerTests::recoversPersistedPendingRestoreOnStartup()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  state->systemStandard = true;
  state->logiStandard = true;
  state->persistedSystemRestore = true;

  LogitechFnTarget target;
  target.productId = 0xc548;
  target.locationId = 0x140000;
  target.usagePage = 0xff00;
  target.deviceIndex = 1;
  target.fnFeatureId = 0x40a3;
  target.fnFeatureIdx = 0x0d;
  target.hostIndex = 0;
  target.deviceName = "MX Keys S";
  state->persistedLogiTargets = {target};

  OSXFnKeyController controller(
      std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(0)
  );
  controller.waitUntilIdle();

  std::lock_guard<std::mutex> lock(state->mutex);
  QCOMPARE(state->systemStandard, false);
  QCOMPARE(state->logiStandard, false);
  QCOMPARE(state->persistedSystemRestore, false);
  QVERIFY(state->persistedLogiTargets.empty());
}

void OSXFnKeyControllerTests::restoreAndWaitDoesNotHangWhenDeviceOffline()
{
  auto state = std::make_shared<FakeFnKeyBackend::State>();
  {
    OSXFnKeyController controller(
        std::make_unique<FakeFnKeyBackend>(state), std::chrono::milliseconds(10), std::chrono::milliseconds(20)
    );
    controller.warmUpAsync(true);
    controller.waitUntilIdle();

    controller.setRemoteScreenActive(true);
    controller.waitUntilIdle();

    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->logiOffline = true;
    }

    controller.restoreAndWait();
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      QCOMPARE(state->systemStandard, false);
      QCOMPARE(state->logiStandard, true);
      QCOMPARE(state->persistedLogiTargets.size(), static_cast<size_t>(1));
    }
    // Destructor must also exit promptly while keyboard remains offline.
  }

  std::lock_guard<std::mutex> lock(state->mutex);
  QCOMPARE(state->persistedLogiTargets.size(), static_cast<size_t>(1));
}

QTEST_MAIN(OSXFnKeyControllerTests)
