/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2004 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/OSXComputer.h"

#include "arch/Arch.h"
#include "arch/ArchException.h"
#include "base/Event.h"
#include "base/EventQueue.h"
#include "base/IEventQueue.h"
#include "base/Log.h"
#include "base/TMethodJob.h"
#include "client/Client.h"
#include "common/ExitCodes.h"
#include "common/Settings.h"
#include "deskflow/ClientApp.h"
#include "deskflow/Clipboard.h"
#include "deskflow/DisplayInvalidException.h"
#include "deskflow/KeyMap.h"
#include "mt/CondVar.h"
#include "mt/Lock.h"
#include "mt/Mutex.h"
#include "mt/Thread.h"
#include "platform/OSXClipboard.h"
#include "platform/OSXEventQueueBuffer.h"
#include "platform/OSXKeyState.h"
#include "platform/OSXMediaKeySupport.h"
#include "platform/OSXPasteboardPeeker.h"
#include "platform/OSXScreenSaver.h"

#include <AppKit/AppKit.h>
#include <AppKit/NSEvent.h>
#include <AvailabilityMacros.h>
#include <IOKit/hidsystem/event_status_driver.h>
#include <algorithm>
#include <chrono>
#include <dispatch/dispatch.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <math.h>
#include <utility>
#include <vector>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// The following creates a section that tells Mac OS X
// that it is OK to let us inject input in the login screen.
// Just the name of the section is important, not its contents.
__attribute__((used)) __attribute__((section("__CGPreLoginApp,__cgpreloginapp"))) static const char magic_section[] =
    "";
////////////////////////////////////////////////////////////

// This isn't in any Apple SDK that I know of as of yet.
enum
{
  kDeskflowEventMouseScroll = 11,
  kDeskflowMouseScrollAxisX = 'saxx',
  kDeskflowMouseScrollAxisY = 'saxy'
};

static const double kCarbonLoopWaitTimeout = 10.0;

// only use these on the main thread: macOS requires that for windows and cursors, and there's no lock
static NSMutableArray<NSWindow *> *s_cursorShields = nil;
static NSCursor *s_blankCursor = nil;
static NSWindow *s_parkGuard = nil;
static bool s_shieldsWanted = false; // there may be none even so, if we leave while the displays sleep

// set where we leave and enter, since a quick return can overtake a check of it on another thread
static std::atomic<bool> s_away = false;

// main thread only, where the dock's notifications arrive
static AXObserverRef s_exposeObserver = nullptr;
static pid_t s_exposeObserverDock = 0;
static std::chrono::steady_clock::time_point s_nextExposeEscape;

// Synthetic mouse button and drag events require event numbers on macOS 27 and later.
static inline bool needsEventNumber()
{
  return NSProcessInfo.processInfo.operatingSystemVersion.majorVersion >= 27;
}

static CGPoint liveCursorPosition()
{
  CGEventRef event = CGEventCreate(nullptr);
  const CGPoint position = CGEventGetLocation(event);
  CFRelease(event);
  return position;
}

// below our hid tap, so the client doesn't get it
static void postLocalEscape(CGEventFlags flags)
{
  for (const bool down : {true, false}) {
    CGEventRef escape = CGEventCreateKeyboardEvent(nullptr, kVK_Escape, down);
    CGEventSetFlags(escape, flags);
    CGEventPost(kCGSessionEventTap, escape);
    CFRelease(escape);
  }
}

static bool rehideCursor(CGDirectDisplayID display)
{
  return OSXComputer::rehideCursorWith(
      {.show = [display] { CGDisplayShowCursor(display); },
       .hide = [display] { CGDisplayHideCursor(display); },
       .isVisible = [] { return CGCursorIsVisible() != 0; },
       .isAway = [] { return s_away.load(); }}
  );
}

static std::vector<CGRect> activeDisplayBounds()
{
  uint32_t count = 0;
  CGDirectDisplayID displays[16];
  if (CGGetActiveDisplayList(16, displays, &count) != kCGErrorSuccess) {
    return {};
  }
  std::vector<CGRect> bounds;
  bounds.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    bounds.push_back(CGDisplayBounds(displays[i]));
  }
  return bounds;
}

// must be called on the main thread
static void setBlankCursor()
{
  if (s_blankCursor == nil) {
    NSImage *blank = [[NSImage alloc] initWithSize:NSMakeSize(16, 16)];
    s_blankCursor = [[NSCursor alloc] initWithImage:blank hotSpot:NSZeroPoint];
    [blank release];
  }
  [s_blankCursor set];
}

// before the park warp, so the cursor is already blank when it lands at the park point
static void setBlankCursorNow()
{
  if (NSThread.isMainThread) {
    setBlankCursor();
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{
      setBlankCursor();
    });
  }
}

// from the event tap thread, which mustn't wait on the main thread
static void setBlankCursorLater()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    setBlankCursor();
  });
}

// cocoa's y is up from the bottom of the primary display
static NSRect cocoaRect(CGRect rect)
{
  const CGFloat primaryHeight = CGDisplayBounds(CGMainDisplayID()).size.height;
  return NSMakeRect(rect.origin.x, primaryHeight - CGRectGetMaxY(rect), rect.size.width, rect.size.height);
}

static NSWindow *newMouseBlockingWindow(NSRect frame)
{
  NSWindow *window = [[NSWindow alloc] initWithContentRect:frame
                                                 styleMask:NSWindowStyleMaskBorderless
                                                   backing:NSBackingStoreBuffered
                                                     defer:NO];
  window.releasedWhenClosed = NO;
  window.opaque = NO;
  window.backgroundColor = NSColor.clearColor;
  window.hasShadow = NO;
  window.ignoresMouseEvents = NO; // or the transparent window would pass the mouse through
  window.level = NSScreenSaverWindowLevel;
  window.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                              NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
  [window setFrame:frame display:NO];
  [window orderFrontRegardless];
  return window;
}

static void removeCursorShields()
{
  for (NSWindow *shield in s_cursorShields) {
    [shield orderOut:nil];
  }
  [s_cursorShields removeAllObjects];
}

// above everything, dock included, so nothing under the cursor gets hover and the dock can't keep it visible
static void showCursorShields()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    s_shieldsWanted = true;
    if (s_cursorShields == nil) {
      s_cursorShields = [[NSMutableArray alloc] init];
    }
    // not from NSScreen, which may lag behind a display change
    const auto displays = activeDisplayBounds();
    // none are active while they sleep, and the old shields are still right if they wake unchanged
    if (!displays.empty()) {
      removeCursorShields();
    }
    for (const CGRect &bounds : displays) {
      NSWindow *shield = newMouseBlockingWindow(cocoaRect(bounds));
      [s_cursorShields addObject:shield];
      [shield release];
    }

    // a blank image rather than a hide, since the dock can refuse the hide
    setBlankCursor();
    LOG_DEBUG("cursor shield shown on displays: %lu", (unsigned long)s_cursorShields.count);
  });
}

static bool isDockOnRight()
{
  CFPropertyListRef orientation = CFPreferencesCopyAppValue(CFSTR("orientation"), CFSTR("com.apple.dock"));
  if (orientation == nullptr) {
    return false;
  }
  const bool onRight = CFEqual(orientation, CFSTR("right"));
  CFRelease(orientation);
  return onRight;
}

static CGPoint parkPointOffScreenEdge(CGPoint fallback)
{
  return OSXComputer::parkPointOnEdge(activeDisplayBounds(), isDockOnRight(), fallback);
}

// takes the mouse at the park point, so the app there isn't told that the cursor arrived. the shields are ordered in
// too late to stop that. costs a 1x2 point dead spot on the edge while on this computer
static void placeParkGuard(CGPoint park)
{
  dispatch_async(dispatch_get_main_queue(), ^{
    const NSRect frame = cocoaRect(CGRectMake(park.x, park.y - 1, 1, 2));
    if (s_parkGuard != nil && NSEqualRects(s_parkGuard.frame, frame)) {
      return;
    }
    if (s_parkGuard == nil) {
      s_parkGuard = newMouseBlockingWindow(frame);
    } else {
      [s_parkGuard setFrame:frame display:NO];
      [s_parkGuard orderFrontRegardless];
    }
    LOG_DEBUG("park guard at: %.0f,%.0f", park.x, park.y);
  });
}

static void removeParkGuard()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    [s_parkGuard orderOut:nil];
    [s_parkGuard release];
    s_parkGuard = nil;
  });
}

// the dock has an accessibility element with one of these identifiers while mission control or app exposé is open.
// undocumented, but nothing documented says whether either is open
static bool isMissionControlOpen()
{
  NSRunningApplication *dock =
      [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"].firstObject;
  if (dock == nil) {
    return false;
  }

  AXUIElementRef element = AXUIElementCreateApplication(dock.processIdentifier);
  AXUIElementSetMessagingTimeout(element, 0.5);
  CFTypeRef children = nullptr;
  AXUIElementCopyAttributeValue(element, kAXChildrenAttribute, &children);
  CFRelease(element);

  bool open = false;
  for (id child in (NSArray *)children) {
    CFTypeRef identifier = nullptr;
    AXUIElementCopyAttributeValue((AXUIElementRef)child, kAXIdentifierAttribute, &identifier);
    open = open || [@[ @"mc", @"appexpose" ] containsObject:(id)identifier ?: @""];
    if (identifier != nullptr) {
      CFRelease(identifier);
    }
  }
  if (children != nullptr) {
    CFRelease(children);
  }
  return open;
}

// main thread only
static void escapeMissionControl(const char *reason)
{
  if (!s_away) {
    return;
  }
  // it takes a moment to close, and an escape after that would reach an app
  s_nextExposeEscape = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  LOG_DEBUG("closing mission control, reason: '%s'", reason);
  postLocalEscape(0);
}

// macOS refuses every hide while mission control or app exposé is open, whether from a hot corner, the keyboard or the
// trackpad. called on the event tap thread, which mustn't wait on the dock
static void closeMissionControl()
{
  static std::atomic<bool> s_checking = false;
  if (s_checking.exchange(true)) {
    return;
  }

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    const bool open = isMissionControlOpen();
    dispatch_async(dispatch_get_main_queue(), ^{
      if (open && std::chrono::steady_clock::now() >= s_nextExposeEscape) {
        escapeMissionControl("keeps the cursor visible");
      }
      s_checking = false;
    });
  });
}

// escape is ignored until mission control or app exposé has finished opening, and the dock's accessibility element
// posts these undocumented notifications then, and once it has closed, when the cursor can be hidden again
static void onExposeNotification(AXObserverRef, AXUIElementRef, CFStringRef notification, void *)
{
  if (!s_away) {
    return;
  }
  if (!CFEqual(notification, CFSTR("AXExposeExit"))) {
    escapeMissionControl("finished opening");
    return;
  }
  setBlankCursor();
  // the display is ignored. if this fails, onMouseMove sees the cursor visible and keeps trying
  const bool hidden = rehideCursor(kCGDirectMainDisplay);
  LOG_DEBUG("mission control closed, re-hid cursor: %d", hidden);
}

