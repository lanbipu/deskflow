/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/OSXFnKeyController.h"

#include "base/Log.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string_view>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace {

constexpr uint32_t kLogitechVendorId = 0x046d;
constexpr uint32_t kHidppUsagePageVendor = 0xff00;
constexpr uint32_t kHidppUsagePageVendorAlt = 0xff43;

constexpr uint8_t kHidppReportShort = 0x10;
constexpr uint8_t kHidppReportLong = 0x11;
constexpr uint8_t kHidppErrorV1 = 0x8f;
constexpr uint8_t kHidppErrorV2 = 0xff;

constexpr uint16_t kFeatureDeviceName = 0x0005;
constexpr uint16_t kFeatureHostsInfo = 0x1815;
constexpr uint16_t kFeatureFnInversion = 0x40a0;
constexpr uint16_t kFeatureNewFnInversion = 0x40a2;
constexpr uint16_t kFeatureMultiHostFnInversion = 0x40a3;

constexpr int kDiscoveryTimeoutMs = 1500;
constexpr int kSwitchTimeoutMs = 2000;
constexpr auto kEmptyRediscoveryCooldown = std::chrono::seconds(10);

std::string toLowerTrimmed(std::string_view sv)
{
  size_t start = 0;
  while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
    ++start;
  }
  size_t end = sv.size();
  while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
    --end;
  }
  std::string out;
  out.reserve(end - start);
  for (size_t i = start; i < end; ++i) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(sv[i]))));
  }
  return out;
}

template <typename T> class ScopedCF
{
public:
  explicit ScopedCF(T ref = nullptr) : m_ref(ref) {}
  ~ScopedCF()
  {
    reset();
  }
  ScopedCF(const ScopedCF &) = delete;
  ScopedCF &operator=(const ScopedCF &) = delete;
  ScopedCF(ScopedCF &&other) noexcept : m_ref(other.m_ref)
  {
    other.m_ref = nullptr;
  }
  ScopedCF &operator=(ScopedCF &&other) noexcept
  {
    if (this != &other) {
      reset(other.m_ref);
      other.m_ref = nullptr;
    }
    return *this;
  }

  void reset(T ref = nullptr)
  {
    if (m_ref != nullptr) {
      CFRelease(m_ref);
    }
    m_ref = ref;
  }

  T get() const
  {
    return m_ref;
  }

  explicit operator bool() const
  {
    return m_ref != nullptr;
  }

private:
  T m_ref;
};

int64_t getDeviceInt64Property(IOHIDDeviceRef device, CFStringRef key)
{
  CFTypeRef prop = IOHIDDeviceGetProperty(device, key);
  if (prop == nullptr || CFGetTypeID(prop) != CFNumberGetTypeID()) {
    return 0;
  }
  int64_t val = 0;
  if (!CFNumberGetValue(static_cast<CFNumberRef>(prop), kCFNumberSInt64Type, &val)) {
    return 0;
  }
  return val;
}

uint32_t getDeviceUInt32Property(IOHIDDeviceRef device, CFStringRef key)
{
  return static_cast<uint32_t>(getDeviceInt64Property(device, key));
}

std::string getDeviceStringProperty(IOHIDDeviceRef device, CFStringRef key)
{
  CFTypeRef prop = IOHIDDeviceGetProperty(device, key);
  if (prop == nullptr || CFGetTypeID(prop) != CFStringGetTypeID()) {
    return {};
  }
  CFStringRef str = static_cast<CFStringRef>(prop);
  CFIndex len = CFStringGetLength(str);
  CFIndex maxSize = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
  std::string out(static_cast<size_t>(maxSize), '\0');
  if (!CFStringGetCString(str, out.data(), maxSize, kCFStringEncodingUTF8)) {
    return {};
  }
  out.resize(std::strlen(out.c_str()));
  return out;
}

bool isLikelyReceiver(uint32_t productId, const std::string &productName)
{
  if (productId >= 0xc500 && productId <= 0xc5ff) {
    return true;
  }
  std::string lower = toLowerTrimmed(productName);
  return lower.find("receiver") != std::string::npos;
}

