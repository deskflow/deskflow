// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

class MSWindowsSwipes
{
public:
  // Match the low-level keyboard hook. Deskflow treats bit 30 as an
  // auto-repeat even on release, so only set the transition bit for up.
  static constexpr unsigned keyMessage(unsigned scan, bool up)
  {
    return 1u | (scan << 16) | (up ? 0x80000000u : 0u);
  }

  enum class Direction
  {
    None,
    Left,
    Right,
    Up,
    Down
  };
  enum class Profile
  {
    Desktop,
    Browser,
    Disabled
  };
  enum class Action
  {
    None,
    Left,
    Right,
    Up,
    Down,
    PreviousTab,
    NextTab,
    PageUp,
    PageDown
  };
  static void dispatch(
      Action action, const std::function<bool(unsigned)> &held, const std::function<void(unsigned, unsigned)> &send
  );

  struct Swipe
  {
    Direction direction;
    unsigned fingers;
  };
  using Handler = std::function<void(Swipe)>;
  static Action map(Direction d, Profile profile)
  {
    if (profile == Profile::Disabled)
      return Action::None;
    const bool desktop = profile == Profile::Desktop;
    switch (d) {
    case Direction::Left:
      return desktop ? Action::Left : Action::PreviousTab;
    case Direction::Right:
      return desktop ? Action::Right : Action::NextTab;
    case Direction::Up:
      return desktop ? Action::Up : Action::PageUp;
    case Direction::Down:
      return desktop ? Action::Down : Action::PageDown;
    default:
      return Action::None;
    }
  }

  struct Motion
  {
    unsigned peak = 0;
    bool fired = false;
    Direction candidate = Direction::None;
    Direction update(float x, float y, unsigned contacts, long long ms, bool complete)
    {
      peak = (std::max)(peak, contacts);
      if (fired || peak < 3 || peak > 4)
        return Direction::None;
      auto d = classify(x, y);
      const bool stable = d != Direction::None && d == candidate;
      candidate = d;
      // Allow the fourth contact to settle. Require consecutive matching
      // updates before committing, with a release fallback for quick flicks.
      if (d == Direction::None ||
          (!complete && (!stable || ms < 24 || ((std::max)(std::abs(x), std::abs(y)) < 300.f && ms < 55))))
        return Direction::None;
      fired = true;
      return d;
    }
  };

  MSWindowsSwipes();
  ~MSWindowsSwipes();
  bool start(Handler handler) noexcept;
  void stop() noexcept;

  static Direction classify(float x, float y)
  {
    if (!std::isfinite(x) || !std::isfinite(y))
      return Direction::None;
    // Windows has already recognized a manipulation. Reject ambiguous diagonals.
    if (std::abs(x) > 1.25f * std::abs(y))
      return x < 0 ? Direction::Left : Direction::Right;
    if (std::abs(y) > 1.25f * std::abs(x))
      return y < 0 ? Direction::Up : Direction::Down;
    return Direction::None;
  }

private:
  struct State;
  std::unique_ptr<State> m_state;
};