// main thread only
static void stopExposeObserver()
{
  if (s_exposeObserver != nullptr) {
    CFRunLoopRemoveSource(CFRunLoopGetMain(), AXObserverGetRunLoopSource(s_exposeObserver), kCFRunLoopCommonModes);
    CFRelease(s_exposeObserver);
    s_exposeObserver = nullptr;
    s_exposeObserverDock = 0;
  }
}

// main thread only. the observer belongs to the dock's process, so it goes quiet if the dock restarts, and macOS
// doesn't report the dock's launch
static void startExposeObserver()
{
  NSRunningApplication *dock =
      [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"].firstObject;
  if (dock == nil || dock.processIdentifier == s_exposeObserverDock) {
    return;
  }
  stopExposeObserver();

  AXObserverRef observer = nullptr;
  if (AXObserverCreate(dock.processIdentifier, onExposeNotification, &observer) != kAXErrorSuccess) {
    return;
  }
  AXUIElementRef element = AXUIElementCreateApplication(dock.processIdentifier);
  bool watching = false;
  for (CFStringRef name : {CFSTR("AXExposeShowAllWindows"), CFSTR("AXExposeShowFrontWindows"), CFSTR("AXExposeExit")}) {
    watching = AXObserverAddNotification(observer, element, name, nullptr) == kAXErrorSuccess || watching;
  }
  CFRelease(element);
  if (!watching) {
    CFRelease(observer);
    return;
  }
  s_exposeObserver = observer;
  s_exposeObserverDock = dock.processIdentifier;
  CFRunLoopAddSource(CFRunLoopGetMain(), AXObserverGetRunLoopSource(s_exposeObserver), kCFRunLoopCommonModes);
  LOG_DEBUG("watching the dock for mission control");
}

static void watchMissionControl()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    startExposeObserver();
  });
}

static void unwatchMissionControl()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    stopExposeObserver();
  });
}

static void hideCursorShields()
{
  dispatch_async(dispatch_get_main_queue(), ^{
    const bool wereWanted = std::exchange(s_shieldsWanted, false);
    removeCursorShields();

    // undo the blank image, since not every window under the cursor sets its own when it moves
    if (wereWanted) {
      [NSCursor.arrowCursor set];
    }
  });
}

int getSecureInputEventPID();
std::string getProcessName(int pid);

// TODO: upgrade deprecated function usage in these functions.
void setZeroSuppressionInterval();
void avoidSupression();
void logCursorVisibility();
void avoidHesitatingCursor();

//
// OSXComputer
//

bool OSXComputer::s_testedForGHOM = false;
bool OSXComputer::s_hasGHOM = false;

OSXComputer::OSXComputer(IEventQueue *events, bool isPrimary, bool enableLangSync)
    : PlatformComputer(events),
      m_isPrimary(isPrimary),
      m_isOnComputer(m_isPrimary),
      m_cursorPosValid(false),
      MouseButtonEventMap(NumButtonIDs),
      m_cursorHidden(false),
      m_keyState(nullptr),
      m_sequenceNumber(0),
      m_screensaver(nullptr),
      m_screensaverNotify(false),
      m_ownClipboard(false),
      m_clipboardTimer(nullptr),
      m_axTimer(nullptr),
      m_hiddenWindow(nullptr),
      m_userInputWindow(nullptr),
      m_switchEventHandlerRef(0),
      m_pmMutex(new Mutex),
      m_pmWatchThread(nullptr),
      m_pmThreadReady(new CondVar<bool>(m_pmMutex, false)),
      m_pmRootPort(0),
      m_activeModifierHotKey(0),
      m_activeModifierHotKeyMask(0),
      m_eventTapPort(nullptr),
      m_eventTapRLSR(nullptr),
      m_lastClickTime(0),
      m_clickState(1),
      m_lastSingleClickXCursor(0),
      m_lastSingleClickYCursor(0),
      m_events(events),
      m_impl(nullptr)
{
  m_displayID = CGMainDisplayID();
  if (!updateComputerShape(m_displayID, 0)) {
    throw DisplayInvalidException("failed to initialize computer shape");
  }

  try {
    m_screensaver = new OSXScreenSaver(m_events, getEventTarget());
    m_keyState = new OSXKeyState(m_events, AppUtil::instance().getKeyboardLayoutList(), enableLangSync);

    if (Settings::value(Settings::Core::PreventSleep).toBool()) {
      m_powerManager.disableSleep();
    }

    // only needed when running as a server.
    if (m_isPrimary) {
      // we can't pass options to show the dialog, this must be done by the gui.
      if (!AXIsProcessTrusted()) {
        throw std::runtime_error("assistive devices does not trust this process, allow it in system settings.");
      }
    }

    // install display manager notification handler
    CGDisplayRegisterReconfigurationCallback(displayReconfigurationCallback, this);

    // install fast user switching event handler
    EventTypeSpec switchEventTypes[2];
    switchEventTypes[0].eventClass = kEventClassSystem;
    switchEventTypes[0].eventKind = kEventSystemUserSessionDeactivated;
    switchEventTypes[1].eventClass = kEventClassSystem;
    switchEventTypes[1].eventKind = kEventSystemUserSessionActivated;
    EventHandlerUPP switchEventHandler = NewEventHandlerUPP(userSwitchCallback);
    InstallApplicationEventHandler(switchEventHandler, 2, switchEventTypes, this, &m_switchEventHandlerRef);
    DisposeEventHandlerUPP(switchEventHandler);

    constructMouseButtonEventMap();

    // watch for requests to sleep
    m_events->addHandler(EventTypes::OsxComputerConfirmSleep, getEventTarget(), [this](const auto &e) {
      handleConfirmSleep(e);
    });

    // a display change can remove the park point. locking the screen and waking the displays show the cursor again,
    // and the drift check in onMouseMove can't see it move, since its reported position stays parked
    m_events->addHandler(EventTypes::OsxComputerRecaptureCursor, getEventTarget(), [this](const auto &) {
      recaptureCursor();
    });
    void (^recapture)(NSNotification *) = ^(NSNotification *notification) {
      LOG_DEBUG("recapture after: '%s'", notification.name.UTF8String);
      m_events->addEvent(Event(EventTypes::OsxComputerRecaptureCursor, getEventTarget()));
    };
    m_screensDidWakeObserver =
        [[NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceScreensDidWakeNotification
                                                                     object:nil
                                                                      queue:nil
                                                                 usingBlock:recapture] retain];
    m_screenLockedObserver =
        [[NSDistributedNotificationCenter.defaultCenter addObserverForName:@"com.apple.screenIsLocked"
                                                                    object:nil
                                                                     queue:nil
                                                                usingBlock:recapture] retain];
    if (m_isPrimary) {
      watchMissionControl();
    }

    // create thread for monitoring system power state.
    *m_pmThreadReady = false;
    m_carbonLoopMutex = new Mutex();
    m_carbonLoopReady = new CondVar<bool>(m_carbonLoopMutex, false);
    LOG_DEBUG("starting watchSystemPowerThread");
    m_pmWatchThread = new Thread(new TMethodJob<OSXComputer>(this, &OSXComputer::watchSystemPowerThread));
  } catch (...) {
    m_events->removeHandler(EventTypes::OsxComputerConfirmSleep, getEventTarget());
    removeRecaptureObservers();
    unwatchMissionControl();
    if (m_switchEventHandlerRef != 0) {
      RemoveEventHandler(m_switchEventHandlerRef);
    }

    CGDisplayRemoveReconfigurationCallback(displayReconfigurationCallback, this);

    delete m_keyState;
    delete m_screensaver;
    throw;
  }

  // install event handlers
  m_events->addHandler(EventTypes::System, m_events->getSystemTarget(), [this](const auto &e) {
    handleSystemEvent(e);
  });

  // install the platform event queue
  m_events->adoptBuffer(new OSXEventQueueBuffer(m_events));
}

OSXComputer::~OSXComputer()
{
  disable();

  m_events->adoptBuffer(nullptr);
  m_events->removeHandler(EventTypes::System, m_events->getSystemTarget());

  if (m_pmWatchThread) {
    // make sure the thread has setup the runloop.
    {
      Lock lock(m_pmMutex);
      while (!(bool)*m_pmThreadReady) {
        m_pmThreadReady->wait();
      }
    }

    // now exit the thread's runloop and wait for it to exit
    LOG_DEBUG("stopping watchSystemPowerThread");
    CFRunLoopStop(m_pmRunloop);
    m_pmWatchThread->wait();
    delete m_pmWatchThread;
    m_pmWatchThread = nullptr;
  }
  delete m_pmThreadReady;
  delete m_pmMutex;

  m_events->removeHandler(EventTypes::OsxComputerConfirmSleep, getEventTarget());
  removeRecaptureObservers();
  unwatchMissionControl();

  RemoveEventHandler(m_switchEventHandlerRef);

  CGDisplayRemoveReconfigurationCallback(displayReconfigurationCallback, this);

  delete m_keyState;
  delete m_screensaver;

  delete m_carbonLoopMutex;
  delete m_carbonLoopReady;
}

void *OSXComputer::getEventTarget() const
{
  return const_cast<OSXComputer *>(this);
}

bool OSXComputer::getClipboard(ClipboardID, IClipboard *dst) const
{
  Clipboard::copy(dst, &m_pasteboard);
  return true;
}

void OSXComputer::getShape(int32_t &x, int32_t &y, int32_t &w, int32_t &h) const
{
  x = m_x;
  y = m_y;
  w = m_w;
  h = m_h;
}

void OSXComputer::getCursorPos(int32_t &x, int32_t &y) const
{
  CGEventRef event = CGEventCreate(nullptr);
  CGPoint mouse = CGEventGetLocation(event);
  x = mouse.x;
  y = mouse.y;
  m_cursorPosValid = true;
  m_xCursor = x;
  m_yCursor = y;
  CFRelease(event);
}

void OSXComputer::reconfigure(uint32_t activeSides)
{
  const static auto sidesText = sidesMaskToString(activeSides);
  LOG_DEBUG("active sides: %s (0x%02x)", sidesText.c_str(), activeSides);
  m_activeSides = activeSides;
}

uint32_t OSXComputer::activeSides()
{
  return m_activeSides;
}

void OSXComputer::warpCursor(int32_t x, int32_t y)
{
  if (m_eventTapRunLoop && CFRunLoopGetCurrent() != m_eventTapRunLoop) {
    CFRunLoopPerformBlock(m_eventTapRunLoop, kCFRunLoopDefaultMode, ^{
      warpCursor(x, y);
    });
    CFRunLoopWakeUp(m_eventTapRunLoop);
    return;
  }

  // move cursor without generating events
  CGPoint pos;
  pos.x = x;
  pos.y = y;
  CGWarpMouseCursorPosition(pos);

  // save new cursor position
  m_xCursor = x;
  m_yCursor = y;
  m_cursorPosValid = true;
}