ScopedCF<CFDictionaryRef> createLogitechMatchDict(
    uint32_t usagePage, bool filterProductId, uint32_t productId, bool filterLocationId, int64_t locationId
)
{
  std::vector<CFStringRef> keys;
  std::vector<ScopedCF<CFNumberRef>> ownedValues;
  std::vector<const void *> values;

  auto addInt64 = [&](CFStringRef key, int64_t val64) {
    ScopedCF<CFNumberRef> num(CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &val64));
    keys.push_back(key);
    values.push_back(num.get());
    ownedValues.push_back(std::move(num));
  };

  addInt64(CFSTR(kIOHIDVendorIDKey), static_cast<int64_t>(kLogitechVendorId));
  addInt64(CFSTR(kIOHIDPrimaryUsagePageKey), static_cast<int64_t>(usagePage));
  if (filterProductId) {
    addInt64(CFSTR(kIOHIDProductIDKey), static_cast<int64_t>(productId));
  }
  if (filterLocationId && locationId != 0) {
    addInt64(CFSTR(kIOHIDLocationIDKey), locationId);
  }

  return ScopedCF<CFDictionaryRef>(CFDictionaryCreate(
      kCFAllocatorDefault, reinterpret_cast<const void **>(keys.data()), values.data(),
      static_cast<CFIndex>(keys.size()), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  ));
}

struct HidppTransactionState
{
  bool received = false;
  bool isError = false;
  uint8_t expectDev = 0;
  uint8_t expectFeat = 0;
  uint8_t expectFunc = 0;
  uint8_t expectSwId = 0;
  uint8_t reply[20] = {};
  CFIndex replyLen = 0;
};

void hidppInputReportCallback(
    void *context, IOReturn, void *, IOHIDReportType, uint32_t, uint8_t *report, CFIndex reportLength
)
{
  auto *state = static_cast<HidppTransactionState *>(context);
  if (state == nullptr || report == nullptr || reportLength < 5 || state->received) {
    return;
  }

  if (report[0] != kHidppReportLong && report[0] != kHidppReportShort) {
    return;
  }
  if (report[1] != state->expectDev) {
    return;
  }

  const bool normalMatch =
      (report[2] == state->expectFeat && ((report[3] >> 4) == state->expectFunc) &&
       ((report[3] & 0x0f) == state->expectSwId));
  const bool errV2Match =
      (report[2] == kHidppErrorV2 && report[3] == state->expectFeat && ((report[4] >> 4) == state->expectFunc) &&
       ((report[4] & 0x0f) == state->expectSwId));
  const bool errV1Match =
      (report[2] == kHidppErrorV1 && report[3] == state->expectFeat && ((report[4] >> 4) == state->expectFunc) &&
       ((report[4] & 0x0f) == state->expectSwId));

  if (normalMatch || errV2Match || errV1Match) {
    state->received = true;
    state->isError = !normalMatch;
    state->replyLen = std::min<CFIndex>(reportLength, 20);
    std::memcpy(state->reply, report, static_cast<size_t>(state->replyLen));
  }
}

class ScopedHidppDeviceSession
{
public:
  explicit ScopedHidppDeviceSession(IOHIDDeviceRef device) : m_device(device)
  {
    if (m_device == nullptr) {
      return;
    }
    if (IOHIDDeviceOpen(m_device, kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
      return;
    }
    m_opened = true;
    m_runLoop = CFRunLoopGetCurrent();
    IOHIDDeviceRegisterInputReportCallback(
        m_device, m_inBuffer, sizeof(m_inBuffer), hidppInputReportCallback, &m_state
    );
    IOHIDDeviceScheduleWithRunLoop(m_device, m_runLoop, kCFRunLoopDefaultMode);
  }

  ~ScopedHidppDeviceSession()
  {
    if (m_opened && m_device != nullptr) {
      IOHIDDeviceUnscheduleFromRunLoop(m_device, m_runLoop, kCFRunLoopDefaultMode);
      IOHIDDeviceRegisterInputReportCallback(m_device, m_inBuffer, sizeof(m_inBuffer), nullptr, nullptr);
      IOHIDDeviceClose(m_device, kIOHIDOptionsTypeNone);
    }
  }

  ScopedHidppDeviceSession(const ScopedHidppDeviceSession &) = delete;
  ScopedHidppDeviceSession &operator=(const ScopedHidppDeviceSession &) = delete;

  bool isOpen() const
  {
    return m_opened;
  }

  bool request(
      uint8_t devIdx, uint8_t featIdx, uint8_t funcId, const uint8_t *params, size_t paramLen, uint8_t outReply[20],
      int timeoutMs, CFIndex minReplyLen = 5
  )
  {
    if (!m_opened) {
      return false;
    }

    const uint8_t swId = nextSwId();
    uint8_t packet[20] = {};
    packet[0] = kHidppReportLong;
    packet[1] = devIdx;
    packet[2] = featIdx;
    packet[3] = static_cast<uint8_t>((funcId << 4) | swId);
    if (params != nullptr && paramLen > 0) {
      std::memcpy(&packet[4], params, std::min<size_t>(paramLen, 16));
    }

    m_state = HidppTransactionState{};
    m_state.expectDev = devIdx;
    m_state.expectFeat = featIdx;
    m_state.expectFunc = funcId;
    m_state.expectSwId = swId;

    const IOReturn kr = IOHIDDeviceSetReport(m_device, kIOHIDReportTypeOutput, kHidppReportLong, packet, sizeof(packet));
    if (kr != kIOReturnSuccess) {
      return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!m_state.received) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) {
        return false;
      }
      const auto remainingMs =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
      const double sliceSec = std::min<double>(0.02, std::max<double>(0.001, static_cast<double>(remainingMs) / 1000.0));
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, sliceSec, true);
    }

    if (m_state.isError || m_state.replyLen < minReplyLen) {
      return false;
    }
    if (outReply != nullptr) {
      std::memcpy(outReply, m_state.reply, 20);
    }
    return true;
  }

