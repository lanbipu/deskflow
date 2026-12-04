# AGENTS.md

本仓库是 `deskflow/deskflow`（基于 `v1.26.0`）的个人定制 Fork（`origin`: `lanbipu/deskflow`，`upstream`: `deskflow/deskflow`），用于本机 macOS Server 与 Windows Client 之间的键鼠跨屏协同。

> 注意：请勿直接向 `upstream`（`deskflow/deskflow`）提交 PR、Issue 或评论。

## 当前运行拓扑与环境

- **Server（macOS）**：`lanbipudeMacBook-Pro.local`（`/Applications/Deskflow.app`）
  - 主显示器：`LG TV SSCR2`（`0,0 2560x1440`）
  - 左侧副显示器：`ROG PG279Q`（`-1600,319 1600x900`）
- **Client（Windows）**：`lanPC`（`192.168.10.20`，在 Deskflow 中位于 Mac 的 `left` 侧）
- **本机配置与自启**：
  - GUI / Server 配置：`~/Library/Deskflow/Deskflow.conf`、`~/Library/Deskflow/deskflow-server.conf`（已设置 `clipboardSharing=false`，改用其他剪贴板同步 App）
  - 自启与环境变量：`~/Library/LaunchAgents/org.deskflow.deskflow.autostart.plist`
    - `DESKFLOW_MOUSE_ADJUSTMENT=1.5`
    - `DESKFLOW_WHEEL_ADJUSTMENT=0.5`
    - `DESKFLOW_OSX_IGNORE_DISPLAYS=left`

---

## 本 Fork 定制改动记录

### 1. macOS 副屏屏蔽（Deskflow 内屏蔽指定/方向副屏）

- **背景**：Mac 左侧接了副屏（`ROG PG279Q`），同时 Windows（`lanPC`）也配置在 Mac 左侧。原版 `OSXScreen::updateScreenShape()` 会合并所有活跃显示器矩形，导致鼠标必须先滑过 Mac 左侧副屏才能到达 Windows，返回时也会落回 Mac 左侧副屏。
- **改动文件**：
  - `src/lib/platform/OSXScreen.mm`（`OSXScreen::updateScreenShape()` 及辅助过滤函数）
  - `src/lib/server/Server.cpp`（`Server::onMouseMovePrimary()`）
- **支持环境变量**：
  - `DESKFLOW_OSX_IGNORE_DISPLAYS`：逗号分隔的屏蔽规则（忽略大小写、自动 trim），支持以下匹配方式：
    - 相对主屏方向：`left`、`right`、`top`、`bottom`
    - 全部副屏：`secondary`、`non-main`
    - 显示器数字 ID：`CGDirectDisplayID`（如 `3`）
    - 显示器本地化名称子串：`NSScreen.localizedName`（如 `ROG PG279Q`）
  - `DESKFLOW_OSX_MAIN_DISPLAY_ONLY`：设为 `1` / `true` / `yes` / `on` 时仅使用主显示器 `CGMainDisplayID()`。
- **行为与安全保障**：
  - 主显示器（`CGMainDisplayID()`）永远不会被排除，且在显示配置变更 / 休眠唤醒回调（`displayReconfigurationCallback`）时自动重新计算过滤后的区域。
  - 仅在过滤启用时通过 `LOG_NOTE` 输出被忽略的显示器及最终 `origin/size`，方便在 Deskflow 日志栏核对。
  - 在 `Server::onMouseMovePrimary()` 中，如果 OS 光标快速滑入被屏蔽的物理副屏导致坐标超出 Deskflow 报告的 `[ax, ax+aw-1] × [ay, ay+ah-1]`，会先将坐标收敛到有效边界再计算相邻屏幕切入点，保证切入 Windows 时紧贴右边缘且纵坐标比例落在 `[0, 1)`。
  - macOS 系统本身保留该副屏：当 `lanPC` 未连接、停止 Deskflow、或启用「锁定光标到当前屏幕」（如 Scroll Lock）时，鼠标仍可正常进入 Mac 左侧副屏。

### 2. macOS 休眠唤醒 Event Tap 修复