void OSXComputer::fakeInputBegin()
{
  // FIXME -- not implemented
}

void OSXComputer::fakeInputEnd()
{
  // FIXME -- not implemented
}

int32_t OSXComputer::getJumpZoneSize() const
{
  return 1;
}

bool OSXComputer::isAnyMouseButtonDown(uint32_t &buttonID) const
{
  if (m_buttonState.test(0)) {
    buttonID = kButtonLeft;
    return true;
  }

  return (GetCurrentButtonState() != 0);
}

void OSXComputer::getCursorCenter(int32_t &x, int32_t &y) const
{
  x = m_xCenter;
  y = m_yCenter;
}

uint32_t OSXComputer::registerHotKey(KeyID key, KeyModifierMask mask)
{
  // get mac virtual key and modifier mask matching deskflow key and mask
  uint32_t macKey, macMask;
  if (!m_keyState->mapDeskflowHotKeyToMac(key, mask, macKey, macMask)) {
    LOG_DEBUG("could not map hotkey id=%04x mask=%04x", key, mask);
    return 0;
  }

  // choose hotkey id
  uint32_t id;
  if (!m_oldHotKeyIDs.empty()) {
    id = m_oldHotKeyIDs.back();
    m_oldHotKeyIDs.pop_back();
  } else {
    id = m_hotKeys.size() + 1;
  }

  // if this hot key has modifiers only then we'll handle it specially
  EventHotKeyRef ref = nullptr;
  bool okay;
  if (key == kKeyNone) {
    if (m_modifierHotKeys.count(mask) > 0) {
      // already registered
      okay = false;
    } else {
      m_modifierHotKeys[mask] = id;
      okay = true;
    }
  } else {
    EventHotKeyID hkid = {'SNRG', (uint32_t)id};
    OSStatus status = RegisterEventHotKey(macKey, macMask, hkid, GetApplicationEventTarget(), 0, &ref);
    okay = (status == noErr);
    m_hotKeyToIDMap[HotKeyItem(macKey, macMask)] = id;
  }

  if (!okay) {
    m_oldHotKeyIDs.push_back(id);
    m_hotKeyToIDMap.erase(HotKeyItem(macKey, macMask));
    LOG_WARN(
        "failed to register hotkey %s (id=%04x mask=%04x)", deskflow::KeyMap::formatKey(key, mask).c_str(), key, mask
    );
    return 0;
  }

  m_hotKeys.try_emplace(id, HotKeyItem(ref, macKey, macMask));

  LOG_DEBUG(
      "registered hotkey %s (id=%04x mask=%04x) as id=%d", deskflow::KeyMap::formatKey(key, mask).c_str(), key, mask, id
  );
  return id;
}

void OSXComputer::unregisterHotKey(uint32_t id)
{
  // look up hotkey
  HotKeyMap::iterator i = m_hotKeys.find(id);
  if (i == m_hotKeys.end()) {
    return;
  }

  // unregister with OS
  bool okay;
  if (i->second.getRef() != nullptr) {
    okay = (UnregisterEventHotKey(i->second.getRef()) == noErr);
  } else {
    okay = false;
    // XXX -- this is inefficient
    for (ModifierHotKeyMap::iterator j = m_modifierHotKeys.begin(); j != m_modifierHotKeys.end(); ++j) {
      if (j->second == id) {
        m_modifierHotKeys.erase(j);
        okay = true;
        break;
      }
    }
  }
  if (!okay) {
    LOG_WARN("failed to unregister hotkey id=%d", id);
  } else {
    LOG_DEBUG("unregistered hotkey id=%d", id);
  }

  // discard hot key from map and record old id for reuse
  m_hotKeyToIDMap.erase(i->second);
  m_hotKeys.erase(i);
  m_oldHotKeyIDs.push_back(id);
  if (m_activeModifierHotKey == id) {
    m_activeModifierHotKey = 0;
    m_activeModifierHotKeyMask = 0;
  }
}

void OSXComputer::constructMouseButtonEventMap()
{
  const CGEventType source[NumButtonIDs][3] = {
      {kCGEventLeftMouseUp, kCGEventLeftMouseDragged, kCGEventLeftMouseDown},
      {kCGEventRightMouseUp, kCGEventRightMouseDragged, kCGEventRightMouseDown},
      {kCGEventOtherMouseUp, kCGEventOtherMouseDragged, kCGEventOtherMouseDown},
      {kCGEventOtherMouseUp, kCGEventOtherMouseDragged, kCGEventOtherMouseDown},
      {kCGEventOtherMouseUp, kCGEventOtherMouseDragged, kCGEventOtherMouseDown},
      {kCGEventOtherMouseUp, kCGEventOtherMouseDragged, kCGEventOtherMouseDown}
  };

  for (uint16_t button = 0; button < NumButtonIDs; button++) {
    MouseButtonEventMapType new_map;
    for (uint16_t state = (uint32_t)kMouseButtonUp; state < kMouseButtonStateMax; state++) {
      CGEventType curEvent = source[button][state];
      new_map[state] = curEvent;
    }
    MouseButtonEventMap[button] = new_map;
  }
}

void OSXComputer::postMouseEvent(CGPoint &pos) const
{
  // check if cursor position is valid on the client display configuration
  // stkamp@users.sourceforge.net
  CGDisplayCount displayCount = 0;
  CGGetDisplaysWithPoint(pos, 0, nullptr, &displayCount);
  if (displayCount == 0) {
    // cursor position invalid - clamp to bounds of last valid display.
    // find the last valid display using the last cursor position.
    displayCount = 0;
    CGDirectDisplayID displayID;
    CGGetDisplaysWithPoint(CGPointMake(m_xCursor, m_yCursor), 1, &displayID, &displayCount);
    if (displayCount != 0) {
      CGRect displayRect = CGDisplayBounds(displayID);
      if (pos.x < displayRect.origin.x) {
        pos.x = displayRect.origin.x;
      } else if (pos.x > displayRect.origin.x + displayRect.size.width - 1) {
        pos.x = displayRect.origin.x + displayRect.size.width - 1;
      }
      if (pos.y < displayRect.origin.y) {
        pos.y = displayRect.origin.y;
      } else if (pos.y > displayRect.origin.y + displayRect.size.height - 1) {
        pos.y = displayRect.origin.y + displayRect.size.height - 1;
      }
    }
  }

  CGEventType type = kCGEventMouseMoved;

  int8_t button = m_buttonState.getFirstButtonDown();
  if (button != -1) {
    MouseButtonEventMapType thisButtonType = MouseButtonEventMap[button];
    type = thisButtonType[kMouseButtonDragged];
  }

  CGEventRef event = CGEventCreateMouseEvent(nullptr, type, pos, static_cast<CGMouseButton>(button));

  if (button != -1 && needsEventNumber()) {
    CGEventSetIntegerValueField(event, kCGMouseEventNumber, m_mouseEventNumber);
  }

  // Dragging events also need the click state
  CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clickState);

  // Fix for sticky keys
  CGEventFlags modifiers = m_keyState->getModifierStateAsOSXFlags();
  CGEventSetFlags(event, modifiers);

  // Set movement deltas to fix issues with certain 3D programs
  SInt64 deltaX = pos.x;
  deltaX -= m_xCursor;

  SInt64 deltaY = pos.y;
  deltaY -= m_yCursor;

  CGEventSetIntegerValueField(event, kCGMouseEventDeltaX, deltaX);
  CGEventSetIntegerValueField(event, kCGMouseEventDeltaY, deltaY);

  double deltaFX = deltaX;
  double deltaFY = deltaY;

  CGEventSetDoubleValueField(event, kCGMouseEventDeltaX, deltaFX);
  CGEventSetDoubleValueField(event, kCGMouseEventDeltaY, deltaFY);

  CGEventPost(kCGHIDEventTap, event);

  CFRelease(event);
}

void OSXComputer::fakeMouseButton(ButtonID id, bool press)
{
  // Buttons are indexed from one, but the button down array is indexed from zero
  uint32_t index = mapDeskflowButtonToMac(id) - kButtonLeft;
  if (index >= NumButtonIDs) {
    return;
  }

  CGPoint pos;
  if (!m_cursorPosValid) {
    int32_t x, y;
    getCursorPos(x, y);
  }
  pos.x = m_xCursor;
  pos.y = m_yCursor;

  // variable used to detect mouse coordinate differences between
  // old & new mouse clicks. Used in double click detection.
  int32_t xDiff = m_xCursor - m_lastSingleClickXCursor;
  int32_t yDiff = m_yCursor - m_lastSingleClickYCursor;
  double diff = sqrt(xDiff * xDiff + yDiff * yDiff);
  // max sqrt(x^2 + y^2) difference allowed to double click
  // since we don't have double click distance in NX APIs
  // we define our own defaults.
  const double maxDiff = sqrt(2) + 0.0001;

  double clickTime = [NSEvent doubleClickInterval];

  // As long as the click is within the time window and distance window
  // increase clickState (double click, triple click, etc)
  // This will allow for higher than triple click but the quartz documenation
  // does not specify that this should be limited to triple click
  if (press) {
    if ((Arch::time() - m_lastClickTime) <= clickTime && diff <= maxDiff) {
      m_clickState++;
    } else {
      m_clickState = 1;
    }

    m_lastClickTime = Arch::time();
  }

  if (m_clickState == 1) {
    m_lastSingleClickXCursor = m_xCursor;
    m_lastSingleClickYCursor = m_yCursor;
  }

  EMouseButtonState state = press ? kMouseButtonDown : kMouseButtonUp;

  LOG_VERBOSE("faking mouse button id: %d press: %s", index, press ? "pressed" : "released");

  MouseButtonEventMapType thisButtonMap = MouseButtonEventMap[index];
  CGEventType type = thisButtonMap[state];

  CGEventRef event = CGEventCreateMouseEvent(nullptr, type, pos, static_cast<CGMouseButton>(index));

  if (needsEventNumber()) {
    if (press) {
      if (m_mouseEventNumber == 0) {
        // For some unknown reason, the first click event number must be unique and greater (but in the same ballpark)
        // than the last event number used by the system.
        m_mouseEventNumber =
            CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventLeftMouseDown) +
            CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventRightMouseDown) +
            CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventOtherMouseDown);
      }
      ++m_mouseEventNumber;
    }
    CGEventSetIntegerValueField(event, kCGMouseEventNumber, m_mouseEventNumber);
  }

  CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clickState);

  // Fix for sticky keys
  CGEventFlags modifiers = m_keyState->getModifierStateAsOSXFlags();
  CGEventSetFlags(event, modifiers);

  m_buttonState.set(index, state);
  CGEventPost(kCGHIDEventTap, event);

  CFRelease(event);
}

void OSXComputer::fakeMouseMove(int32_t x, int32_t y)
{
  // synthesize event
  CGPoint pos;
  pos.x = x;
  pos.y = y;
  postMouseEvent(pos);

  // save new cursor position
  m_xCursor = static_cast<int32_t>(pos.x);
  m_yCursor = static_cast<int32_t>(pos.y);
  m_cursorPosValid = true;
}

