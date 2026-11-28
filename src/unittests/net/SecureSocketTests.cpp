/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SecureSocketTests.h"

#include "arch/Arch.h"
#include "base/Event.h"
#include "base/EventQueue.h"
#include "base/Log.h"
#include "common/Settings.h"
#include "net/NetworkAddress.h"
#include "net/SecureSocket.h"
#include "net/SecureUtils.h"
#include "net/SocketMultiplexer.h"

#include <QTcpServer>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

void SecureSocketTests::destroyDuringStalledHandshakeDoesNotDeadlock()
{
  QTemporaryDir tempDir;
  QVERIFY(tempDir.isValid());

  Settings::setSettingsFile(tempDir.filePath(QStringLiteral("Deskflow.conf")));
  Settings::setStateFile(tempDir.filePath(QStringLiteral("Deskflow.state")));

  const QString certPath = tempDir.filePath(QStringLiteral("test.pem"));
  deskflow::generatePemSelfSignedCert(certPath, 2048);
  Settings::setValue(Settings::Security::Certificate, certPath);
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("test-client"));

  // A TCP listener that completes the TCP 3-way handshake in the kernel backlog
  // but never speaks TLS, reproducing a stalled/unresponsive server.
  QTcpServer silentServer;
  QVERIFY(silentServer.listen(QHostAddress::LocalHost, 0));

  Arch arch;
  arch.init();
  Log log;

  for (int attempt = 0; attempt < 5; ++attempt) {
    EventQueue events;
    SocketMultiplexer multiplexer;

    auto socket = std::make_unique<SecureSocket>(
        &events, &multiplexer, IArchNetwork::AddressFamily::INet, SecurityLevel::PeerAuth
    );
    socket->initSsl(false);

    NetworkAddress addr("127.0.0.1", silentServer.serverPort());
    addr.resolve();

    // Stop the event loop shortly after TCP connects so SecureSocket::handleTCPConnected()
    // has already registered SecureSocket::serviceConnect() on the multiplexer thread.
    EventQueueTimer *stopTimer = events.newOneShotTimer(0.15, nullptr);
    events.addHandler(EventTypes::Timer, stopTimer, [&events](const auto &) {
      events.addEvent(Event(EventTypes::Quit));
    });

    socket->connect(addr);
    events.loop();

    events.removeHandler(EventTypes::Timer, stopTimer);
    events.deleteTimer(stopTimer);

    // Give SocketMultiplexer::serviceThread time to actively spin inside serviceConnect().
    std::this_thread::sleep_for(std::chrono::milliseconds(40));

    // Destroying SecureSocket on the Arch-registered main thread invokes
    // freeSSL() -> setJob(nullptr) + ssl_mutex_. Before the lock-ordering fix,
    // this deadlocked against serviceConnect() on SocketMultiplexer::serviceThread.
    std::atomic<bool> destroyed{false};
    std::thread watchdog([&destroyed]() {
      for (int i = 0; i < 300; ++i) {
        if (destroyed.load(std::memory_order_acquire)) {
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      qFatal("SecureSocket destruction deadlocked during stalled TLS handshake");
    });

    socket.reset();
    destroyed.store(true, std::memory_order_release);
    watchdog.join();
  }
}

QTEST_MAIN(SecureSocketTests)
