/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QTest>

class OSXSwipeNavigationTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void classify_logiOptionsSideButtons();
  void classify_ignoresNonEndedPhases();
  void classify_ignoresVerticalAndTinySwipes();
  void macButton_mapping();
};