void OSXComputer::fakeMouseRelativeMove(int32_t dx, int32_t dy) const
{
  // OS X does not appear to have a fake relative mouse move function.
  // simulate it by getting the current mouse position and adding to
  // that.  this can yield the wrong answer but there's not much else
  // we can do.

  // get current position
  CGEventRef event = CGEventCreate(nullptr);
  CGPoint oldPos = CGEventGetLocation(event);
  CFRelease(event);

  // synthesize event
  CGPoint pos;
  m_xCursor = static_cast<int32_t>(oldPos.x);
  m_yCursor = static_cast<int32_t>(oldPos.y);
  pos.x = oldPos.x + dx;
  pos.y = oldPos.y + dy;
  postMouseEvent(pos);

  // we now assume we don't know the current cursor position
  m_cursorPosValid = false;
}

void OSXComputer::fakeMouseWheel(ScrollDelta delta) const
{
  if (delta.x != 0 || delta.y != 0) {
    delta = applyScrollModifier(
        {static_cast<int32_t>(delta.x / s_scrollDelta), static_cast<int32_t>(delta.y / s_scrollDelta)}
    );
    // create a scroll event, post it and release it.  not sure if kCGScrollEventUnitLine
    // is the right choice here over kCGScrollEventUnitPixel
    CGEventRef scrollEvent = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 2, delta.y, delta.x);

    // Fix for sticky keys
    CGEventFlags modifiers = m_keyState->getModifierStateAsOSXFlags();
    CGEventSetFlags(scrollEvent, modifiers);

    CGEventPost(kCGHIDEventTap, scrollEvent);
    CFRelease(scrollEvent);
  }
}

void OSXComputer::showCursor()
{
  LOG_DEBUG("showing cursor");

  CFStringRef propertyString = CFStringCreateWithCString(nullptr, "SetsCursorInBackground", kCFStringEncodingMacRoman);

  CGSSetConnectionProperty(_CGSDefaultConnection(), _CGSDefaultConnection(), propertyString, kCFBooleanTrue);

  CFRelease(propertyString);

  CGError error = CGDisplayShowCursor(m_displayID);
  if (error != kCGErrorSuccess) {
    LOG_ERR("failed to show cursor, error=%d", error);
  }

  // appears to fix "mouse randomly not showing" bug
  CGAssociateMouseAndMouseCursorPosition(true);

  logCursorVisibility();

  m_cursorHidden = false;
}

void OSXComputer::hideCursor()
{
  LOG_DEBUG("hiding cursor");

  CFStringRef propertyString = CFStringCreateWithCString(nullptr, "SetsCursorInBackground", kCFStringEncodingMacRoman);

  CGSSetConnectionProperty(_CGSDefaultConnection(), _CGSDefaultConnection(), propertyString, kCFBooleanTrue);

  CFRelease(propertyString);

  CGError error = CGDisplayHideCursor(m_displayID);
  if (error != kCGErrorSuccess) {
    LOG_ERR("failed to hide cursor, error=%d", error);
  }

  // appears to fix "mouse randomly not hiding" bug
  CGAssociateMouseAndMouseCursorPosition(true);

  logCursorVisibility();

  m_cursorHidden = true;
}

void OSXComputer::enable()
{
  if (m_isPrimary) {
    placeParkGuard(updateParkedCursor());
  }

  // watch the clipboard
  m_clipboardTimer = m_events->newTimer(1.0, nullptr);
  m_events->addHandler(EventTypes::Timer, m_clipboardTimer, [this](const auto &) { checkClipboards(); });

  m_axTimer = m_events->newTimer(1.0, nullptr);
  m_events->addHandler(EventTypes::Timer, m_axTimer, [this](const auto &) { checkAXPermissions(); });

  if (m_isPrimary) {
    // FIXME -- start watching jump zones

    // kCGEventTapOptionDefault = 0x00000000 (Missing in 10.4, so specified literally)
    m_eventTapPort = CGEventTapCreate(
        kCGHIDEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, kCGEventMaskForAllEvents, handleCGInputEvent,
        this
    );
  } else {
    // FIXME -- prevent system from entering power save mode

    hideCursor();

    // warp the mouse to the cursor center
    fakeMouseMove(m_xCenter, m_yCenter);

    // there may be a better way to do this, but we register an event handler even if we're
    // not on the primary display (acting as a client). This way, if a local event comes in
    // (either keyboard or mouse), we can make sure to show the cursor if we've hidden it.
    m_eventTapPort = CGEventTapCreate(
        kCGHIDEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, kCGEventMaskForAllEvents,
        handleCGInputEventSecondary, this
    );
  }

  if (m_eventTapPort) {
    m_eventTapRLSR = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, m_eventTapPort, 0);
    if (m_eventTapRLSR) {
      // Run the event tap on a dedicated thread with its own CFRunLoop so it fires
      // independently of whatever event loop the calling thread runs (e.g. QCoreApplication).
      // Use a semaphore to ensure m_eventTapRunLoop is set before enable() returns.
      auto sem = dispatch_semaphore_create(0);
      m_eventTapThread = std::thread([this, sem]() {
        m_eventTapRunLoop = CFRunLoopGetCurrent();
        CFRunLoopAddSource(m_eventTapRunLoop, m_eventTapRLSR, kCFRunLoopDefaultMode);
        dispatch_semaphore_signal(sem);
        CFRunLoopRun();
        CFRunLoopRemoveSource(CFRunLoopGetCurrent(), m_eventTapRLSR, kCFRunLoopDefaultMode);
        m_eventTapRunLoop = nullptr;
      });
      dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
      dispatch_release(sem);
    } else {
      LOG_ERR("failed to create a CFRunLoopSourceRef for the quartz event tap");
    }
  } else {
    LOG_ERR("failed to create quartz event tap");
  }
}

void OSXComputer::disable()
{
  removeParkGuard();
  hideCursorShields();
  showCursor();

  // FIXME -- stop watching jump zones, stop capturing input

  if (m_eventTapRunLoop) {
    CFRunLoopStop(m_eventTapRunLoop);
  }
  if (m_eventTapThread.joinable()) {
    m_eventTapThread.join();
  }

  if (m_eventTapRLSR) {
    CFRelease(m_eventTapRLSR);
    m_eventTapRLSR = nullptr;
  }

  if (m_eventTapPort) {
    CGEventTapEnable(m_eventTapPort, false);
    CFMachPortInvalidate(m_eventTapPort);
    CFRelease(m_eventTapPort);
    m_eventTapPort = nullptr;
  }
  // FIXME -- allow system to enter power saving mode

  if (m_clipboardTimer != nullptr) {
    m_events->removeHandler(EventTypes::Timer, m_clipboardTimer);
    m_events->deleteTimer(m_clipboardTimer);
    m_clipboardTimer = nullptr;
  }

  if (m_axTimer != nullptr) {
    m_events->removeHandler(EventTypes::Timer, m_axTimer);
    m_events->deleteTimer(m_axTimer);
    m_axTimer = nullptr;
  }

  m_isOnComputer = m_isPrimary;
}

void OSXComputer::enter()
{
  m_isOnComputer = true;
  s_away = false;
  showCursor();

  if (m_isPrimary) {
    hideCursorShields();
    m_rehideAttempts = 0;

    // re-couple the mouse to the cursor, undoing the capture from leave()
    CGAssociateMouseAndMouseCursorPosition(true);
    setZeroSuppressionInterval();
  } else {
    // reset buttons
    m_buttonState.reset();

    const auto result = IOPMAssertionDeclareUserActivity(
        CFSTR("Deskflow client entry"), kIOPMUserActiveLocal, &m_userActivityAssertionID
    );
    if (result != kIOReturnSuccess) {
      LOG_WARN("failed to declare user activity: %d", result);
    }

    avoidSupression();
  }
}

bool OSXComputer::canLeave()
{
  return true;
}

void OSXComputer::leave()
{
  if (!m_isPrimary) {
    hideCursor();
    m_isOnComputer = false;
    return;
  }

  const CGPoint park = updateParkedCursor();

  // the client gets the Command release, so an open app switcher would stay up and keep the cursor visible. it can't
  // be open without Command held, which also covers a release the tap missed
  const bool commandHeld = (CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState) & kCGEventFlagMaskCommand) != 0;
  if (m_appSwitcherOpen.exchange(false) && commandHeld) {
    postLocalEscape(kCGEventFlagMaskCommand);
    LOG_DEBUG("closing app switcher");
  }

  const CGPoint exit = liveCursorPosition();

  setBlankCursorNow();
  expectWarpFrom(exit);

  // away before the warp, so no event reaches an app at the park point: from here the tap sends them all to the
  // client. hideCursor() re-couples, so it goes first
  hideCursor();
  avoidHesitatingCursor();
  CGAssociateMouseAndMouseCursorPosition(false);
  m_isOnComputer = false;
  s_away = true;

  // move off the dock before the shield covers it, or the dock stays magnified
  CGWarpMouseCursorPosition(park);

  // a warp sends no event, and the dock only lets go of the cursor (and unmagnifies) when it sees one leave it.
  // the park guard takes this move, so no app under the park point sees hover.
  // posted below our hid tap, so onMouseMove never sees it
  CGEventRef parkMove = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, park, kCGMouseButtonLeft);
  CGEventPost(kCGSessionEventTap, parkMove);
  CFRelease(parkMove);

  LOG_DEBUG(
      "parking cursor, exit: %.2f,%.2f, park: %.0f,%.0f, warp: %+.2f,%+.2f", exit.x, exit.y, park.x, park.y,
      park.x - exit.x, park.y - exit.y
  );

  showCursorShields();
  placeParkGuard(park); // in case the dock moved since, for the next leave
  m_rehideAttempts = 1;

  // escape works if it has finished opening. if it's still opening, the dock tells us when it has
  watchMissionControl();
  closeMissionControl();
}

bool OSXComputer::setClipboard(ClipboardID, const IClipboard *src)
{
  if (src != nullptr) {
    LOG_DEBUG("setting clipboard");
    Clipboard::copy(&m_pasteboard, src);
  }
  return true;
}

void OSXComputer::checkClipboards()
{
  LOG_VERBOSE("checking clipboard");
  if (m_pasteboard.synchronize()) {
    LOG_DEBUG("clipboard changed");
    sendClipboardEvent(EventTypes::ClipboardGrabbed, kClipboardClipboard);
    sendClipboardEvent(EventTypes::ClipboardGrabbed, kClipboardSelection);
  }
}

void OSXComputer::openScreensaver(bool notify)
{
  m_screensaverNotify = notify;
  if (!m_screensaverNotify) {
    m_screensaver->disable();
  }
}

void OSXComputer::closeScreensaver()
{
  if (!m_screensaverNotify) {
    m_screensaver->enable();
  }
}

