// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#include "platform/MSWindowsSwipes.h"

#include <chrono>
#include <sdkddkver.h>
#include <windows.h>

#if defined(NTDDI_WIN11_GE) && __has_include(<winrt/Windows.UI.Input.h>)
#include <roapi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>

using namespace winrt::Windows::UI::Input;
using winrt::Windows::UI::Core::PointerEventArgs;

// Create and destroy this object on the same desktop message thread. Each
// crossing gets a fresh recognizer so pending input cannot cross screens.
struct MSWindowsSwipes::State
{
  TouchpadGesturesController controller{nullptr};
  PhysicalGestureRecognizer recognizer{nullptr};
  bool initialized = false;
  bool enabled = false;
  // The system touchpad controller does not reliably support weak references.
  winrt::event_token pressed{}, moved{}, released{}, updated{}, completed{};
  Motion motion;
  using Clock = std::chrono::steady_clock;
  Clock::time_point first;
  unsigned active = 0;
  Handler deliver;

  template <class Args> void sample(const Args &args, bool complete)
  {
    if (!enabled || motion.fired)
      return;
    const auto delta = args.Cumulative().Translation;
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - first).count();
    const auto fingers = std::max<unsigned>(active, args.ContactCount());
    const auto d = motion.update(delta.X, delta.Y, fingers, elapsed, complete);
    if (d != Direction::None)
      deliver({d, motion.peak});
  }

  ~State()
  {
    enabled = false;
    if (pressed.value)
      controller.PointerPressed(pressed);
    if (moved.value)
      controller.PointerMoved(moved);
    if (released.value)
      controller.PointerReleased(released);
    if (updated.value)
      recognizer.ManipulationUpdated(updated);
    if (completed.value)
      recognizer.ManipulationCompleted(completed);
    try {
      if (controller)
        controller.Enabled(false);
    } catch (const winrt::hresult_error &) {
    }
    controller = nullptr;
    recognizer = nullptr;
    if (initialized) {
      // The generated C++/WinRT projection caches factories internally.
      // Drop those references before Windows unloads the input runtime.
      winrt::clear_factory_cache();
      winrt::uninit_apartment();
    }
  }

  bool setup(Handler handler)
  {
    HRESULT result = RoInitialize(RO_INIT_SINGLETHREADED);
    initialized = SUCCEEDED(result);
    if (!initialized && result != RPC_E_CHANGED_MODE)
      return false;
    // Avoid holding cached activation factories across desktop thread teardown.
    const auto api = winrt::get_activation_factory<TouchpadGesturesController, ITouchpadGesturesControllerStatics>();
    if (!api || !api.IsSupported())
      return false;
    controller = api.CreateForProcess();
    controller.SupportedGestures(
        TouchpadGlobalGestureKinds::ThreeFingerManipulations | TouchpadGlobalGestureKinds::FourFingerManipulations
    );
    auto factory = winrt::get_activation_factory<PhysicalGestureRecognizer>();
    if (!factory)
      return false;
    recognizer = factory.ActivateInstance<PhysicalGestureRecognizer>();
    recognizer.GestureSettings(GestureSettings::ManipulationTranslateX | GestureSettings::ManipulationTranslateY);
    deliver = std::move(handler);
    updated = recognizer.ManipulationUpdated([this](auto const &, auto const &args) { sample(args, false); });
    completed = recognizer.ManipulationCompleted([this](auto const &, auto const &args) { sample(args, true); });
    pressed = controller.PointerPressed([this](auto const &, const PointerEventArgs &args) {
      if (!recognizer.IsActive()) {
        motion = {};
        first = Clock::now();
        active = 0;
      }
      motion.peak = (std::max)(motion.peak, ++active);
      recognizer.ProcessDownEvent(args.CurrentPoint());
    });
    moved = controller.PointerMoved([this](auto const &, const PointerEventArgs &args) {
      recognizer.ProcessMoveEvents(args.GetIntermediatePoints());
    });
    released = controller.PointerReleased([this](auto const &, const PointerEventArgs &args) {
      recognizer.ProcessUpEvent(args.CurrentPoint());
      if (active)
        --active;
    });
    controller.Enabled(true);
    enabled = true;
    return true;
  }
};
#else
struct MSWindowsSwipes::State
{
  bool setup(Handler)
  {
    return false;
  }
};
#endif

MSWindowsSwipes::MSWindowsSwipes() = default;
MSWindowsSwipes::~MSWindowsSwipes() = default;

bool MSWindowsSwipes::start(Handler handler) noexcept
{
  stop();
  try {
    auto state = std::make_unique<State>();
    if (!state->setup(std::move(handler)))
      return false;
    m_state = std::move(state);
    return true;
  } catch (...) {
    // Older Windows builds may have the SDK declarations without the runtime.
    return false;
  }
}

void MSWindowsSwipes::stop() noexcept
{
  m_state.reset();
}

void MSWindowsSwipes::dispatch(
    Action action, const std::function<bool(unsigned)> &held, const std::function<void(unsigned, unsigned)> &send
)
{
  UINT key;
  bool ctrl = true, shift = false;
  switch (action) {
  case Action::Up:
    key = VK_UP;
    break;
  case Action::Down:
    key = VK_DOWN;
    break;
  case Action::Left:
    key = VK_LEFT;
    break;
  case Action::Right:
    key = VK_RIGHT;
    break;
  case Action::PreviousTab:
    key = VK_TAB;
    shift = true;
    break;
  case Action::NextTab:
    key = VK_TAB;
    break;
  case Action::PageUp:
    key = VK_PRIOR;
    ctrl = false;
    break;
  case Action::PageDown:
    key = VK_NEXT;
    ctrl = false;
    break;
  default:
    return;
  }
  const auto scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC) | (key == VK_TAB ? 0u : 0x100u);
  if (!(scan & 0xffu) || held(scan))
    return;
  const auto control = MapVirtualKeyW(VK_LCONTROL, MAPVK_VK_TO_VSC);
  const auto leftShift = MapVirtualKeyW(VK_LSHIFT, MAPVK_VK_TO_VSC);
  if ((ctrl && (!control || held(control))) || (shift && (!leftShift || held(leftShift))))
    return;
  auto postKey = [&send](unsigned vk, unsigned button, bool up) { send(vk, keyMessage(button, up)); };
  if (ctrl)
    postKey(VK_LCONTROL, control, false);
  if (shift)
    postKey(VK_LSHIFT, leftShift, false);
  postKey(key, scan, false);
  postKey(key, scan, true);
  if (shift)
    postKey(VK_LSHIFT, leftShift, true);
  if (ctrl)
    postKey(VK_LCONTROL, control, true);
}