private:
  uint8_t nextSwId()
  {
    const uint8_t id = m_nextSwId;
    m_nextSwId = (m_nextSwId >= 15) ? 10 : static_cast<uint8_t>(m_nextSwId + 1);
    return id;
  }

  IOHIDDeviceRef m_device = nullptr;
  CFRunLoopRef m_runLoop = nullptr;
  bool m_opened = false;
  uint8_t m_nextSwId = 10;
  uint8_t m_inBuffer[64] = {};
  HidppTransactionState m_state;
};

class MacOSXFnKeyBackend final : public IOSXFnKeyBackend
{
public:
  bool getSystemStandardFKeys(bool &standardFKeys) override
  {
    io_connect_t conn = openHIDSystemConnect();
    if (conn == 0) {
      return false;
    }
    unsigned int fkeyMode = 0;
    IOByteCount actual = sizeof(fkeyMode);
    const kern_return_t kr = IOHIDGetParameter(conn, CFSTR(kIOHIDFKeyModeKey), sizeof(fkeyMode), &fkeyMode, &actual);
    IOServiceClose(conn);
    if (kr != KERN_SUCCESS) {
      return false;
    }
    standardFKeys = (fkeyMode != 0);
    return true;
  }

  bool setSystemStandardFKeys(bool standardFKeys) override
  {
    io_connect_t conn = openHIDSystemConnect();
    if (conn == 0) {
      return false;
    }
    unsigned int fkeyMode = standardFKeys ? 1u : 0u;
    const kern_return_t kr = IOHIDSetParameter(conn, CFSTR(kIOHIDFKeyModeKey), &fkeyMode, sizeof(fkeyMode));
    IOServiceClose(conn);
    return (kr == KERN_SUCCESS);
  }

  std::vector<LogitechFnTarget> discoverLogitechTargets() override
  {
    std::vector<LogitechFnTarget> targets;
    std::set<std::string> seenKeys;

    const uint32_t usagePages[] = {kHidppUsagePageVendor, kHidppUsagePageVendorAlt};
    for (uint32_t usagePage : usagePages) {
      ScopedCF<IOHIDManagerRef> manager(IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone));
      if (!manager) {
        continue;
      }

      auto match = createLogitechMatchDict(usagePage, false, 0, false, 0);
      IOHIDManagerSetDeviceMatching(manager.get(), match.get());
      if (IOHIDManagerOpen(manager.get(), kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
        continue;
      }

      ScopedCF<CFSetRef> devices(IOHIDManagerCopyDevices(manager.get()));
      if (devices) {
        const CFIndex count = CFSetGetCount(devices.get());
        if (count > 0) {
          std::vector<const void *> rawDevices(static_cast<size_t>(count));
          CFSetGetValues(devices.get(), rawDevices.data());
          for (const void *ptr : rawDevices) {
            auto device = static_cast<IOHIDDeviceRef>(const_cast<void *>(ptr));
            probeDevice(device, usagePage, targets, seenKeys);
          }
        }
      }

      IOHIDManagerClose(manager.get(), kIOHIDOptionsTypeNone);
    }

    return targets;
  }