void OSXComputer::screensaver(bool activate)
{
  if (activate) {
    m_screensaver->activate();
  } else {
    m_screensaver->deactivate();
  }
}

void OSXComputer::resetOptions()
{
  // no options
}

void OSXComputer::setOptions(const OptionsList &)
{
  // no options
}

void OSXComputer::setSequenceNumber(uint32_t seqNum)
{
  m_sequenceNumber = seqNum;
}

bool OSXComputer::appSwitcherOpenAfter(bool open, CGEventType type, CGKeyCode key, CGEventFlags flags)
{
  switch (type) {
  case kCGEventKeyDown:
    return (key == kVK_Tab && (flags & kCGEventFlagMaskCommand) != 0) || (open && key != kVK_Escape);
  case kCGEventFlagsChanged:
    return open && (flags & kCGEventFlagMaskCommand) != 0;
  case kCGEventLeftMouseDown:
  case kCGEventRightMouseDown:
  case kCGEventOtherMouseDown:
    return false;
  default:
    return open;
  }
}

// the show keeps the hide count balanced, so that one show in enter() is enough
bool OSXComputer::rehideCursorWith(const CursorHideDeps &deps)
{
  deps.show();
  deps.hide();

  // a return can come between the caller's check and the hide, and the one show in enter() may already be spent. an
  // extra show does nothing once the cursor is visible, but an extra hide would keep it hidden after the return
  if (!deps.isAway()) {
    deps.show();
    LOG_DEBUG("returned while hiding the cursor again, showed it");
    return true;
  }
  return !deps.isVisible();
}

// if anything shows the cursor here, as the lock screen does, only the tip of the arrow is on screen. mid-edge is clear
// of hot corners and the menu bar
CGPoint OSXComputer::parkPointOnEdge(const std::vector<CGRect> &displays, bool dockOnRight, CGPoint fallback)
{
  if (displays.empty()) {
    return fallback;
  }

  // no display can be beyond the edge chosen, so the cursor can't cross onto one
  const CGRect edgeDisplay = *std::ranges::max_element(displays, {}, [&](const CGRect &bounds) {
    return dockOnRight ? CGRectGetMaxY(bounds) : CGRectGetMaxX(bounds);
  });

  if (dockOnRight) {
    return CGPointMake(floor(CGRectGetMidX(edgeDisplay)), CGRectGetMaxY(edgeDisplay) - 1);
  }
  return CGPointMake(CGRectGetMaxX(edgeDisplay) - 1, floor(CGRectGetMidY(edgeDisplay)));
}

bool OSXComputer::isUnknownWarp(
    int32_t dx, int32_t dy, std::chrono::steady_clock::time_point now,
    std::chrono::steady_clock::time_point expectedUntil
)
{
  return now < expectedUntil && abs(dx) + abs(dy) >= UnknownWarpMinimumDistance;
}

bool OSXComputer::isPrimary() const
{
  return m_isPrimary;
}

void OSXComputer::sendEvent(EventTypes type, void *data) const
{
  m_events->addEvent(Event(type, getEventTarget(), data));
}

void OSXComputer::sendClipboardEvent(EventTypes type, ClipboardID id) const
{
  ClipboardInfo *info = (ClipboardInfo *)malloc(sizeof(ClipboardInfo));
  info->m_id = id;
  info->m_sequenceNumber = m_sequenceNumber;
  sendEvent(type, info);
}

void OSXComputer::handleSystemEvent(const Event &event)
{
  EventRef *carbonEvent = static_cast<EventRef *>(event.getData());
  assert(carbonEvent != nullptr);

  uint32_t eventClass = GetEventClass(*carbonEvent);

  switch (eventClass) {
  case kEventClassMouse:
    switch (GetEventKind(*carbonEvent)) {
    case kDeskflowEventMouseScroll: {
      OSStatus r;
      long xScroll;
      long yScroll;

      // get scroll amount
      r = GetEventParameter(
          *carbonEvent, kDeskflowMouseScrollAxisX, typeSInt32, nullptr, sizeof(xScroll), nullptr, &xScroll
      );
      if (r != noErr) {
        xScroll = 0;
      }
      r = GetEventParameter(
          *carbonEvent, kDeskflowMouseScrollAxisY, typeSInt32, nullptr, sizeof(yScroll), nullptr, &yScroll
      );
      if (r != noErr) {
        yScroll = 0;
      }

      if (xScroll != 0 || yScroll != 0) {
        onMouseWheel(-mapScrollWheelToDeskflow(xScroll), mapScrollWheelToDeskflow(yScroll));
      }
    }
    }
    break;

  case kEventClassKeyboard:
    switch (GetEventKind(*carbonEvent)) {
    case kEventHotKeyPressed:
    case kEventHotKeyReleased:
      onHotKey(*carbonEvent);
      break;
    }

    break;

  case kEventClassWindow:
    // 2nd param was formerly GetWindowEventTarget(m_userInputWindow) which is 32-bit only,
    // however as m_userInputWindow is never initialized to anything we can take advantage of
    // the fact that GetWindowEventTarget(nullptr) == nullptr
    SendEventToEventTarget(*carbonEvent, nullptr);
    switch (GetEventKind(*carbonEvent)) {
    case kEventWindowActivated:
      LOG_VERBOSE("window activated");
      break;

    case kEventWindowDeactivated:
      LOG_VERBOSE("window deactivated");
      break;

    case kEventWindowFocusAcquired:
      LOG_VERBOSE("focus acquired");
      break;

    case kEventWindowFocusRelinquish:
      LOG_VERBOSE("focus released");
      break;
    }
    break;

  default:
    SendEventToEventTarget(*carbonEvent, GetEventDispatcherTarget());
    break;
  }
}

bool OSXComputer::onMouseMove(CGEventRef event)
{
  if (m_isOnComputer) {
    // motion on primary computer.  the event may have been queued a while, so
    // query the live cursor position rather than the stale event position.
    CGEventRef posEvent = CGEventCreate(NULL);
    CGPoint pos = CGEventGetLocation(posEvent);
    CFRelease(posEvent);
    CGFloat mx = pos.x;
    CGFloat my = pos.y;

    LOG_VERBOSE("mouse move %+f,%+f", mx, my);

    CGFloat x = mx - m_xCursor;
    CGFloat y = my - m_yCursor;

    if ((x == 0 && y == 0) || (mx == m_xCenter && mx == m_yCenter)) {
      return true;
    }

    m_xCursor = (int32_t)mx;
    m_yCursor = (int32_t)my;

    sendEvent(EventTypes::PrimaryComputerMotionOnPrimary, MotionInfo::alloc(m_xCursor, m_yCursor));
  } else {
    // motion on secondary computer.  the cursor is frozen (see leave()), so read
    // raw deltas from the event instead of diffing position.
    int32_t dx = (int32_t)CGEventGetIntegerValueField(event, kCGMouseEventDeltaX);
    int32_t dy = (int32_t)CGEventGetIntegerValueField(event, kCGMouseEventDeltaY);

    LOG_VERBOSE("mouse delta %+d,%+d", dx, dy);

    // the capture can be undone by a foreground app, so pin the cursor if it drifts
    const CGPoint live = liveCursorPosition();
    if (!CGPointEqualToPoint(live, parkedCursor())) {
      LOG_DEBUG("cursor drifted while away, pinning: %+f,%+f", live.x, live.y);
      pinCursorAtPark(live);
    }

    // the dock refuses the hide in leave(), and keeps refusing for a while after a slow approach. later, the lock
    // screen shows the cursor, and so does crossing onto another display, while the reported position stays parked
    if (m_rehideAttempts == 0 && CGCursorIsVisible()) {
      LOG_DEBUG("cursor shown while away, hiding it again");
      m_rehideAttempts = 1;
      setBlankCursorLater();
    }
    if (m_rehideAttempts > 0) {
      if (rehideCursor(m_displayID)) {
        LOG_DEBUG("re-hid cursor while away, attempts: %d", m_rehideAttempts.load());
        m_rehideAttempts = 0;
      } else {
        m_rehideAttempts++;
        closeMissionControl();
      }
    }

    std::unique_lock lock(m_parkMutex);
    // usually the first event after the warp carries it, but not always, so only remove it from one that looks like it
    if (m_warpPendingEvents > 0) {
      const auto realDx = dx - (int32_t)lround(m_warpDelta.x);
      const auto realDy = dy - (int32_t)lround(m_warpDelta.y);
      if (abs(realDx) + abs(realDy) < abs(dx) + abs(dy)) {
        LOG_DEBUG("removing park warp from mouse delta: %+d,%+d, remaining: %+d,%+d", dx, dy, realDx, realDy);
        dx = realDx;
        dy = realDy;
        m_warpPendingEvents = 0;
      } else {
        m_warpPendingEvents--;
        LOG_DEBUG("mouse delta without park warp: %+d,%+d, events left to wait: %d", dx, dy, m_warpPendingEvents);
      }
    }
    if (isUnknownWarp(dx, dy, std::chrono::steady_clock::now(), m_unknownWarpsUntil)) {
      LOG_DEBUG("dropping mouse delta that looks like a warp: %+d,%+d", dx, dy);
      return true;
    }
    lock.unlock();

    if (dx != 0 || dy != 0) {
      sendEvent(EventTypes::PrimaryComputerMotionOnSecondary, MotionInfo::alloc(dx, dy));
    }
  }

  return true;
}

bool OSXComputer::onMouseButton(bool pressed, uint16_t macButton)
{
  // Buttons 2 and 3 are inverted on the mac
  ButtonID button = mapMacButtonToDeskflow(macButton);

  if (pressed) {
    LOG_VERBOSE("event: button press button=%d", button);
    if (button != kButtonNone) {
      KeyModifierMask mask = m_keyState->getActiveModifiers();
      sendEvent(EventTypes::PrimaryComputerButtonDown, ButtonInfo::alloc(button, mask));
    }
  } else {
    LOG_VERBOSE("event: button release button=%d", button);
    if (button != kButtonNone) {
      KeyModifierMask mask = m_keyState->getActiveModifiers();
      sendEvent(EventTypes::PrimaryComputerButtonUp, ButtonInfo::alloc(button, mask));
    }
  }

  return true;
}

bool OSXComputer::onMouseWheel(int32_t xDelta, int32_t yDelta) const
{
  LOG_VERBOSE("event: button wheel delta=%+d,%+d", xDelta, yDelta);
  sendEvent(EventTypes::PrimaryComputerWheel, WheelInfo::alloc(xDelta, yDelta));
  return true;
}