- **改动文件**：`src/lib/platform/OSXScreen.mm`（`enable()`、`disable()`、`handleCGInputEvent()`）
- **改动内容**：
  - 将 Quartz Event Tap 的 `CFRunLoopSourceRef` 明确挂载/移除到 `CFRunLoopGetMain()` 并调用 `CFRunLoopWakeUp()`，避免休眠唤醒后从 EventQueue 工作线程调用 `enable()` 时挂载到错误 RunLoop。
  - `disable()` 中主动 invalidate `CFRunLoopSourceRef` 与 `CFMachPortRef`，避免悬空回调；`kCGEventTapDisabledByTimeout` 分支补充 `m_eventTapPort` 判空保护。

### 3. macOS 中文输入法标点跨屏修复（优先 ASCII-capable 键盘布局）

- **背景**：macOS 服务端处于系统自带简体拼音输入法（`com.apple.inputmethod.SCIM.ITABC`）时，底层布局 `com.apple.keylayout.PinyinKeyboard` 会将 `Shift + -` 等物理按键翻译为中文全角标点（如两个 `U+2014` `——` 而非 ASCII 下划线 `U+005F` `_`），Windows 客户端 `ToUnicodeEx()` 映射表中不存在这些 Unicode 字符导致按键被静默丢弃。
- **改动文件**：`src/lib/platform/OSXKeyState.cpp`（`OSXKeyState::mapKeyFromEvent()`）
- **改动内容**：
  - 优先使用 `TISCopyCurrentASCIICapableKeyboardLayoutInputSource()`（如 `com.apple.keylayout.ABC`）进行 `UCKeyTranslate()`，仅当其为空或缺少 `kTISPropertyUnicodeKeyLayoutData` 时回退到 `TISCopyCurrentKeyboardLayoutInputSource()`，并补充 `CFDataRef` 判空保护。
  - 发往 Windows 客户端的始终是标准 ASCII 键义（由客户端自身输入法决定英文/中文标点），同时不影响 macOS 本机的中文输入法使用。

### 4. 鼠标速度与滚轮缩放（历史定制提交）

- `DESKFLOW_MOUSE_ADJUSTMENT`（上游已有，位于 `src/lib/server/Server.cpp::onMouseMoveSecondary()`）：服务端缩放发往副屏的鼠标移动增量（当前本机设为 `1.5`）。
- `DESKFLOW_WHEEL_ADJUSTMENT`（commit `1b849a047`，`src/lib/server/Server.cpp::onMouseWheel()`）：服务端缩放发往副屏的滚轮增量（当前本机设为 `0.5`）。
- `DESKFLOW_MOUSE_RELATIVE_FACTOR`（commits `9beffeace`、`e688ef74e`，`src/lib/platform/MSWindowsDesks.cpp::deskMouseRelativeMove()` 与 `src/lib/server/Server.cpp::onMouseMoveSecondary()`）：Windows 客户端相对鼠标模式增量缩放，计划文档见 `docs/superpowers/plans/2026-05-08-deskflow-mouse-multiplier.md`。

### 5. macOS 优雅退出与跨平台 TLS 握手超时死锁修复

- **背景**：macOS 服务端收到 `SIGTERM` 时会进入“事件循环已退出但 Cocoa 主循环未唤醒、`24800` 监听端口不关闭”的半死僵尸态；且退出后 `ServerApp::closeServer()` 的事件循环会被 `OSXEventQueueBuffer::addEvent()` 派发到已停止消费的 `dispatch_get_main_queue()` 再次死锁。此时 Windows 客户端连入该僵尸端口后在 2 秒 TLS 超时销毁 socket 时，会撞上 `SecureSocket::freeSSL()` 与 `SocketMultiplexer::serviceThread()` 的 AB-BA 死锁，导致客户端永久停止自动重连。
- **改动文件**：
  - `src/lib/platform/OSXCocoaApp.m`（`stopCocoaLoop()`）：切回主队列 `dispatch_async(dispatch_get_main_queue(), ...)` 停止 `NSApp` 并投递 `NSEventTypeApplicationDefined` 唤醒 `[NSApp run]`。
  - `src/lib/platform/OSXEventQueueBuffer.{h,cpp}`（`addEvent()`、`waitForEvent()`）：移除无意义的 `dispatch_async(dispatch_get_main_queue(), ...)` 包装，直接在 `m_mutex` 下入队并唤醒 `m_cond`，并正确处理 `timeout < 0` 无限等待。
  - `src/lib/deskflow/ServerApp.cpp`（`closeServer()`）：先注册 `ServerDisconnected` 处理器再调用 `server->disconnect()`，避免无客户端时丢失事件白等超时。
  - `src/lib/net/SecureSocket.{h,cpp}`（`freeSSL()`、`secureConnect()`、`secureAccept()`、`loadCertificate()`、`handleTCPConnected()`）：将 `m_fatal`/`m_secureReady` 改为 `std::atomic<bool>`，在 `freeSSL()` 中先标记 fatal、注销 `DataSocketConnected` 回调并执行 `setJob(nullptr)` 摘除多路复用器，再获取 `ssl_mutex_` 释放 SSL 资源，统一锁序消除 AB-BA 死锁。
  - `src/lib/client/Client.cpp`（`cleanupConnecting()`）：补充注销 `DataSocketSecureConnected` 回调。
  - `src/unittests/net/SecureSocketTests.{h,cpp}`、`src/unittests/net/CMakeLists.txt`：新增针对 TLS 握手阻塞期间销毁 `SecureSocket` 的防死锁回归单测。