  bool getLogitechStandardFKeys(const LogitechFnTarget &target, bool &standardFKeys) override
  {
    return withMatchedDevice(target, [&](ScopedHidppDeviceSession &session) {
      uint8_t reply[20] = {};
      if (target.fnFeatureId == kFeatureMultiHostFnInversion) {
        const uint8_t param[1] = {target.hostIndex};
        if (!session.request(target.deviceIndex, target.fnFeatureIdx, 0x00, param, 1, reply, kSwitchTimeoutMs, 6)) {
          return false;
        }
        // In Logitech HID++ 0x40A3, state==0 means bare F1-F12 send standard F1-F12;
        // state==1 means bare F1-F12 trigger special functions (hold Fn for F1-F12).
        standardFKeys = (reply[5] == 0);
        return true;
      }

      if (!session.request(target.deviceIndex, target.fnFeatureIdx, 0x00, nullptr, 0, reply, kSwitchTimeoutMs, 5)) {
        return false;
      }
      standardFKeys = (reply[4] == 0);
      return true;
    });
  }

  bool setLogitechStandardFKeys(const LogitechFnTarget &target, bool standardFKeys) override
  {
    return withMatchedDevice(target, [&](ScopedHidppDeviceSession &session) {
      const uint8_t desiredFnSwap = standardFKeys ? 0u : 1u;
      uint8_t reply[20] = {};
      if (target.fnFeatureId == kFeatureMultiHostFnInversion) {
        const uint8_t params[2] = {target.hostIndex, desiredFnSwap};
        if (!session.request(target.deviceIndex, target.fnFeatureIdx, 0x01, params, 2, reply, kSwitchTimeoutMs, 6)) {
          return false;
        }
        return (reply[5] == desiredFnSwap);
      }

      const uint8_t params[1] = {desiredFnSwap};
      if (!session.request(target.deviceIndex, target.fnFeatureIdx, 0x01, params, 1, reply, kSwitchTimeoutMs, 5)) {
        return false;
      }
      return (reply[4] == desiredFnSwap);
    });
  }

private:
  static io_connect_t openHIDSystemConnect()
  {
    io_service_t service = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching(kIOHIDSystemClass));
    if (service == MACH_PORT_NULL) {
      return 0;
    }
    io_connect_t conn = 0;
    const kern_return_t kr = IOServiceOpen(service, mach_task_self(), kIOHIDParamConnectType, &conn);
    IOObjectRelease(service);
    if (kr != KERN_SUCCESS) {
      return 0;
    }
    return conn;
  }

  static bool lookupFeatureIndex(
      ScopedHidppDeviceSession &session, uint8_t devIdx, uint16_t featureId, uint8_t &featureIdx
  )
  {
    const uint8_t params[2] = {static_cast<uint8_t>(featureId >> 8), static_cast<uint8_t>(featureId & 0xff)};
    uint8_t reply[20] = {};
    if (!session.request(devIdx, 0x00, 0x00, params, 2, reply, kDiscoveryTimeoutMs)) {
      return false;
    }
    if (reply[4] == 0) {
      return false;
    }
    featureIdx = reply[4];
    return true;
  }

  static std::string queryDeviceName(ScopedHidppDeviceSession &session, uint8_t devIdx)
  {
    uint8_t nameFeatIdx = 0;
    if (!lookupFeatureIndex(session, devIdx, kFeatureDeviceName, nameFeatIdx)) {
      return {};
    }
    uint8_t lenReply[20] = {};
    if (!session.request(devIdx, nameFeatIdx, 0x00, nullptr, 0, lenReply, kDiscoveryTimeoutMs)) {
      return {};
    }
    const size_t totalLen = std::min<size_t>(lenReply[4], 48);
    if (totalLen == 0) {
      return {};
    }
    std::string name;
    name.reserve(totalLen);
    for (size_t offset = 0; offset < totalLen; offset += 16) {
      const uint8_t param[1] = {static_cast<uint8_t>(offset)};
      uint8_t chunk[20] = {};
      if (!session.request(devIdx, nameFeatIdx, 0x01, param, 1, chunk, kDiscoveryTimeoutMs)) {
        break;
      }
      const size_t copyLen = std::min<size_t>(16, totalLen - offset);
      for (size_t i = 0; i < copyLen; ++i) {
        const char ch = static_cast<char>(chunk[4 + i]);
        if (ch == '\0') {
          return name;
        }
        name.push_back(ch);
      }
    }
    return name;
  }

  static void probeDevice(
      IOHIDDeviceRef device, uint32_t usagePage, std::vector<LogitechFnTarget> &targets,
      std::set<std::string> &seenKeys
  )
  {
    const uint32_t productId = getDeviceUInt32Property(device, CFSTR(kIOHIDProductIDKey));
    const int64_t locationId = getDeviceInt64Property(device, CFSTR(kIOHIDLocationIDKey));
    const std::string productName = getDeviceStringProperty(device, CFSTR(kIOHIDProductKey));

    ScopedHidppDeviceSession session(device);
    if (!session.isOpen()) {
      return;
    }

    std::vector<uint8_t> candidateIndices;
    if (isLikelyReceiver(productId, productName)) {
      candidateIndices = {1, 2, 3, 4, 5, 6};
    } else {
      candidateIndices = {0xff};
    }

    for (uint8_t devIdx : candidateIndices) {
      // HID++ 2.0 Root ping (feature 0x00, func 1) to check device presence quickly.
      const uint8_t pingParams[3] = {0x00, 0x00, 0x5a};
      uint8_t pingReply[20] = {};
      if (!session.request(devIdx, 0x00, 0x01, pingParams, 3, pingReply, kDiscoveryTimeoutMs)) {
        continue;
      }

      uint16_t fnFeatureId = 0;
      uint8_t fnFeatureIdx = 0;
      const uint16_t candidateFeatures[] = {
          kFeatureMultiHostFnInversion, kFeatureNewFnInversion, kFeatureFnInversion
      };
      for (uint16_t candidate : candidateFeatures) {
        if (lookupFeatureIndex(session, devIdx, candidate, fnFeatureIdx)) {
          fnFeatureId = candidate;
          break;
        }
      }
      if (fnFeatureId == 0) {
        continue;
      }

      uint8_t hostIndex = 0xff;
      if (fnFeatureId == kFeatureMultiHostFnInversion) {
        // Query HOSTS_INFO (0x1815) for the concrete currentHost index instead of passing 0xFF,
        // working around a firmware quirk on MX Keys S where hostIndex=0xFF ignores writes.
        uint8_t hostsFeatIdx = 0;
        if (lookupFeatureIndex(session, devIdx, kFeatureHostsInfo, hostsFeatIdx)) {
          uint8_t hostsReply[20] = {};
          if (session.request(devIdx, hostsFeatIdx, 0x00, nullptr, 0, hostsReply, kDiscoveryTimeoutMs, 8)) {
            hostIndex = hostsReply[7];
          }
        }
      }

      LogitechFnTarget target;
      target.productId = productId;
      target.locationId = locationId;
      target.usagePage = usagePage;
      target.deviceIndex = devIdx;
      target.fnFeatureId = fnFeatureId;
      target.fnFeatureIdx = fnFeatureIdx;
      target.hostIndex = hostIndex;
      target.deviceName = queryDeviceName(session, devIdx);
      if (target.deviceName.empty()) {
        target.deviceName = productName.empty() ? "Logitech Keyboard" : productName;
      }

      const std::string targetKey = target.key();
      if (seenKeys.insert(targetKey).second) {
        LOG_NOTE(
            "discovered Logitech Fn-inversion keyboard \"%s\" (pid=0x%04x dev=%u feature=0x%04x host=%u)",
            target.deviceName.c_str(), target.productId, target.deviceIndex, target.fnFeatureId, target.hostIndex
        );
        targets.push_back(std::move(target));
      }
    }
  }

  template <typename Fn> bool withMatchedDevice(const LogitechFnTarget &target, Fn &&fn)
  {
    ScopedCF<IOHIDManagerRef> manager(IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone));
    if (!manager) {
      return false;
    }

    auto match = createLogitechMatchDict(
        target.usagePage, true, target.productId, target.locationId != 0, target.locationId
    );
    IOHIDManagerSetDeviceMatching(manager.get(), match.get());
    if (IOHIDManagerOpen(manager.get(), kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
      return false;
    }

    bool ok = false;
    ScopedCF<CFSetRef> devices(IOHIDManagerCopyDevices(manager.get()));
    if (devices) {
      const CFIndex count = CFSetGetCount(devices.get());
      if (count > 0) {
        std::vector<const void *> rawDevices(static_cast<size_t>(count));
        CFSetGetValues(devices.get(), rawDevices.data());
        for (const void *ptr : rawDevices) {
          auto device = static_cast<IOHIDDeviceRef>(const_cast<void *>(ptr));
          ScopedHidppDeviceSession session(device);
          if (session.isOpen() && fn(session)) {
            ok = true;
            break;
          }
        }
      }
    }

    IOHIDManagerClose(manager.get(), kIOHIDOptionsTypeNone);
    return ok;
  }
};

} // namespace