void OSXComputer::displayReconfigurationCallback(
    CGDirectDisplayID displayID, CGDisplayChangeSummaryFlags flags, void *inUserData
)
{
  OSXComputer *computer = (OSXComputer *)inUserData;

  // Closing or opening the lid when an external monitor is
  // connected causes an kCGDisplayBeginConfigurationFlag event
  CGDisplayChangeSummaryFlags mask = kCGDisplayBeginConfigurationFlag | kCGDisplayMovedFlag | kCGDisplaySetModeFlag |
                                     kCGDisplayAddFlag | kCGDisplayRemoveFlag | kCGDisplayEnabledFlag |
                                     kCGDisplayDisabledFlag | kCGDisplayMirrorFlag | kCGDisplayUnMirrorFlag |
                                     kCGDisplayDesktopShapeChangedFlag;

  LOG_VERBOSE("event: display was reconfigured: %x %x %x", flags, mask, flags & mask);

  if (flags & mask) { /* Something actually did change */
    LOG_VERBOSE("event: computer changed shape; refreshing dimensions");
    if (!computer->updateComputerShape(displayID, flags)) {
      LOG_ERR("failed to update computer shape during display reconfiguration");
    } else if (computer->m_isPrimary) {
      placeParkGuard(computer->parkPoint());
      computer->m_events->addEvent(Event(EventTypes::OsxComputerRecaptureCursor, computer->getEventTarget()));
    }
  }
}

bool OSXComputer::onKey(CGEventRef event)
{
  CGEventType eventKind = CGEventGetType(event);

  // get the key and active modifiers
  uint32_t virtualKey = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
  CGEventFlags macMask = CGEventGetFlags(event);
  LOG_VERBOSE("event: Key event kind: %d, keycode=%d", eventKind, virtualKey);

  // Special handling to track state of modifiers
  if (eventKind == kCGEventFlagsChanged) {
    // get old and new modifier state
    KeyModifierMask oldMask = getActiveModifiers();
    KeyModifierMask newMask = m_keyState->mapModifiersFromOSX(macMask);
    m_keyState->handleModifierKeys(getEventTarget(), oldMask, newMask);

    // if the current set of modifiers exactly matches a modifiers-only
    // hot key then generate a hot key down event.
    if (m_activeModifierHotKey == 0) {
      if (m_modifierHotKeys.count(newMask) > 0) {
        m_activeModifierHotKey = m_modifierHotKeys[newMask];
        m_activeModifierHotKeyMask = newMask;
        m_events->addEvent(
            Event(EventTypes::PrimaryComputerHotkeyDown, getEventTarget(), HotKeyInfo::alloc(m_activeModifierHotKey))
        );
      }
    }

    // if a modifiers-only hot key is active and should no longer be
    // then generate a hot key up event.
    else if (m_activeModifierHotKey != 0) {
      KeyModifierMask mask = (newMask & m_activeModifierHotKeyMask);
      if (mask != m_activeModifierHotKeyMask) {
        m_events->addEvent(
            Event(EventTypes::PrimaryComputerHotkeyUp, getEventTarget(), HotKeyInfo::alloc(m_activeModifierHotKey))
        );
        m_activeModifierHotKey = 0;
        m_activeModifierHotKeyMask = 0;
      }
    }

    return true;
  }

  // check for hot key
  HotKeyToIDMap::const_iterator i =
      m_hotKeyToIDMap.find(HotKeyItem(virtualKey, m_keyState->mapModifiersToCarbon(macMask) & 0xff00u));
  if (i != m_hotKeyToIDMap.end()) {
    uint32_t id = i->second;

    // determine event type
    EventTypes type;
    if (eventKind == kCGEventKeyDown) {
      type = EventTypes::PrimaryComputerHotkeyDown;
    } else if (eventKind == kCGEventKeyUp) {
      type = EventTypes::PrimaryComputerHotkeyUp;
    } else {
      return false;
    }

    m_events->addEvent(Event(type, getEventTarget(), HotKeyInfo::alloc(id)));

    return true;
  }

  // decode event type
  bool down = (eventKind == kCGEventKeyDown);
  bool up = (eventKind == kCGEventKeyUp);
  bool isRepeat = (CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) == 1);

  // map event to keys
  KeyModifierMask mask;
  OSXKeyState::KeyIDs keys;
  KeyButton button = m_keyState->mapKeyFromEvent(keys, &mask, event);
  if (button == 0) {
    return false;
  }

  // check for AltGr in mask.  if set we send neither the AltGr nor
  // the super modifiers to clients then remove AltGr before passing
  // the modifiers to onKey.
  KeyModifierMask sendMask = (mask & ~KeyModifierAltGr);
  if ((mask & KeyModifierAltGr) != 0) {
    sendMask &= ~KeyModifierSuper;
  }
  mask &= ~KeyModifierAltGr;

  // update button state
  if (down) {
    m_keyState->onKey(button, true, mask);
  } else if (up) {
    if (!m_keyState->isKeyDown(button)) {
      // up event for a dead key.  throw it away.
      return false;
    }
    m_keyState->onKey(button, false, mask);
  }

  // send key events
  for (OSXKeyState::KeyIDs::const_iterator i = keys.begin(); i != keys.end(); ++i) {
    m_keyState->sendKeyEvent(getEventTarget(), down, isRepeat, *i, sendMask, 1, button);
  }

  return true;
}

void OSXComputer::onMediaKey(CGEventRef event)
{
  KeyID keyID;
  bool down;
  bool isRepeat;

  if (!getMediaKeyEventInfo(event, &keyID, &down, &isRepeat)) {
    LOG_ERR("Failed to decode media key event");
    return;
  }

  LOG_VERBOSE("Media key event: keyID=0x%02x, %s, repeat=%s", keyID, (down ? "down" : "up"), (isRepeat ? "yes" : "no"));

  KeyButton button = 0;
  KeyModifierMask mask = m_keyState->getActiveModifiers();
  m_keyState->sendKeyEvent(getEventTarget(), down, isRepeat, keyID, mask, 1, button);
}

bool OSXComputer::onHotKey(EventRef event) const
{
  // get the hotkey id
  EventHotKeyID hkid;
  GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof(EventHotKeyID), nullptr, &hkid);
  uint32_t id = hkid.id;

  // determine event type
  EventTypes type;
  uint32_t eventKind = GetEventKind(event);
  if (eventKind == kEventHotKeyPressed) {
    type = EventTypes::PrimaryComputerHotkeyDown;
  } else if (eventKind == kEventHotKeyReleased) {
    type = EventTypes::PrimaryComputerHotkeyUp;
  } else {
    return false;
  }

  m_events->addEvent(Event(type, getEventTarget(), HotKeyInfo::alloc(id)));

  return true;
}

ButtonID OSXComputer::mapDeskflowButtonToMac(uint16_t button) const
{
  switch (button) {
  case 1:
    return kButtonLeft;
  case 2:
    return kMacButtonMiddle;
  case 3:
    return kMacButtonRight;
  case 4:
    return kButtonExtra0;
  case 5:
    return kButtonExtra1;
  default:
    return kButtonNone;
  }
}

ButtonID OSXComputer::mapMacButtonToDeskflow(uint16_t macButton) const
{
  switch (macButton) {
  case 1:
    return kButtonLeft;
  case 2:
    return kButtonRight;
  case 3:
    return kButtonMiddle;
  case 4:
    return kButtonExtra0;
  case 5:
    return kButtonExtra1;
  default:
    return kButtonNone;
  }
}

int32_t OSXComputer::mapScrollWheelToDeskflow(int32_t x) const
{
  // return accelerated scrolling
  double d = (1.0 + getScrollSpeed()) * x;
  return static_cast<int32_t>(120.0 * d);
}

double OSXComputer::getScrollSpeed() const
{
  double scaling = 0.0;

  CFPropertyListRef pref = ::CFPreferencesCopyValue(
      CFSTR("com.apple.scrollwheel.scaling"), kCFPreferencesAnyApplication, kCFPreferencesCurrentUser,
      kCFPreferencesAnyHost
  );
  if (pref != nullptr) {
    CFTypeID id = CFGetTypeID(pref);
    if (id == CFNumberGetTypeID()) {
      CFNumberRef value = static_cast<CFNumberRef>(pref);
      if (CFNumberGetValue(value, kCFNumberDoubleType, &scaling)) {
        if (scaling < 0.0) {
          scaling = 0.0;
        }
      }
    }
    CFRelease(pref);
  }

  return scaling;
}

void OSXComputer::updateButtons()
{
  uint32_t buttons = GetCurrentButtonState();

  m_buttonState.overwrite(buttons);
}

IKeyState *OSXComputer::getKeyState() const
{
  return m_keyState;
}

bool OSXComputer::updateComputerShape(const CGDirectDisplayID, const CGDisplayChangeSummaryFlags flags)
{
  return updateComputerShape();
}

bool OSXComputer::updateComputerShape()
{
  // get info for each display
  CGDisplayCount displayCount = 0;

  if (CGGetActiveDisplayList(0, nullptr, &displayCount) != CGDisplayNoErr) {
    return false;
  }

  if (displayCount == 0) {
    return false;
  }

  CGDirectDisplayID *displays = new CGDirectDisplayID[displayCount];
  if (displays == nullptr) {
    return false;
  }

  if (CGGetActiveDisplayList(displayCount, displays, &displayCount) != CGDisplayNoErr) {
    delete[] displays;
    return false;
  }

  // get smallest rect enclosing all display rects
  CGRect totalBounds = CGRectZero;
  for (CGDisplayCount i = 0; i < displayCount; ++i) {
    CGRect bounds = CGDisplayBounds(displays[i]);
    totalBounds = CGRectUnion(totalBounds, bounds);
  }

  // get shape of default computer
  m_x = (int32_t)totalBounds.origin.x;
  m_y = (int32_t)totalBounds.origin.y;
  m_w = (int32_t)totalBounds.size.width;
  m_h = (int32_t)totalBounds.size.height;

  // get center of default computer
  CGDirectDisplayID main = CGMainDisplayID();
  const CGRect rect = CGDisplayBounds(main);
  m_xCenter = (rect.origin.x + rect.size.width) / 2;
  m_yCenter = (rect.origin.y + rect.size.height) / 2;

  delete[] displays;
  // We want to notify the peer computer whether we are primary computer or not
  sendEvent(EventTypes::ComputerShapeChanged);

  LOG_DEBUG(
      "computer shape: center=%d,%d size=%dx%d on %u %s", m_x, m_y, m_w, m_h, displayCount,
      (displayCount == 1) ? "display" : "displays"
  );

  return true;
}

#pragma mark -

//
// FAST USER SWITCH NOTIFICATION SUPPORT
//
// OSXComputer::userSwitchCallback(void*)
//
// gets called if a fast user switch occurs
//

pascal OSStatus OSXComputer::userSwitchCallback(EventHandlerCallRef nextHandler, EventRef theEvent, void *inUserData)
{
  OSXComputer *computer = (OSXComputer *)inUserData;
  uint32_t kind = GetEventKind(theEvent);
  IEventQueue *events = computer->getEvents();

  if (kind == kEventSystemUserSessionDeactivated) {
    LOG_DEBUG("user session deactivated");
    events->addEvent(Event(EventTypes::ComputerSuspend, computer->getEventTarget()));
  } else if (kind == kEventSystemUserSessionActivated) {
    LOG_DEBUG("user session activated");
    events->addEvent(Event(EventTypes::ComputerResume, computer->getEventTarget()));
  }
  return (CallNextEventHandler(nextHandler, theEvent));
}

