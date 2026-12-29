/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <gio/gio.h>

#include <array>

namespace deskflow {

// One pending attempt per remote desktop client, on the portal's GLib context.
class PortalReconnect
{
public:
  PortalReconnect() = default;
  ~PortalReconnect();
  PortalReconnect(const PortalReconnect &) = delete;
  PortalReconnect &operator=(const PortalReconnect &) = delete;

  void schedule(GSourceFunc callback, gpointer data, guint delayMs);
  void cancel();
  guint nextDelayMs();
  void reset();

private:
  enum class Unlock
  {
    Armed,
    DuringRequest,
    Expedited,
    Consumed
  };

  struct Retry
  {
    GSource *pending;
    Unlock unlock;
    static void release(gpointer data);
  };

  guint watchScreenSaver(const char *name, const char *path);

  static constexpr guint kInitialDelayMs = 1000;
  static constexpr guint kMaxDelayMs = 60000;
  guint m_delayMs = kInitialDelayMs;
  Retry *m_retry = nullptr;
  GDBusConnection *m_bus = nullptr;
  std::array<guint, 2> m_subscriptions{};
};

} // namespace deskflow