std::string LogitechFnTarget::key() const
{
  char buf[128];
  std::snprintf(
      buf, sizeof(buf), "%04x:%016llx:%04x:%u:%04x", productId, static_cast<unsigned long long>(locationId), usagePage,
      static_cast<unsigned>(deviceIndex), static_cast<unsigned>(fnFeatureId)
  );
  return std::string(buf);
}

bool OSXFnKeyController::parseEnabledEnvValue(const char *value)
{
  if (value == nullptr || *value == '\0') {
    return true;
  }
  const std::string lower = toLowerTrimmed(value);
  if (lower.empty()) {
    return true;
  }
  if (lower == "0" || lower == "false" || lower == "no" || lower == "off") {
    return false;
  }
  return true;
}

bool OSXFnKeyController::isEnabledFromEnv()
{
  return parseEnabledEnvValue(std::getenv("DESKFLOW_OSX_STANDARD_FKEYS_ON_REMOTE"));
}

OSXFnKeyController::OSXFnKeyController() : OSXFnKeyController(std::make_unique<MacOSXFnKeyBackend>()) {}

OSXFnKeyController::OSXFnKeyController(
    std::unique_ptr<IOSXFnKeyBackend> backend, std::chrono::milliseconds retryCooldown
)
    : m_backend(std::move(backend)),
      m_retryCooldown(retryCooldown),
      m_worker(&OSXFnKeyController::workerLoop, this)
{
}