### 6. 隐藏菜单栏 / 托盘图标（静默后台运行）与 macOS 再次打开唤出窗口

- **背景**：希望在 Deskflow 后台运行时能够隐藏 macOS 顶部菜单栏图标（及其他平台系统托盘图标），同时在窗口与菜单栏图标均隐藏时，仍能通过“应用程序”/聚焦搜索 (Spotlight) 或再次打开应用唤出主窗口。
- **改动文件**：
  - `src/lib/common/Settings.h`：新增 `Settings::Gui::HideTrayIcon`（`gui/hideTrayIcon`，默认 `false`），加入 `m_validKeys` 与 `m_defaultFalseValues`。
  - `src/lib/gui/dialogs/SettingsDialog.{ui,h,cpp}`：在 **偏好设置 → 常规 → 应用** 中新增「隐藏菜单栏图标（在后台运行）」（非 macOS 为「隐藏托盘图标（在后台运行）」）开关；勾选时自动勾选「窗口关闭时让应用在通知区域运行」以保证关闭窗口后继续后台运行，并置灰「托盘图标样式」选项。
  - `src/lib/gui/MainWindow.{h,cpp}`：新增 `updateTrayIconVisibility()` 与菜单栏/托盘菜单项「隐藏菜单栏图标」（`m_actionHideTrayIcon`，以 `Qt::QueuedConnection` 触发避免 Cocoa `NSMenu` 回调重入）；根据 `gui/hideTrayIcon` 实时隐藏/恢复托盘图标；同时排空 `m_guiDupeChecker` 挂起连接。
  - `src/lib/gui/OSXHelpers.{h,mm}`：优化 `forceAppActive()`（先切回 `NSApplicationActivationPolicyRegular`、`unhide:` 再激活），并新增 `registerOSXReopenHandler()` / `unregisterOSXReopenHandler()` 监听 `kCoreEventClass`/`kAEReopenApplication`（含 `NSApplicationDidFinishLaunchingNotification` 后重注册），确保在无 Dock 图标且无菜单栏图标的后台状态下通过聚焦搜索/访达/启动台重新打开 Deskflow 时可立即唤出主窗口。
  - `src/lib/gui/Messages.cpp`：当隐藏图标开启时更新关闭窗口提醒文案，告知用户如何重新唤出窗口。
  - `translations/deskflow_*.ts`：更新翻译词条并补全 `translations/deskflow_zh_CN.ts` 中文翻译。
  - `src/unittests/gui/SettingsDialogTests.{h,cpp}`、`src/unittests/gui/CMakeLists.txt`：新增设置弹窗开关联动与持久化单测。

### 7. macOS 服务端区分左右修饰键（Right Command / Right Option / Right Shift / Right Control）

