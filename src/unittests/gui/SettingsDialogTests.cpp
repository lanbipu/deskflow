/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SettingsDialogTests.h"

#include "common/Constants.h"
#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/core/CoreProcess.h"
#include "gui/dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>

using deskflow::gui::CoreProcess;

void SettingsDialogTests::initTestCase()
{
  QVERIFY(m_tempDir.isValid());
  Settings::setSettingsFile(m_tempDir.filePath(QStringLiteral("Deskflow.conf")));
  Settings::setStateFile(m_tempDir.filePath(QStringLiteral("Deskflow.state")));

  m_dummyCoreBinaryPath = QStringLiteral("%1/%2").arg(QCoreApplication::applicationDirPath(), kCoreBinName);
  if (!QFile::exists(m_dummyCoreBinaryPath)) {
    QFile dummyCore(m_dummyCoreBinaryPath);
    QVERIFY(dummyCore.open(QIODevice::WriteOnly));
    dummyCore.close();
    m_createdDummyCoreBinary = true;
  }
}

void SettingsDialogTests::cleanupTestCase()
{
  if (m_createdDummyCoreBinary && !m_dummyCoreBinaryPath.isEmpty()) {
    QFile::remove(m_dummyCoreBinaryPath);
  }
}

void SettingsDialogTests::defaultHideTrayIconState()
{
  QCOMPARE(Settings::value(Settings::Gui::HideTrayIcon).toBool(), false);
  QCOMPARE(Settings::value(Settings::Gui::CloseToTray).toBool(), true);

  ServerConfig serverConfig;
  CoreProcess coreProcess(serverConfig);
  SettingsDialog dialog(nullptr, serverConfig, coreProcess);

  auto *cbHideTrayIcon = dialog.findChild<QCheckBox *>(QStringLiteral("cbHideTrayIcon"));
  auto *cbCloseToTray = dialog.findChild<QCheckBox *>(QStringLiteral("cbCloseToTray"));
  auto *lblTrayIconStyle = dialog.findChild<QLabel *>(QStringLiteral("lblTrayIconStyle"));
  auto *rbIconColorful = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconColorful"));
  auto *rbIconMono = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconMono"));

  QVERIFY(cbHideTrayIcon != nullptr);
  QVERIFY(cbCloseToTray != nullptr);
  QVERIFY(lblTrayIconStyle != nullptr);
  QVERIFY(rbIconColorful != nullptr);
  QVERIFY(rbIconMono != nullptr);

  QVERIFY(!cbHideTrayIcon->isChecked());
  QVERIFY(cbCloseToTray->isChecked());
  QVERIFY(lblTrayIconStyle->isEnabled());
  QVERIFY(rbIconColorful->isEnabled());
  QVERIFY(rbIconMono->isEnabled());
}

void SettingsDialogTests::toggleHideTrayIconUpdatesControlsAndCloseToTray()
{
  Settings::setValue(Settings::Gui::HideTrayIcon, false);
  Settings::setValue(Settings::Gui::CloseToTray, false);

  ServerConfig serverConfig;
  CoreProcess coreProcess(serverConfig);
  SettingsDialog dialog(nullptr, serverConfig, coreProcess);

  auto *cbHideTrayIcon = dialog.findChild<QCheckBox *>(QStringLiteral("cbHideTrayIcon"));
  auto *cbCloseToTray = dialog.findChild<QCheckBox *>(QStringLiteral("cbCloseToTray"));
  auto *lblTrayIconStyle = dialog.findChild<QLabel *>(QStringLiteral("lblTrayIconStyle"));
  auto *rbIconColorful = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconColorful"));
  auto *rbIconMono = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconMono"));
  auto *buttonBox = dialog.findChild<QDialogButtonBox *>(QStringLiteral("buttonBox"));

  QVERIFY(cbHideTrayIcon != nullptr);
  QVERIFY(cbCloseToTray != nullptr);
  QVERIFY(buttonBox != nullptr);
  QVERIFY(!cbCloseToTray->isChecked());

  cbHideTrayIcon->setChecked(true);
  QVERIFY(cbCloseToTray->isChecked());
  QVERIFY(!lblTrayIconStyle->isEnabled());
  QVERIFY(!rbIconColorful->isEnabled());
  QVERIFY(!rbIconMono->isEnabled());

  cbHideTrayIcon->setChecked(false);
  QVERIFY(lblTrayIconStyle->isEnabled());
  QVERIFY(rbIconColorful->isEnabled());
  QVERIFY(rbIconMono->isEnabled());

  cbHideTrayIcon->setChecked(true);
  auto *saveButton = buttonBox->button(QDialogButtonBox::Save);
  QVERIFY(saveButton != nullptr);
  saveButton->click();

  QVERIFY(Settings::value(Settings::Gui::HideTrayIcon).toBool());
  QVERIFY(Settings::value(Settings::Gui::CloseToTray).toBool());
}

void SettingsDialogTests::cancelDoesNotPersistHideTrayIcon()
{
  Settings::setValue(Settings::Gui::HideTrayIcon, false);
  Settings::setValue(Settings::Gui::CloseToTray, false);

  ServerConfig serverConfig;
  CoreProcess coreProcess(serverConfig);
  SettingsDialog dialog(nullptr, serverConfig, coreProcess);

  auto *cbHideTrayIcon = dialog.findChild<QCheckBox *>(QStringLiteral("cbHideTrayIcon"));
  auto *buttonBox = dialog.findChild<QDialogButtonBox *>(QStringLiteral("buttonBox"));
  QVERIFY(cbHideTrayIcon != nullptr);
  QVERIFY(buttonBox != nullptr);

  cbHideTrayIcon->setChecked(true);
  auto *cancelButton = buttonBox->button(QDialogButtonBox::Cancel);
  QVERIFY(cancelButton != nullptr);
  cancelButton->click();

  QVERIFY(!Settings::value(Settings::Gui::HideTrayIcon).toBool());
  QVERIFY(!Settings::value(Settings::Gui::CloseToTray).toBool());
}

void SettingsDialogTests::loadExistingHideTrayIconDoesNotOverrideCloseToTray()
{
  Settings::setValue(Settings::Gui::HideTrayIcon, true);
  Settings::setValue(Settings::Gui::CloseToTray, false);

  ServerConfig serverConfig;
  CoreProcess coreProcess(serverConfig);
  SettingsDialog dialog(nullptr, serverConfig, coreProcess);

  auto *cbHideTrayIcon = dialog.findChild<QCheckBox *>(QStringLiteral("cbHideTrayIcon"));
  auto *cbCloseToTray = dialog.findChild<QCheckBox *>(QStringLiteral("cbCloseToTray"));
  auto *lblTrayIconStyle = dialog.findChild<QLabel *>(QStringLiteral("lblTrayIconStyle"));
  auto *rbIconColorful = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconColorful"));
  auto *rbIconMono = dialog.findChild<QRadioButton *>(QStringLiteral("rbIconMono"));

  QVERIFY(cbHideTrayIcon != nullptr);
  QVERIFY(cbCloseToTray != nullptr);
  QVERIFY(cbHideTrayIcon->isChecked());
  QVERIFY(!cbCloseToTray->isChecked());
  QVERIFY(!lblTrayIconStyle->isEnabled());
  QVERIFY(!rbIconColorful->isEnabled());
  QVERIFY(!rbIconMono->isEnabled());
}

QTEST_MAIN(SettingsDialogTests)