#pragma mark -

//
// SLEEP/WAKEUP NOTIFICATION SUPPORT
//
// OSXComputer::watchSystemPowerThread(void*)
//
// main of thread monitoring system power (sleep/wakup) using a CFRunLoop
//

void OSXComputer::watchSystemPowerThread(const void *)
{
  io_object_t notifier;
  IONotificationPortRef notificationPortRef;
  CFRunLoopSourceRef runloopSourceRef = 0;

  m_pmRunloop = CFRunLoopGetCurrent();
  // install system power change callback
  m_pmRootPort = IORegisterForSystemPower(this, &notificationPortRef, powerChangeCallback, &notifier);
  if (m_pmRootPort == 0) {
    LOG_WARN("IORegisterForSystemPower failed");
  } else {
    runloopSourceRef = IONotificationPortGetRunLoopSource(notificationPortRef);
    CFRunLoopAddSource(m_pmRunloop, runloopSourceRef, kCFRunLoopCommonModes);
  }

  // thread is ready
  {
    Lock lock(m_pmMutex);
    *m_pmThreadReady = true;
    m_pmThreadReady->signal();
  }

  // if we were unable to initialize then exit.  we must do this after
  // setting m_pmThreadReady to true otherwise the parent thread will
  // block waiting for it.
  if (m_pmRootPort == 0) {
    LOG_WARN("failed to init watchSystemPowerThread");
    return;
  }

  LOG_DEBUG("started watchSystemPowerThread");

  LOG_DEBUG("waiting for event loop");
  m_events->waitForReady();

  {
    Lock lockCarbon(m_carbonLoopMutex);
    if (*m_carbonLoopReady == false) {

      // we signalling carbon loop ready before starting
      // unless we know how to do it within the loop
      LOG_DEBUG("signalling carbon loop ready");

      *m_carbonLoopReady = true;
      m_carbonLoopReady->signal();
    }
  }

  // start the run loop
  LOG_DEBUG("starting carbon loop");
  CFRunLoopRun();
  LOG_DEBUG("carbon loop has stopped");

  // cleanup
  if (notificationPortRef) {
    CFRunLoopRemoveSource(m_pmRunloop, runloopSourceRef, kCFRunLoopDefaultMode);
    CFRunLoopSourceInvalidate(runloopSourceRef);
    CFRelease(runloopSourceRef);
  }

  Lock lock(m_pmMutex);
  IODeregisterForSystemPower(&notifier);
  m_pmRootPort = 0;
  LOG_DEBUG("stopped watchSystemPowerThread");
}

void OSXComputer::powerChangeCallback(void *refcon, io_service_t service, natural_t messageType, void *messageArg)
{
  ((OSXComputer *)refcon)->handlePowerChangeRequest(messageType, messageArg);
}

void OSXComputer::handlePowerChangeRequest(natural_t messageType, void *messageArg)
{
  // we've received a power change notification
  switch (messageType) {
  case kIOMessageSystemWillSleep:
    // OSXComputer has to handle this in the main thread so we have to
    // queue a confirm sleep event here.  we actually don't allow the
    // system to sleep until the event is handled.
    m_events->addEvent(
        Event(EventTypes::OsxComputerConfirmSleep, getEventTarget(), messageArg, Event::EventFlags::DontFreeData)
    );
    return;

  case kIOMessageSystemHasPoweredOn:
    LOG_DEBUG("system wakeup");
    m_events->addEvent(Event(EventTypes::ComputerResume, getEventTarget()));
    break;

  default:
    break;
  }

  Lock lock(m_pmMutex);
  if (m_pmRootPort != 0) {
    IOAllowPowerChange(m_pmRootPort, (long)messageArg);
  }
}

void OSXComputer::handleConfirmSleep(const Event &event)
{
  long messageArg = (long)event.getData();
  if (messageArg != 0) {
    Lock lock(m_pmMutex);
    if (m_pmRootPort != 0) {
      // deliver suspend event immediately.
      m_events->addEvent(
          Event(EventTypes::ComputerSuspend, getEventTarget(), nullptr, Event::EventFlags::DeliverImmediately)
      );

      LOG_DEBUG("system will sleep");
      IOAllowPowerChange(m_pmRootPort, messageArg);
    }
  }
}

void OSXComputer::removeRecaptureObservers()
{
  m_events->removeHandler(EventTypes::OsxComputerRecaptureCursor, getEventTarget());
  auto remove = [](NSNotificationCenter *center, void *&observer) {
    if (observer != nullptr) {
      [center removeObserver:(id)observer];
      [(id)observer release];
      observer = nullptr;
    }
  };
  remove(NSWorkspace.sharedWorkspace.notificationCenter, m_screensDidWakeObserver);
  remove(NSDistributedNotificationCenter.defaultCenter, m_screenLockedObserver);
}

CGPoint OSXComputer::parkPoint() const
{
  // while the displays sleep there's no edge to choose, so keep the last one
  return parkPointOffScreenEdge(parkedCursor());
}

CGPoint OSXComputer::updateParkedCursor()
{
  const CGPoint park = parkPoint();
  std::scoped_lock lock(m_parkMutex);
  m_parkedCursor = park;
  return park;
}

CGPoint OSXComputer::parkedCursor() const
{
  std::scoped_lock lock(m_parkMutex);
  return m_parkedCursor;
}

// one of the next few raw deltas includes the warp distance, which would bounce back onto this computer
void OSXComputer::expectWarpFrom(CGPoint from)
{
  std::scoped_lock lock(m_parkMutex);
  m_warpDelta = CGPointMake(m_parkedCursor.x - from.x, m_parkedCursor.y - from.y);
  m_warpPendingEvents = WarpPendingEventLimit;
}

void OSXComputer::expectUnknownWarps()
{
  std::scoped_lock lock(m_parkMutex);
  m_unknownWarpsUntil = std::chrono::steady_clock::now() + UnknownWarpTime;
}

// the cursor may have been moved by macOS, or pinned to a park point that's gone, so the warp's delta can differ from
// the one expected, and a display change can warp several times in a row
void OSXComputer::pinCursorAtPark(CGPoint from)
{
  expectUnknownWarps();
  const CGPoint park = parkedCursor();
  CGWarpMouseCursorPosition(park);
  CGAssociateMouseAndMouseCursorPosition(false);
  if (!CGPointEqualToPoint(from, park)) {
    expectWarpFrom(from);
  }
}

void OSXComputer::recaptureCursor()
{
  if (!m_isPrimary || m_isOnComputer) {
    return;
  }

  // while the cursor is frozen, macOS seems to keep a hidden position that follows the mouse, and the next warp's raw
  // delta starts from there. set before the park point changes, since onMouseMove can then warp first
  expectUnknownWarps();

  // the old park point may be on a display that's gone, where the cursor can't be pinned
  updateParkedCursor();

  // macOS also resets the blank cursor image, which the shields set again
  showCursorShields();

  // if this fails, onMouseMove keeps trying
  const bool hidden = rehideCursor(m_displayID);

  // also freezes it again, which the lock or wake may have undone
  const CGPoint live = liveCursorPosition();
  pinCursorAtPark(live);

  LOG_DEBUG("recaptured cursor while away, was at: %.2f,%.2f, visible: %d", live.x, live.y, !hidden);
}

bool OSXComputer::checkAXPermissions()
{
  if (AXIsProcessTrusted()) {
    return true;
  }
  LOG_CRIT("process is not trusted anymore, quitting");
  disable();
  App &app = App::instance();
  app.getEvents()->addEvent(Event(EventTypes::Quit, nullptr, new ExitEventData(s_exitFailed)));
  return false;
}

#pragma mark -

//
// GLOBAL HOTKEY OPERATING MODE SUPPORT (10.3)
//
// CoreGraphics private API (OSX 10.3)
// Source: http://ichiro.nnip.org/osx/Cocoa/GlobalHotkey.html
//
// We load the functions dynamically because they're not available in
// older SDKs.  We don't use weak linking because we want users of
// older SDKs to build an app that works on newer systems and older
// SDKs will not provide the symbols.
//
// FIXME: This is hosed as of OS 10.5; patches to repair this are
// a good thing.
//
#if 0

#ifdef __cplusplus
extern "C" {
#endif

typedef int CGSConnection;
typedef enum {
  CGSGlobalHotKeyEnable = 0,
  CGSGlobalHotKeyDisable = 1,
} CGSGlobalHotKeyOperatingMode;

extern CGSConnection _CGSDefaultConnection(void) WEAK_IMPORT_ATTRIBUTE;
extern CGError CGSGetGlobalHotKeyOperatingMode(CGSConnection connection, CGSGlobalHotKeyOperatingMode *mode) WEAK_IMPORT_ATTRIBUTE;
extern CGError CGSSetGlobalHotKeyOperatingMode(CGSConnection connection, CGSGlobalHotKeyOperatingMode mode) WEAK_IMPORT_ATTRIBUTE;

typedef CGSConnection (*_CGSDefaultConnection_t)(void);
typedef CGError (*CGSGetGlobalHotKeyOperatingMode_t)(CGSConnection connection, CGSGlobalHotKeyOperatingMode *mode);
typedef CGError (*CGSSetGlobalHotKeyOperatingMode_t)(CGSConnection connection, CGSGlobalHotKeyOperatingMode mode);

static _CGSDefaultConnection_t				s__CGSDefaultConnection;
static CGSGetGlobalHotKeyOperatingMode_t	s_CGSGetGlobalHotKeyOperatingMode;
static CGSSetGlobalHotKeyOperatingMode_t	s_CGSSetGlobalHotKeyOperatingMode;

#ifdef __cplusplus
}
#endif