OSXFnKeyController::~OSXFnKeyController()
{
  restoreAndWait();
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stop = true;
  }
  m_cv.notify_all();
  if (m_worker.joinable()) {
    m_worker.join();
  }
}

void OSXFnKeyController::warmUpAsync(bool invalidateCache)
{
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_warmUpRequested = true;
    if (invalidateCache) {
      m_warmUpInvalidate = true;
    }
  }
  m_cv.notify_all();
}

void OSXFnKeyController::setRemoteScreenActive(bool remoteActive)
{
  if (!remoteActive) {
    m_needsRetry.store(false, std::memory_order_relaxed);
  }
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_desiredRemote = remoteActive;
    m_retryRequested = false;
    if (!remoteActive) {
      m_lastRetryDispatch = {};
    }
  }
  m_cv.notify_all();
}

void OSXFnKeyController::retryIfNeeded()
{
  if (!m_needsRetry.load(std::memory_order_relaxed)) {
    return;
  }
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_desiredRemote || !m_needsRetry.load(std::memory_order_relaxed)) {
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (m_lastRetryDispatch.time_since_epoch().count() != 0 && (now - m_lastRetryDispatch) < m_retryCooldown) {
    return;
  }
  m_lastRetryDispatch = now;
  m_retryRequested = true;
  m_cv.notify_all();
}

void OSXFnKeyController::restoreAndWait()
{
  m_needsRetry.store(false, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_desiredRemote = false;
    m_warmUpRequested = false;
    m_warmUpInvalidate = false;
    m_retryRequested = false;
    m_lastRetryDispatch = {};
  }
  m_cv.notify_all();
  waitUntilIdle();
}

void OSXFnKeyController::waitUntilIdle()
{
  std::unique_lock<std::mutex> lock(m_mutex);
  m_idleCv.wait(lock, [this] {
    return !m_busy && !m_warmUpRequested && !m_retryRequested && (m_desiredRemote == m_appliedRemote);
  });
}

