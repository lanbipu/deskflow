/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "arch/Arch.h"
#include "base/Log.h"

#include <QTest>

class OSXFnKeyControllerTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void parseEnabledEnvValue();
  void switchAndRestoreBothAppleAndLogitech();
  void preservesAlreadyStandardFKeysMode();
  void retriesAfterTransientLogitechFailure();
  void retriesAfterEmptyRediscoveryDuringSleep();
  void rediscoversLogitechTargetOnCachedFailure();
  void coalescesRapidTransitionsAndRestoresOnDestroy();
  void retriesLocalRestoreOnKeyActivityWithoutPoisoningSavedState();
  void retriesLocalRestoreAutomaticallyInBackground();
  void restoresEvenIfRemoteSetTimedOutAfterLanding();
  void abortsInFlightRemoteSwitchWhenReturningLocally();
  void recoversPersistedPendingRestoreOnStartup();
  void restoreAndWaitDoesNotHangWhenDeviceOffline();

private:
  Arch m_arch;
  Log m_log;
};
