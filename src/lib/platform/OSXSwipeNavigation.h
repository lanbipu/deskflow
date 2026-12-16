/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cmath>
#include <cstdint>

//! Navigation intent carried by a macOS swipe gesture
/*!
Mouse utilities such as Logi Options+ implement the "Back" / "Forward" side
buttons on macOS by posting a synthetic swipe gesture (NSEventTypeSwipe):
one event with phase Began and deltaX 0, then one with phase Ended and
deltaX +1 (back) or -1 (forward). Such gestures mean nothing to a remote
screen, so while the cursor is on a secondary screen they are translated into
the extra mouse buttons that every platform understands as back / forward.
*/
enum class OSXSwipeNavigation : uint8_t
{
  None,
  Back,
  Forward
};

//! Classify a swipe gesture event
/*!
\p ended is true when the swipe event's phase is NSEventPhaseEnded. Only the
ended event of a predominantly horizontal swipe yields a navigation, so a
single gesture produces exactly one back / forward action.
*/
inline OSXSwipeNavigation classifyOSXSwipeNavigation(bool ended, double deltaX, double deltaY)
{
  if (!ended || std::isnan(deltaX) || std::isnan(deltaY)) {
    return OSXSwipeNavigation::None;
  }
  if (std::fabs(deltaX) < 0.5 || std::fabs(deltaX) <= std::fabs(deltaY)) {
    return OSXSwipeNavigation::None;
  }
  return deltaX > 0 ? OSXSwipeNavigation::Back : OSXSwipeNavigation::Forward;
}

//! Mac mouse button number (as used by OSXScreen) for a navigation
/*!
Returns 4 (deskflow kButtonExtra0, Windows XBUTTON1 "back") for Back, 5
(kButtonExtra1, XBUTTON2 "forward") for Forward and 0 for None.
*/
inline uint16_t osxSwipeNavigationMacButton(OSXSwipeNavigation navigation)
{
  switch (navigation) {
  case OSXSwipeNavigation::Back:
    return 4;
  case OSXSwipeNavigation::Forward:
    return 5;
  default:
    return 0;
  }
}