void OSXFnKeyController::workerLoop()
{
  while (true) {
    bool doWarmUp = false;
    bool doWarmUpInvalidate = false;
    bool doTransition = false;
    bool desiredRemote = false;
    bool doRetry = false;

    {
      std::unique_lock<std::mutex> lock(m_mutex);
      m_busy = false;
      m_idleCv.notify_all();

      m_cv.wait(lock, [this] {
        return m_stop || m_warmUpRequested || (m_desiredRemote != m_appliedRemote) ||
               (m_retryRequested && m_desiredRemote);
      });

      if (m_stop) {
        if (!m_appliedRemote && !m_desiredRemote) {
          break;
        }
        m_desiredRemote = false;
        m_warmUpRequested = false;
        m_warmUpInvalidate = false;
        m_retryRequested = false;
      }

      m_busy = true;
      if (m_desiredRemote != m_appliedRemote) {
        doTransition = true;
        desiredRemote = m_desiredRemote;
        m_retryRequested = false;
      } else if (m_warmUpRequested) {
        doWarmUp = true;
        doWarmUpInvalidate = m_warmUpInvalidate;
        m_warmUpRequested = false;
        m_warmUpInvalidate = false;
      } else if (m_retryRequested && m_desiredRemote) {
        doRetry = true;
        m_retryRequested = false;
      }
    }

    if (doTransition) {
      bool anyFailure = false;
      if (desiredRemote) {
        anyFailure = applyRemoteStandardFKeys(false);
      } else {
        restoreLocalFKeys();
      }
      std::lock_guard<std::mutex> lock(m_mutex);
      m_appliedRemote = desiredRemote;
      m_needsRetry.store(desiredRemote && anyFailure && m_desiredRemote, std::memory_order_relaxed);
    } else if (doWarmUp) {
      handleWarmUp(doWarmUpInvalidate);
    } else if (doRetry) {
      const bool anyFailure = applyRemoteStandardFKeys(true);
      std::lock_guard<std::mutex> lock(m_mutex);
      m_needsRetry.store(anyFailure && m_desiredRemote, std::memory_order_relaxed);
    }
  }
}

void OSXFnKeyController::handleWarmUp(bool invalidateCache)
{
  ensureLogitechTargets(invalidateCache);
}