#define LOOKUP(name_)                                                                                                  \
  s_##name_ = nullptr;                                                                                                 \
  if (NSIsSymbolNameDefinedWithHint("_" #name_, "CoreGraphics")) {                                                     \
    s_##name_ = (name_##_t)NSAddressOfSymbol(NSLookupAndBindSymbolWithHint("_" #name_, "CoreGraphics"));               \
  }

bool OSXComputer::isGlobalHotKeyOperatingModeAvailable()
{
  if (!s_testedForGHOM) {
    s_testedForGHOM = true;
    LOOKUP(_CGSDefaultConnection);
    LOOKUP(CGSGetGlobalHotKeyOperatingMode);
    LOOKUP(CGSSetGlobalHotKeyOperatingMode);
    s_hasGHOM = (s__CGSDefaultConnection != nullptr &&
                 s_CGSGetGlobalHotKeyOperatingMode != nullptr &&
                 s_CGSSetGlobalHotKeyOperatingMode != nullptr);
  }
  return s_hasGHOM;
}

void OSXComputer::setGlobalHotKeysEnabled(bool enabled)
{
  if (isGlobalHotKeyOperatingModeAvailable()) {
    CGSConnection conn = s__CGSDefaultConnection();

    CGSGlobalHotKeyOperatingMode mode;
    s_CGSGetGlobalHotKeyOperatingMode(conn, &mode);

    if (enabled && mode == CGSGlobalHotKeyDisable) {
      s_CGSSetGlobalHotKeyOperatingMode(conn, CGSGlobalHotKeyEnable);
    }
    else if (!enabled && mode == CGSGlobalHotKeyEnable) {
      s_CGSSetGlobalHotKeyOperatingMode(conn, CGSGlobalHotKeyDisable);
    }
  }
}

bool OSXComputer::getGlobalHotKeysEnabled()
{
  CGSGlobalHotKeyOperatingMode mode;
  if (isGlobalHotKeyOperatingModeAvailable()) {
    CGSConnection conn = s__CGSDefaultConnection();
    s_CGSGetGlobalHotKeyOperatingMode(conn, &mode);
  }
  else {
    mode = CGSGlobalHotKeyEnable;
  }
  return (mode == CGSGlobalHotKeyEnable);
}

#endif

//
// OSXComputer::HotKeyItem
//

OSXComputer::HotKeyItem::HotKeyItem(uint32_t keycode, uint32_t mask) : m_ref(nullptr), m_keycode(keycode), m_mask(mask)
{
  // do nothing
}

OSXComputer::HotKeyItem::HotKeyItem(EventHotKeyRef ref, uint32_t keycode, uint32_t mask)
    : m_ref(ref),
      m_keycode(keycode),
      m_mask(mask)
{
  // do nothing
}

EventHotKeyRef OSXComputer::HotKeyItem::getRef() const
{
  return m_ref;
}

bool OSXComputer::HotKeyItem::operator<(const HotKeyItem &x) const
{
  return (m_keycode < x.m_keycode || (m_keycode == x.m_keycode && m_mask < x.m_mask));
}

// Quartz event tap support for the secondary display. This makes sure that we
// will show the cursor if a local event comes in while deskflow has the cursor
// off the computer.
CGEventRef
OSXComputer::handleCGInputEventSecondary(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon)
{
  // this fix is really screwing with the correct show/hide behavior. it
  // should be tested better before reintroducing.
  return event;

  OSXComputer *computer = (OSXComputer *)refcon;
  if (computer->m_cursorHidden && type == kCGEventMouseMoved) {

    CGPoint pos = CGEventGetLocation(event);
    if (pos.x != computer->m_xCenter || pos.y != computer->m_yCenter) {

      LOG_DEBUG("show cursor on secondary, type=%d pos=%d,%d", type, pos.x, pos.y);
      computer->showCursor();
    }
  }
  return event;
}

// Quartz event tap support
CGEventRef OSXComputer::handleCGInputEvent(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon)
{
  OSXComputer *computer = (OSXComputer *)refcon;

  if (computer->m_isOnComputer) {
    computer->m_appSwitcherOpen = appSwitcherOpenAfter(
        computer->m_appSwitcherOpen, type, (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode),
        CGEventGetFlags(event)
    );
  }

  switch (type) {
  case kCGEventLeftMouseDown:
  case kCGEventRightMouseDown:
  case kCGEventOtherMouseDown:
    computer->onMouseButton(true, CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber) + 1);
    break;
  case kCGEventLeftMouseUp:
  case kCGEventRightMouseUp:
  case kCGEventOtherMouseUp:
    computer->onMouseButton(false, CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber) + 1);
    break;
  case kCGEventLeftMouseDragged:
  case kCGEventRightMouseDragged:
  case kCGEventOtherMouseDragged:
  case kCGEventMouseMoved:
    // off-computer the cursor is frozen (see leave()), so fall through to consume
    // the move below instead of returning (leaking) it to local apps.
    computer->onMouseMove(event);
    break;
  case kCGEventScrollWheel:
    computer->onMouseWheel(
        computer->mapScrollWheelToDeskflow(CGEventGetIntegerValueField(event, kCGScrollWheelEventDeltaAxis2)),
        computer->mapScrollWheelToDeskflow(CGEventGetIntegerValueField(event, kCGScrollWheelEventDeltaAxis1))
    );
    break;
  case kCGEventKeyDown:
  case kCGEventKeyUp:
  case kCGEventFlagsChanged:
    computer->onKey(event);
    break;
  case kCGEventTapDisabledByTimeout:
    // Re-enable our event-tap if we still have accessibility permissions
    if (computer->checkAXPermissions()) {
      CGEventTapEnable(computer->m_eventTapPort, true);
      LOG_INFO("quartz event tap was disabled by timeout, re-enabling");
    }
    break;
  case kCGEventTapDisabledByUserInput:
    LOG_ERR("quartz event tap was disabled by user input");
    break;
  case NX_NULLEVENT:
    break;
  default:
    if (type == NX_SYSDEFINED) {
      if (isMediaKeyEvent(event)) {
        LOG_VERBOSE("detected media key event");
        computer->onMediaKey(event);
      } else {
        LOG_VERBOSE("ignoring unknown system defined event");
        return event;
      }
      break;
    }

    LOG_VERBOSE("unknown quartz event type: 0x%02x", type);
  }

  if (computer->m_isOnComputer) {
    return event;
  } else {
    return nullptr;
  }
}

void OSXComputer::MouseButtonState::set(uint32_t button, EMouseButtonState state)
{
  bool newState = (state == kMouseButtonDown);
  m_buttons.set(button, newState);
}

bool OSXComputer::MouseButtonState::any()
{
  return m_buttons.any();
}

void OSXComputer::MouseButtonState::reset()
{
  m_buttons.reset();
}

void OSXComputer::MouseButtonState::overwrite(uint32_t buttons)
{
  m_buttons = std::bitset<NumButtonIDs>(buttons);
}

bool OSXComputer::MouseButtonState::test(uint32_t button) const
{
  return m_buttons.test(button);
}

int8_t OSXComputer::MouseButtonState::getFirstButtonDown() const
{
  if (m_buttons.any()) {
    for (unsigned short button = 0; button < m_buttons.size(); button++) {
      if (m_buttons.test(button)) {
        return button;
      }
    }
  }
  return -1;
}

char *OSXComputer::CFStringRefToUTF8String(CFStringRef aString)
{
  if (aString == nullptr) {
    return nullptr;
  }

  CFIndex length = CFStringGetLength(aString);
  CFIndex maxSize = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8);
  char *buffer = (char *)malloc(maxSize);

  if (!CFStringGetCString(aString, buffer, maxSize, kCFStringEncodingUTF8)) {
    free(buffer);
    buffer = nullptr;
  }

  return buffer;
}

void OSXComputer::waitForCarbonLoop() const
{
  if (*m_carbonLoopReady) {
    LOG_DEBUG("carbon loop already ready");
    return;
  }

  Lock lock(m_carbonLoopMutex);

  LOG_DEBUG("waiting for carbon loop");

  double timeout = Arch::time() + kCarbonLoopWaitTimeout;
  while (!*m_carbonLoopReady) {
    m_carbonLoopReady->wait();

    if (Arch::time() > timeout) {
      LOG_DEBUG("carbon loop not ready, waiting again");
      timeout = Arch::time() + kCarbonLoopWaitTimeout;
    }
  }

  LOG_DEBUG("carbon loop ready");
}

std::string OSXComputer::getSecureInputApp() const
{
  if (IsSecureEventInputEnabled()) {
    int secureInputProcessPID = getSecureInputEventPID();
    if (secureInputProcessPID == 0)
      return "unknown";
    return getProcessName(secureInputProcessPID);
  }
  return "";
}

int getSecureInputEventPID()
{
  io_service_t service = MACH_PORT_NULL, service_root = MACH_PORT_NULL;
  mach_port_t masterPort;

  kern_return_t kr = IOMasterPort(MACH_PORT_NULL, &masterPort);
  if (kr != KERN_SUCCESS)
    return 0;

  // IO registry refuses to tap into the root level directly
  // as a workaround access the parent of the top user level
  service = IORegistryEntryFromPath(masterPort, kIOServicePlane ":/");
  IORegistryEntryGetParentEntry(service, kIOServicePlane, &service_root);

  std::unique_ptr<std::remove_pointer<CFTypeRef>::type, decltype(&CFRelease)> consoleUsers(
      IORegistryEntrySearchCFProperty(
          service_root, kIOServicePlane, CFSTR("IOConsoleUsers"), nullptr,
          kIORegistryIterateParents | kIORegistryIterateRecursively
      ),
      CFRelease
  );
  if (!consoleUsers)
    return 0;

  CFTypeID type = CFGetTypeID(consoleUsers.get());
  if (type != CFArrayGetTypeID())
    return 0;

  CFTypeRef dict = CFArrayGetValueAtIndex((CFArrayRef)consoleUsers.get(), 0);
  if (!dict)
    return 0;

  type = CFGetTypeID(dict);
  if (type != CFDictionaryGetTypeID())
    return 0;

  CFTypeRef secureInputPID = nullptr;
  CFDictionaryGetValueIfPresent((CFDictionaryRef)dict, CFSTR("kCGSSessionSecureInputPID"), &secureInputPID);

  if (secureInputPID == nullptr)
    return 0;

  type = CFGetTypeID(secureInputPID);
  if (type != CFNumberGetTypeID())
    return 0;

  auto pidRef = (CFNumberRef)secureInputPID;
  CFNumberType numberType = CFNumberGetType(pidRef);
  if (numberType != kCFNumberSInt32Type)
    return 0;

  int pid;
  CFNumberGetValue(pidRef, kCFNumberSInt32Type, &pid);
  return pid;
}

std::string getProcessName(int pid)
{
  if (!pid)
    return "";
  char buf[128];
  proc_name(pid, buf, sizeof(buf));
  return buf;
}

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

void setZeroSuppressionInterval()
{
  CGSetLocalEventsSuppressionInterval(0.0);
}

void avoidSupression()
{
  // avoid suppression of local hardware events
  // stkamp@users.sourceforge.net
  CGSetLocalEventsFilterDuringSupressionState(
      kCGEventFilterMaskPermitAllEvents, kCGEventSupressionStateSupressionInterval
  );
  CGSetLocalEventsFilterDuringSupressionState(
      (kCGEventFilterMaskPermitLocalKeyboardEvents | kCGEventFilterMaskPermitSystemDefinedEvents),
      kCGEventSupressionStateRemoteMouseDrag
  );
}

void logCursorVisibility()
{
  // CGCursorIsVisible is probably deprecated because its unreliable.
  if (!CGCursorIsVisible()) {
    LOG_WARN("cursor may not be visible");
  }
}

void avoidHesitatingCursor()
{
  // This used to be necessary to get smooth mouse motion on other computers,
  // but now is just to avoid a hesitating cursor when transitioning to
  // the primary (this) computer.
  CGSetLocalEventsSuppressionInterval(0.0001);
}

#pragma GCC diagnostic error "-Wdeprecated-declarations"
