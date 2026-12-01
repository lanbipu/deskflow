/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QTemporaryDir>
#include <QTest>

class SettingsDialogTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void cleanupTestCase();
  void defaultHideTrayIconState();
  void toggleHideTrayIconUpdatesControlsAndCloseToTray();
  void cancelDoesNotPersistHideTrayIcon();
  void loadExistingHideTrayIconDoesNotOverrideCloseToTray();

private:
  QTemporaryDir m_tempDir;
  bool m_createdDummyCoreBinary = false;
  QString m_dummyCoreBinaryPath;
};
