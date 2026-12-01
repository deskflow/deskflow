/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#pragma once

#include "OSXAutoTypes.h"

#include <dispatch/dispatch.h>
#include <pthread.h>
#include <string>

namespace deskflow::mac {

struct InputSource
{
  AutoCFData translationLayout{nullptr, CFRelease};
  AutoCFString layoutId{nullptr, CFRelease};
  std::string language;
  CFStringEncoding legacyEncoding = kCFStringEncodingInvalidId;
};

void initializeInputSourceCache();
void refreshInputSourceCache();
std::shared_ptr<const InputSource> currentInputSource();

// Only use this for infrequent queries and layout selection. Event tap callbacks
// must not wait for the main thread, so they read currentInputSource() instead.
template <typename Action> void withInputSourceOnMainThread(Action action)
{
  if (pthread_main_np()) {
    action();
  } else {
    dispatch_sync_f(dispatch_get_main_queue(), &action, [](void *context) {
      (*static_cast<Action *>(context))();
    });
  }
}

} // namespace deskflow::mac