- **背景**：原版 `OSXKeyState::handleModifierKeys()` 仅依赖设备无关掩码，将左右 Command/Option/Shift/Control 全部硬编码发送为左侧键（如左右 Command 均发 `kKeySuper_L`），导致配置 `lanPC` 修饰键映射（`super = alt`、`alt = super`）后，右侧 Command 只能映射为 Windows 左 Alt（`VK_LMENU`）而无法触发右 Alt（`VK_RMENU`），且同时按住左右修饰键再松开其一时状态跟踪不准确。
- **改动文件**：
  - `src/lib/platform/OSXKeyState.{h,cpp}`：新增 `handleModifierKeys(target, oldMask, newMask, virtualKey, macMask)` 重载，依据 `CGEventFlags` 的设备左右位（`NX_DEVICEL*` / `NX_DEVICER*`，无设备位时回退到 `virtualKey`）分别以独立 `KeyButton` 与 `kKey*_L`/`kKey*_R` 发送左右 Shift/Control/Option/Command 按下与松开事件。
  - `src/lib/platform/OSXScreen.mm`（`onKey()`）：在 `kCGEventFlagsChanged` 分支透传 `virtualKey` 与 `macMask`。
  - `src/unittests/platform/OSXKeyStateTests.{h,cpp}`：新增 `handleModifierKeys_leftAndRightSides()` 单测，覆盖右侧 Command/Option/Shift/Control、左右同时按下再交替释放、无设备位合成事件回退以及 `m_mask` 失步恢复。
- **本机配套配置**：`~/Library/Deskflow/Deskflow.conf` 与 `~/Library/Deskflow/deskflow-server.conf` 中 `lanPC` 已配置 `super = alt`、`alt = super`，使空格左右 `Alt / Command` 键分别映射为 Windows 左 Alt 与右 Alt，左侧 `Start / Option` 映射为 Windows 键。

---

## macOS 本地构建、测试与部署说明

1. **编译**：
   ```bash
   cmake --build build --parallel
   ```
2. **临时隔离冒烟测试**（不影响运行中的 24800 端口服务端）：
   - 使用 `build/bin/Deskflow.app/Contents/MacOS/deskflow-core server --new-instance -s <temp.conf>`，在临时配置中指定备用端口和 `log/level=5`（DEBUG）即可验证启动日志与屏幕矩形过滤结果。
3. **打包与更新 `/Applications/Deskflow.app` 注意事项**：
   - 执行 `rm -rf build/install_stage && cmake --install build --prefix build/install_stage` 会触发 `macdeployqt`。
   - **已知坑点**：本机 `macdeployqt` 无法自动解析 `QtSvg.framework` / `libqsvg.dylib`，且不会自动改写 `deskflow-core` 对 `/opt/homebrew/opt/qtbase/lib/Qt{Core,Network}.framework` 的链接路径。
   - 因此部署时应**先 `rm -f` 再复制**（避免 Apple Silicon 复用旧 vnode 导致内核 `cs_blob` 签名缓存失效）原地更新 `/Applications/Deskflow.app/Contents/MacOS/{Deskflow,deskflow-core}`（保留现有 `Contents/Frameworks/QtSvg.framework` 与 `Contents/PlugIns/imageformats/libqsvg.dylib`），并用 `install_name_tool` 将 `deskflow-core` 的 `QtCore` / `QtNetwork` 改为 `@loader_path/../Frameworks/...`：
     ```bash
     install_name_tool \
       -change /opt/homebrew/opt/qtbase/lib/QtNetwork.framework/Versions/A/QtNetwork @loader_path/../Frameworks/QtNetwork.framework/Versions/A/QtNetwork \
       -change /opt/homebrew/opt/qtbase/lib/QtCore.framework/Versions/A/QtCore @loader_path/../Frameworks/QtCore.framework/Versions/A/QtCore \
       /Applications/Deskflow.app/Contents/MacOS/deskflow-core
     codesign --force --sign - /Applications/Deskflow.app/Contents/MacOS/deskflow-core
     codesign --force --sign - /Applications/Deskflow.app/Contents/MacOS/Deskflow
     codesign --force --sign - /Applications/Deskflow.app
     codesign --verify --deep --strict /Applications/Deskflow.app
     ```
   - ad-hoc 重签会改变 `/Applications/Deskflow.app` 的 `cdhash`，首次启动如因 `kTCCServiceAccessibility` 退出，需在 **系统设置 → 隐私与安全性 → 辅助功能** 中将 Deskflow 关闭再重新开启（或移除后重新添加），再启动 App。
   - 更新环境变量后使用 `launchctl setenv ...` 并同步写入 `~/Library/LaunchAgents/org.deskflow.deskflow.autostart.plist`，再重启 `/Applications/Deskflow.app`。
