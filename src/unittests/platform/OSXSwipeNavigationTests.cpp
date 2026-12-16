/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXSwipeNavigationTests.h"

#include "platform/OSXSwipeNavigation.h"

#include <limits>

void OSXSwipeNavigationTests::classify_logiOptionsSideButtons()
{
  // Logi Options+ "Back": Began (dx 0) then Ended with deltaX +1
  QCOMPARE(classifyOSXSwipeNavigation(true, 1.0, 0.0), OSXSwipeNavigation::Back);
  // Logi Options+ "Forward": Ended with deltaX -1
  QCOMPARE(classifyOSXSwipeNavigation(true, -1.0, 0.0), OSXSwipeNavigation::Forward);
}

void OSXSwipeNavigationTests::classify_ignoresNonEndedPhases()
{
  // the Began event of the same gesture must not trigger a second click
  QCOMPARE(classifyOSXSwipeNavigation(false, 0.0, 0.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(false, 1.0, 0.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(false, -1.0, 0.0), OSXSwipeNavigation::None);
}

void OSXSwipeNavigationTests::classify_ignoresVerticalAndTinySwipes()
{
  QCOMPARE(classifyOSXSwipeNavigation(true, 0.0, 0.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(true, 0.0, 1.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(true, 0.0, -1.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(true, 0.2, 0.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(true, 1.0, 1.0), OSXSwipeNavigation::None);
  QCOMPARE(classifyOSXSwipeNavigation(true, std::numeric_limits<double>::quiet_NaN(), 0.0), OSXSwipeNavigation::None);
}

void OSXSwipeNavigationTests::macButton_mapping()
{
  // mac button 4 / 5 map to kButtonExtra0 / kButtonExtra1 (XBUTTON1 / XBUTTON2)
  QCOMPARE(osxSwipeNavigationMacButton(OSXSwipeNavigation::Back), uint16_t(4));
  QCOMPARE(osxSwipeNavigationMacButton(OSXSwipeNavigation::Forward), uint16_t(5));
  QCOMPARE(osxSwipeNavigationMacButton(OSXSwipeNavigation::None), uint16_t(0));
}

QTEST_MAIN(OSXSwipeNavigationTests)
