/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#include "OSXInputSource.h"

#include <cassert>
#include <mutex>

namespace deskflow::mac {
namespace {

std::mutex cacheMutex;
std::shared_ptr<const InputSource> cachedSource = std::make_shared<InputSource>();

CFDataRef unicodeLayout(TISInputSourceRef source)
{
  return source ? static_cast<CFDataRef>(TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData)) : nullptr;
}

void inputSourceChanged(CFNotificationCenterRef, void *, CFNotificationName, const void *, CFDictionaryRef)
{
  dispatch_async_f(dispatch_get_main_queue(), nullptr, [](void *) {
    refreshInputSourceCache();
  });
}

} // namespace

void initializeInputSourceCache()
{
  assert(pthread_main_np());
  auto center = CFNotificationCenterGetDistributedCenter();
  CFNotificationCenterAddObserver(
      center, &cachedSource, inputSourceChanged, kTISNotifySelectedKeyboardInputSourceChanged, nullptr,
      CFNotificationSuspensionBehaviorDeliverImmediately
  );
  CFNotificationCenterAddObserver(
      center, &cachedSource, inputSourceChanged, kTISNotifyEnabledKeyboardInputSourcesChanged, nullptr,
      CFNotificationSuspensionBehaviorDeliverImmediately
  );
  refreshInputSourceCache();
}

void refreshInputSourceCache()
{
  assert(pthread_main_np());
  auto snapshot = std::make_shared<InputSource>();
  AutoTISInputSourceRef layout(TISCopyCurrentKeyboardLayoutInputSource(), CFRelease);
  AutoTISInputSourceRef input(TISCopyCurrentKeyboardInputSource(), CFRelease);

  CFDataRef translation = unicodeLayout(layout.get());
  AutoTISInputSourceRef asciiLayout(nullptr, CFRelease);
  if (layout) {
    auto id = static_cast<CFStringRef>(TISGetInputSourceProperty(layout.get(), kTISPropertyInputSourceID));
    if (id)
      snapshot->layoutId.reset(CFStringCreateCopy(kCFAllocatorDefault, id));

    auto selectable = static_cast<CFBooleanRef>(TISGetInputSourceProperty(layout.get(), kTISPropertyInputSourceIsSelectCapable));
    if (input && !unicodeLayout(input.get()) && (!selectable || !CFBooleanGetValue(selectable))) {
      asciiLayout.reset(TISCopyCurrentASCIICapableKeyboardLayoutInputSource());
      if (asciiLayout)
        translation = unicodeLayout(asciiLayout.get());
    }
  }
  if (translation)
    snapshot->translationLayout.reset(CFDataCreateCopy(kCFAllocatorDefault, translation));

  if (input) {
    auto languages = static_cast<CFArrayRef>(TISGetInputSourceProperty(input.get(), kTISPropertyInputSourceLanguages));
    for (CFIndex i = 0; languages && i < CFArrayGetCount(languages); ++i) {
      auto language = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, i));
      if (!language)
        continue;

      if (i == 0)
        snapshot->legacyEncoding = CFStringConvertIANACharSetNameToEncoding(language);

      char code[128] = {};
      if (CFStringGetCString(language, code, sizeof(code), kCFStringEncodingUTF8)) {
        snapshot->language = code;
        break;
      }
    }
  }

  std::lock_guard lock(cacheMutex);
  cachedSource = std::move(snapshot);
}

std::shared_ptr<const InputSource> currentInputSource()
{
  std::lock_guard lock(cacheMutex);
  return cachedSource;
}

} // namespace deskflow::mac