void OSXFnKeyController::ensureLogitechTargets(bool forceRediscover)
{
  if (!m_backend) {
    return;
  }
  if (!forceRediscover && m_targetsDiscovered) {
    if (!m_logiTargets.empty()) {
      return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (m_lastEmptyDiscovery.time_since_epoch().count() != 0 &&
        (now - m_lastEmptyDiscovery) < kEmptyRediscoveryCooldown) {
      return;
    }
  }

  m_logiTargets = m_backend->discoverLogitechTargets();
  m_targetsDiscovered = true;
  if (!m_logiTargets.empty()) {
    m_everHadLogitechTargets = true;
  } else {
    m_lastEmptyDiscovery = std::chrono::steady_clock::now();
  }
}

bool OSXFnKeyController::applyRemoteStandardFKeys(bool isRetry)
{
  if (!m_backend) {
    return false;
  }

  bool anyFailure = false;

  // 1. Apple built-in / macOS HIDFKeyMode
  if (!m_hasSavedSystemState || !m_overrodeSystemState) {
    bool currentSystemStandard = false;
    if (m_backend->getSystemStandardFKeys(currentSystemStandard)) {
      if (!m_hasSavedSystemState) {
        m_savedSystemStandardFKeys = currentSystemStandard;
        m_hasSavedSystemState = true;
      }
      if (!currentSystemStandard) {
        if (m_backend->setSystemStandardFKeys(true)) {
          m_overrodeSystemState = true;
          LOG_DEBUG("switched macOS HIDFKeyMode to standard F1-F12 for remote screen");
        } else {
          LOG_WARN("failed to switch macOS HIDFKeyMode to standard F1-F12");
          anyFailure = true;
        }
      }
    } else {
      LOG_DEBUG("unable to read macOS HIDFKeyMode");
    }
  }

  // 2. Logitech HID++ 2.0 keyboards
  const bool wasDiscoveredBefore = m_targetsDiscovered && !m_logiTargets.empty();
  ensureLogitechTargets(isRetry && m_logiTargets.empty());

  auto applyToTargets = [&](bool &hadFailure) {
    hadFailure = false;
    for (const auto &target : m_logiTargets) {
      const std::string targetKey = target.key();
      auto existing = m_savedLogiStates.find(targetKey);
      if (existing != m_savedLogiStates.end() && existing->second.overrode) {
        continue;
      }

      bool currentStandard = false;
      if (!m_backend->getLogitechStandardFKeys(target, currentStandard)) {
        hadFailure = true;
        continue;
      }

      if (existing == m_savedLogiStates.end()) {
        SavedLogitechState saved;
        saved.target = target;
        saved.savedStandardFKeys = currentStandard;
        saved.overrode = false;
        existing = m_savedLogiStates.emplace(targetKey, std::move(saved)).first;
      }

      if (!currentStandard) {
        if (m_backend->setLogitechStandardFKeys(target, true)) {
          existing->second.overrode = true;
          LOG_DEBUG(
              "switched Logitech keyboard \"%s\" to standard F1-F12 for remote screen", target.deviceName.c_str()
          );
        } else {
          hadFailure = true;
        }
      }
    }
  };

  bool logiFailed = false;
  applyToTargets(logiFailed);

  // If a previously cached target failed (e.g. receiver replugged or wireless keyboard asleep),
  // rediscover once. If rediscovery returns empty while we previously had a Logitech keyboard,
  // keep logiFailed=true so key activity retries once the wireless keyboard wakes up.
  if (logiFailed && wasDiscoveredBefore) {
    LOG_DEBUG("re-discovering Logitech Fn-inversion keyboards after transient failure");
    ensureLogitechTargets(true);
    if (m_logiTargets.empty()) {
      logiFailed = true;
    } else {
      applyToTargets(logiFailed);
    }
  } else if (m_logiTargets.empty() && m_everHadLogitechTargets) {
    logiFailed = true;
  }

  if (logiFailed) {
    LOG_WARN("failed to switch one or more Logitech keyboards to standard F1-F12; will retry on key activity");
    anyFailure = true;
  }

  return anyFailure;
}

void OSXFnKeyController::restoreLocalFKeys()
{
  m_needsRetry.store(false, std::memory_order_relaxed);

  if (!m_backend) {
    return;
  }

  // 1. Restore macOS HIDFKeyMode only if we overrode it.
  if (m_hasSavedSystemState && m_overrodeSystemState) {
    if (m_backend->setSystemStandardFKeys(m_savedSystemStandardFKeys)) {
      LOG_DEBUG(
          "restored macOS HIDFKeyMode to %s", m_savedSystemStandardFKeys ? "standard F1-F12" : "special feature keys"
      );
    } else {
      LOG_WARN("failed to restore macOS HIDFKeyMode");
    }
  }
  m_hasSavedSystemState = false;
  m_savedSystemStandardFKeys = false;
  m_overrodeSystemState = false;

  // 2. Restore Logitech keyboards only if we overrode them.
  bool anyLogiRestoreFailed = false;
  std::vector<SavedLogitechState> failedRestores;
  for (const auto &entry : m_savedLogiStates) {
    const auto &saved = entry.second;
    if (!saved.overrode) {
      continue;
    }
    if (m_backend->setLogitechStandardFKeys(saved.target, saved.savedStandardFKeys)) {
      LOG_DEBUG(
          "restored Logitech keyboard \"%s\" to %s", saved.target.deviceName.c_str(),
          saved.savedStandardFKeys ? "standard F1-F12" : "special feature keys"
      );
    } else {
      anyLogiRestoreFailed = true;
      failedRestores.push_back(saved);
    }
  }

  if (anyLogiRestoreFailed) {
    ensureLogitechTargets(true);
    for (const auto &saved : failedRestores) {
      for (const auto &fresh : m_logiTargets) {
        if (fresh.productId == saved.target.productId && fresh.deviceIndex == saved.target.deviceIndex &&
            fresh.fnFeatureId == saved.target.fnFeatureId) {
          if (m_backend->setLogitechStandardFKeys(fresh, saved.savedStandardFKeys)) {
            LOG_DEBUG("restored Logitech keyboard \"%s\" after rediscovery", fresh.deviceName.c_str());
          } else {
            LOG_WARN("failed to restore Logitech keyboard \"%s\"", fresh.deviceName.c_str());
          }
          break;
        }
      }
    }
  }

  m_savedLogiStates.clear();
}

#pragma clang diagnostic pop
