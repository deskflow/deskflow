/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/PortalReconnect.h"

#include <algorithm>

namespace deskflow {

void PortalReconnect::Retry::release(gpointer data)
{
  g_atomic_rc_box_release_full(data, [](gpointer value) { g_source_unref(static_cast<Retry *>(value)->pending); });
}

guint PortalReconnect::watchScreenSaver(const char *name, const char *path)
{
  return g_dbus_connection_signal_subscribe(
      m_bus, name, name, "ActiveChanged", path, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
      [](GDBusConnection *, const char *, const char *, const char *, const char *, GVariant *params, gpointer data) {
        auto *retry = static_cast<Retry *>(data);
        if (!g_variant_is_of_type(params, G_VARIANT_TYPE("(b)")))
          return;

        gboolean active;
        g_variant_get(params, "(b)", &active);
        if (active) {
          retry->unlock = Unlock::Armed;
        } else if (retry->unlock == Unlock::Armed) {
          if (g_source_is_destroyed(retry->pending)) {
            retry->unlock = Unlock::DuringRequest;
          } else {
            retry->unlock = Unlock::Expedited;
            g_source_set_ready_time(retry->pending, 0);
          }
        }
      },
      g_atomic_rc_box_acquire(m_retry), Retry::release
  );
}

PortalReconnect::~PortalReconnect()
{
  cancel();
}

guint PortalReconnect::nextDelayMs()
{
  if (m_retry && m_retry->unlock == Unlock::DuringRequest) {
    m_retry->unlock = Unlock::Expedited;
    return 0;
  }
  if (m_retry && m_retry->unlock == Unlock::Expedited) {
    m_retry->unlock = Unlock::Consumed;
    return kInitialDelayMs;
  }
  const auto delay = m_delayMs;
  m_delayMs = std::min(m_delayMs * 2, kMaxDelayMs);
  return delay;
}

void PortalReconnect::reset()
{
  cancel();
  m_delayMs = kInitialDelayMs;
}

void PortalReconnect::cancel()
{
  for (auto &id : m_subscriptions) {
    if (id)
      g_dbus_connection_signal_unsubscribe(m_bus, id);
    id = 0;
  }
  g_clear_object(&m_bus);
  if (m_retry) {
    g_source_destroy(m_retry->pending);
    g_clear_pointer(&m_retry, Retry::release);
  }
}

void PortalReconnect::schedule(GSourceFunc callback, gpointer data, guint delayMs)
{
  if (!m_retry) {
    m_retry = g_atomic_rc_box_new0(Retry);
  } else {
    g_source_destroy(m_retry->pending);
    g_source_unref(m_retry->pending);
  }
  m_retry->pending = delayMs ? g_timeout_source_new(delayMs) : g_idle_source_new();
  g_source_set_callback(m_retry->pending, callback, data, nullptr);

  // A screensaver hint may expedite a pending retry. Never require a particular
  // desktop, or infer permission to capture input from the screen state.
  if (delayMs && !m_bus && (m_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr))) {
    // GNOME's freedesktop proxy advertises ActiveChanged but only the native
    // service emits it. Both hints advance the same pending retry.
    m_subscriptions = {
        watchScreenSaver("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver"),
        watchScreenSaver("org.gnome.ScreenSaver", "/org/gnome/ScreenSaver")
    };
  }
  g_source_attach(m_retry->pending, nullptr);
}

} // namespace deskflow
