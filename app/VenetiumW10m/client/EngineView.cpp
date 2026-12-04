// EngineView.cpp
#include "pch.h"

#include "client/EngineView.h"

#include <robuffer.h>

#include <algorithm>
#include <cstdlib>

#include "client/Log.h"
#include "engine/EngineHost.h"

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::Input;
using namespace winrt::Windows::UI::ViewManagement;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Input;
using namespace winrt::Windows::UI::Xaml::Media;
using namespace winrt::Windows::UI::Xaml::Media::Imaging;
// The keyboard's edit context. Microsoft's custom edit control sample and
// megler-w10m's shell type through the same.
using namespace winrt::Windows::UI::Text::Core;

namespace venetium_w10m::client {

namespace {

const engine::Api& Api() {
  return engine::EngineHost::Get().api();
}

// venetium_w10m_text_input_state (see the C header).
constexpr uint32_t kKindMask = 0x7f;
constexpr uint32_t kKeyboardWanted = 0x80;

int64_t Qpc() {
  LARGE_INTEGER counter = {};
  ::QueryPerformanceCounter(&counter);
  return counter.QuadPart;
}

int64_t QpcFrequency() {
  static const int64_t frequency = []() {
    LARGE_INTEGER f = {};
    ::QueryPerformanceFrequency(&f);
    return f.QuadPart > 0 ? f.QuadPart : 1;
  }();
  return frequency;
}

// The performance counter's value at a PointerPoint::Timestamp()
// (microseconds since boot). Split so that the product cannot overflow.
int64_t QpcAt(uint64_t microseconds) {
  const uint64_t f = static_cast<uint64_t>(QpcFrequency());
  return static_cast<int64_t>(microseconds / 1000000 * f +
                              microseconds % 1000000 * f / 1000000);
}

}  // namespace

EngineView::EngineView(double rawPerView) : rawPerView_(rawPerView) {
  root_ = Grid();
  root_.Background(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(
      255, 255, 255, 255)));

  WireKeyboard();

  // The engine's own swap chain when it presents, the bitmap otherwise.
  panel_ = SwapChainPanel();
  panel_.HorizontalAlignment(HorizontalAlignment::Stretch);
  panel_.VerticalAlignment(VerticalAlignment::Stretch);
  root_.Children().Append(panel_);

  image_ = Image();
  image_.Stretch(Stretch::Fill);
  image_.HorizontalAlignment(HorizontalAlignment::Stretch);
  image_.VerticalAlignment(VerticalAlignment::Stretch);
  image_.IsHitTestVisible(false);
  root_.Children().Append(image_);

  // A transparent background makes it a hit target.
  input_ = Border();
  input_.Background(SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));
  input_.HorizontalAlignment(HorizontalAlignment::Stretch);
  input_.VerticalAlignment(VerticalAlignment::Stretch);
  // Every finger goes to the engine; XAML is not to pan or zoom anything.
  input_.ManipulationMode(ManipulationModes::None);
  root_.Children().Append(input_);

  input_.PointerPressed([this](IInspectable const&,
                               PointerRoutedEventArgs const& args) {
    input_.CapturePointer(args.Pointer());
    OnPointer(args, 0);
    args.Handled(true);
  });
  input_.PointerMoved([this](IInspectable const&,
                             PointerRoutedEventArgs const& args) {
    OnPointer(args, 1);
    args.Handled(true);
  });
  input_.PointerReleased([this](IInspectable const&,
                                PointerRoutedEventArgs const& args) {
    OnPointer(args, 2);
    input_.ReleasePointerCapture(args.Pointer());
    args.Handled(true);
  });
  input_.PointerCanceled([this](IInspectable const&,
                                PointerRoutedEventArgs const& args) {
    OnPointer(args, 3);
    args.Handled(true);
  });
  // Also after an ordinary release (ReleasePointerCapture): by then the
  // finger or button is already up and this sends nothing.
  input_.PointerCaptureLost([this](IInspectable const&,
                                   PointerRoutedEventArgs const& args) {
    OnPointer(args, 3);
  });
  input_.PointerWheelChanged([this](IInspectable const&,
                                    PointerRoutedEventArgs const& args) {
    int32_t x = 0, y = 0;
    auto point = args.GetCurrentPoint(input_);
    if (Api().input_wheel && ToFrame(point.Position(), &x, &y)) {
      const int32_t delta = point.Properties().MouseWheelDelta();
      const bool horizontal = point.Properties().IsHorizontalMouseWheel();
      // 120 to a notch; a notch scrolls about three lines. Signed as the
      // wheel messages are: away from the user scrolls up, a tilt right
      // scrolls right.
      const double pixels = delta / 120.0 * 100.0 * rawPerView_;
      Api().input_wheel(x, y, horizontal ? pixels : 0,
                        horizontal ? 0 : pixels);
    }
    args.Handled(true);
  });

  root_.SizeChanged([this](IInspectable const&, SizeChangedEventArgs const&) {
    PushSize();
  });
}

// The engine is started knowing the room: a browser window made at a guessed
// size is made again a moment later, swap chain and all. A layout that does
// not come (the app started out of sight) does not hold the engine back for
// long.
void EngineView::WhenRoomKnown(std::function<void()> then) {
  roomWidth_ = roomHeight_ = 0;  // told again: the engine may be new
  PushSize();
  if (roomWidth_ > 0) {
    then();
    return;
  }
  whenRoom_ = std::move(then);
  roomTimer_ = DispatcherTimer();
  roomTimer_.Interval(std::chrono::milliseconds(1500));
  roomTimer_.Tick([this](auto&&, auto&&) {
    Log::Write(L"view: no layout yet; the engine starts without the room");
    RoomKnown();
  });
  roomTimer_.Start();
}

void EngineView::RoomKnown() {
  if (roomTimer_) {
    roomTimer_.Stop();
    roomTimer_ = nullptr;
  }
  if (!whenRoom_) return;
  auto then = std::move(whenRoom_);
  whenRoom_ = nullptr;
  then();
}

void EngineView::Start() {
  if (tick_) return;
  tick_ = CompositionTarget::Rendering(
      [this](IInspectable const&, IInspectable const&) { Tick(); });
  PushSize();
}

void EngineView::Stop() {
  if (!tick_) return;
  CompositionTarget::Rendering(tick_);
  tick_ = {};
}

void EngineView::SetScale(double rawPerView) {
  if (rawPerView <= 0 || rawPerView == rawPerView_) return;
  rawPerView_ = rawPerView;
  if (Api().set_scale) Api().set_scale(rawPerView_);
  roomWidth_ = roomHeight_ = 0;
  PushSize();
}

void EngineView::PostToUi(std::function<void()> work) {
  CoreWindow::GetForCurrentThread().Dispatcher().RunAsync(
      CoreDispatcherPriority::Normal, [work = std::move(work)]() { work(); });
}

// The room is measured on the container, never on the picture: a stretched
// Image reports the size of what it drew, and feeding that back makes the
// frame decide its own size (gecko-w10m).
void EngineView::PushSize() {
  const int32_t width =
      static_cast<int32_t>(root_.ActualWidth() * rawPerView_ + 0.5);
  const int32_t height =
      static_cast<int32_t>(root_.ActualHeight() * rawPerView_ + 0.5);
  if (width <= 0 || height <= 0) return;
  if (width == roomWidth_ && height == roomHeight_) return;
  roomWidth_ = width;
  roomHeight_ = height;
  Log::Write(L"view: room " + std::to_wstring(width) + L"x" +
             std::to_wstring(height) + L" px");
  if (Api().resize) Api().resize(width, height);
  RoomKnown();
}

void EngineView::EnsureBitmap(int32_t width, int32_t height) {
  if (bitmap_ && width_ == width && height_ == height) return;
  width_ = width;
  height_ = height;
  bitmap_ = WriteableBitmap(width, height);
  image_.Source(bitmap_);
  Log::Write(L"view: frame " + std::to_wstring(width) + L"x" +
             std::to_wstring(height));
}

void EngineView::Tick() {
  auto copy = Api().frame_copy;
  if (!copy) return;

  // Keyboard: noticed here, acted on later. This runs inside XAML's render
  // pass, and raising the keyboard from in here re-enters focus and layout
  // with the frame still in flight (gecko-w10m).
  if (Api().text_input_state && !followPending_ &&
      TextInputChanged(Api().text_input_state())) {
    followPending_ = true;
    PostToUi([this]() {
      followPending_ = false;
      FollowTextInput();
    });
  }

  // The engine presenting into the panel itself: nothing to copy, and the
  // bitmap goes (its memory with it). Back to the bitmap if it stops.
  const int32_t presenting = Api().presenting ? Api().presenting() : 0;
  if (presenting != presenting_) {
    presenting_ = presenting;
    Log::Write(L"view: presenting " + std::to_wstring(presenting));
    if (presenting) {
      image_.Visibility(Visibility::Collapsed);
      image_.Source(nullptr);
      bitmap_ = nullptr;
      width_ = height_ = 0;
      seen_ = 0;
    } else {
      image_.Visibility(Visibility::Visible);
    }
  }
  if (presenting) {
    if (firstFrame_ && Api().presented_frames &&
        Api().presented_frames() > 0) {
      auto handler = std::move(firstFrame_);
      firstFrame_ = nullptr;
      Log::Write(L"view: first frame (presented)");
      handler();
    }
    return;
  }

  int32_t width = width_;
  int32_t height = height_;
  uint64_t serial = seen_;
  if (!bitmap_) {
    width = height = 0;
    copy(nullptr, 0, &width, &height, nullptr);
    if (width > 0 && height > 0) EnsureBitmap(width, height);
    return;
  }

  uint8_t* pixels = nullptr;
  auto access = bitmap_.PixelBuffer()
                    .as<::Windows::Storage::Streams::IBufferByteAccess>();
  if (FAILED(access->Buffer(&pixels)) || !pixels) return;

  if (copy(pixels, width_ * height_ * 4, &width, &height, &serial) == 1) {
    seen_ = serial;
    bitmap_.Invalidate();
    if (firstFrame_) {
      auto handler = std::move(firstFrame_);
      firstFrame_ = nullptr;
      Log::Write(L"view: first frame");
      handler();
    }
    return;
  }
  // A frame of another shape: the engine resized.
  if (width > 0 && height > 0 && (width != width_ || height != height_)) {
    EnsureBitmap(width, height);
  }
}

bool EngineView::ToFrame(Point const& point, int32_t* x, int32_t* y) const {
  // The picture fills the room and the frame is the room's size in raw
  // pixels, so a view point is a frame point times the scale. A point a
  // finger slides past the edge to is clamped, not dropped: the gesture is
  // still going on.
  const int32_t w = roomWidth_ > 0 ? roomWidth_ : width_;
  const int32_t h = roomHeight_ > 0 ? roomHeight_ : height_;
  if (w <= 0 || h <= 0) return false;
  const double sx = root_.ActualWidth() > 0 ? w / root_.ActualWidth()
                                            : rawPerView_;
  const double sy = root_.ActualHeight() > 0 ? h / root_.ActualHeight()
                                             : rawPerView_;
  *x = static_cast<int32_t>(std::clamp(point.X * sx, 0.0, double(w - 1)));
  *y = static_cast<int32_t>(std::clamp(point.Y * sy, 0.0, double(h - 1)));
  return true;
}

void EngineView::OnMouse(PointerPoint const& point, int32_t state, int32_t x,
                         int32_t y) {
  // WM_* numbers, as the engine takes them; the button is the one that
  // changed, remembered from its press.
  int32_t message = 0x200;
  if (state == 0) {
    switch (point.Properties().PointerUpdateKind()) {
      case PointerUpdateKind::RightButtonPressed:
        message = 0x204;
        break;
      case PointerUpdateKind::MiddleButtonPressed:
        message = 0x207;
        break;
      default:
        message = 0x201;
        break;
    }
    mouseDown_ = message;
  } else if (state >= 2) {
    // A release, or the capture lost: the button that went down comes up,
    // once. Nothing down, nothing to send.
    if (!mouseDown_) return;
    message = mouseDown_ + 1;
    mouseDown_ = 0;
  }
  Api().input_mouse(message, x, y);
}

void EngineView::OnPointer(PointerRoutedEventArgs const& args, int32_t state) {
  auto pointer = args.Pointer();
  auto point = args.GetCurrentPoint(input_);
  // Where the user last touched, for the keyboard's candidates: a field is
  // tapped to be typed into (megler-w10m).
  if (state == 0) {
    try {
      lastTouch_ =
          root_.TransformToVisual(nullptr).TransformPoint(point.Position());
      lastTouchKnown_ = true;
    } catch (winrt::hresult_error const&) {
    }
  }
  int32_t x = 0, y = 0;
  if (!ToFrame(point.Position(), &x, &y)) return;
  const uint32_t id = pointer.PointerId();
  if (pointer.PointerDeviceType() ==
      winrt::Windows::Devices::Input::PointerDeviceType::Mouse) {
    if (state == 0) byMouse_ = true;
    if (Api().input_mouse) OnMouse(point, state, x, y);
    return;
  }
  if (state == 0) byMouse_ = false;
  if (!Api().input_touch) return;
  auto it = std::find_if(fingers_.begin(), fingers_.end(),
                         [id](Finger const& f) { return f.id == id; });
  if (state == 0) {
    if (it == fingers_.end()) {
      fingers_.push_back(Finger{id, x, y});
    } else {
      it->x = x;
      it->y = y;
    }
  } else if (it == fingers_.end()) {
    return;  // a finger we never saw go down, or already up
  }
  // Straight to the engine, from inside the event, as gecko-w10m does: a
  // touch that waits for the dispatcher to be idle arrives late and in
  // bursts, and a scroll made of bursts jerks. Points the system coalesced
  // into this one are sent first, each earlier by the gap between their own
  // timestamps.
  int64_t now = Qpc();
  {
    // When the digitizer saw the finger, where its clock is the performance
    // counter's: this handler runs some milliseconds later, and not the same
    // few each time, which Chromium -- it resamples a scroll to the frame's
    // time from these -- shows as judder. A timestamp that is not a recent
    // moment on that clock is not used.
    const int64_t seen = QpcAt(point.Timestamp());
    const bool usable = seen <= now && now - seen < QpcFrequency() / 4;
    static bool noted = false;
    if (!noted) {
      noted = true;
      Log::Write(usable
                     ? L"touch: times from the digitizer; the handler ran " +
                           std::to_wstring((now - seen) * 1000 /
                                           QpcFrequency()) +
                           L" ms later"
                     : L"touch: the digitizer's clock is not the performance "
                       L"counter's; times taken in the handler");
    }
    if (usable) now = seen;
  }
  if (state == 1) {
    // A digitizer reports a resting finger over and over; a page (a video
    // player reading touches itself) takes any touchmove for a drag. Three
    // device pixels is about one CSS pixel (gecko-w10m).
    if (std::abs(x - it->x) + std::abs(y - it->y) < 3) return;
    const uint64_t current = point.Timestamp();
    try {
      auto points = args.GetIntermediatePoints(input_);  // newest first
      for (uint32_t i = points.Size(); i-- > 0;) {
        auto earlier = points.GetAt(i);
        const uint64_t stamp = earlier.Timestamp();
        if (stamp >= current) continue;
        int32_t ex = 0, ey = 0;
        if (!ToFrame(earlier.Position(), &ex, &ey)) continue;
        const int64_t age =
            static_cast<int64_t>(current - stamp) * QpcFrequency() / 1000000;
        Api().input_touch(static_cast<int32_t>(id), 1, ex, ey, now - age);
      }
    } catch (winrt::hresult_error const&) {
    }
    it->x = x;
    it->y = y;
  }
  Api().input_touch(static_cast<int32_t>(id), state, x, y, now);
  if (state >= 2) fingers_.erase(it);
}

// The modifier keys held now, as the engine's bits (1 shift, 2 control,
// 4 alt).
static uint32_t HeldModifiers() {
  uint32_t modifiers = 0;
  try {
    auto window = CoreWindow::GetForCurrentThread();
    using winrt::Windows::System::VirtualKey;
    auto down = [&window](VirtualKey key) {
      return (window.GetKeyState(key) & CoreVirtualKeyStates::Down) ==
             CoreVirtualKeyStates::Down;
    };
    if (down(VirtualKey::Shift)) modifiers |= 1;
    if (down(VirtualKey::Control)) modifiers |= 2;
    if (down(VirtualKey::Menu)) modifiers |= 4;
  } catch (winrt::hresult_error const&) {
  }
  return modifiers;
}

// The two halves of a character outside the basic plane (U+10000 and up).
static bool IsHighSurrogate(wchar_t c) {
  return c >= 0xD800 && c <= 0xDBFF;
}
static bool IsLowSurrogate(wchar_t c) {
  return c >= 0xDC00 && c <= 0xDFFF;
}

void EngineView::SendKey(int32_t vkey) {
  if (!Api().input_key) return;
  const uint32_t modifiers = HeldModifiers();
  Api().input_key(vkey, 1, modifiers);
  Api().input_key(vkey, 0, modifiers);
}

void EngineView::WireKeyboard() {
  MakeEditContext();

  // Keys that make no text arrive as keys. Registered on the window: the
  // edit context is no XAML control, so nothing else has the keydown. The
  // rest arrives as the context's text (TextUpdating), never twice.
  try {
    CoreWindow::GetForCurrentThread().KeyDown(
        [this](IInspectable const&, KeyEventArgs const& args) {
          OnKeyDown(args);
        });
  } catch (winrt::hresult_error const&) {
  }

  // A XAML control taking the keyboard (the address bar, a dialog) ends the
  // page's typing: the engine hears that the keyboard went, so the next tap
  // on a field asks for it again.
  try {
    FocusManager::GotFocus(
        [this](IInspectable const&, FocusManagerGotFocusEventArgs const&) {
          if (typing_) EndTyping(false);
        });
  } catch (winrt::hresult_error const&) {
  }

  // The keyboard covers the bottom of the screen. The room keeps its size;
  // the engine is told how much is covered and insets the page, which
  // scrolls the field being typed into above it. Posted, never done inside
  // the pane's own handler: changing anything while the pane animates was
  // the last thing logged before every such crash (gecko-w10m).
  auto pane = InputPane::GetForCurrentView();
  pane.Showing([this](InputPane const&,
                      InputPaneVisibilityEventArgs const& args) {
    const Rect occluded = args.OccludedRect();
    args.EnsuredFocusedElementInView(true);
    PostToUi([this, occluded]() { ReportKeyboard(occluded); });
  });
  pane.Hiding([this](InputPane const&,
                     InputPaneVisibilityEventArgs const& args) {
    args.EnsuredFocusedElementInView(true);
    PostToUi([this]() { ReportKeyboard(Rect{0, 0, 0, 0}); });
  });
}

// The keyboard types into a text-edit context (CoreTextEditContext), the
// same way Microsoft's custom edit control sample and megler-w10m's shell
// do. The context reports what a keyboard commits separately from what a
// composing keyboard holds back for the user to confirm -- which is what
// keeps a Chinese candidate from being typed for them (megler-w10m, issue 7).
void EngineView::MakeEditContext() {
  if (edit_) return;
  try {
    edit_ = CoreTextServicesManager::GetForCurrentView().CreateEditContext();
    edit_.Name(L"Venetium's page field");
    // The keyboard comes when the page asks for it, not whenever the context
    // has the focus: FollowTextInput raises it with TryShow.
    edit_.InputPaneDisplayPolicy(CoreTextInputPaneDisplayPolicy::Manual);

    // The system asks for a piece of the context's text (a composing
    // keyboard reads around its caret): what it typed so far.
    edit_.TextRequested([this](IInspectable const&,
                               CoreTextTextRequestedEventArgs const& e) {
      auto request = e.Request();
      const int32_t size = static_cast<int32_t>(contextText_.size());
      const int32_t start =
          std::clamp(request.Range().StartCaretPosition, 0, size);
      const int32_t end =
          std::clamp(request.Range().EndCaretPosition, start, size);
      request.Text(hstring(contextText_.substr(
          static_cast<size_t>(start), static_cast<size_t>(end - start))));
    });
    edit_.SelectionRequested([this](IInspectable const&,
                                    CoreTextSelectionRequestedEventArgs const& e) {
      // Both ends, as the keyboard last left them: a composing keyboard may
      // select what it is converting.
      const int32_t size = static_cast<int32_t>(contextText_.size());
      CoreTextRange selection{};
      selection.StartCaretPosition = std::clamp(editAnchor_, 0, size);
      selection.EndCaretPosition = std::clamp(editCaret_, 0, size);
      e.Request().Selection(selection);
    });
    // What the keyboard changed: a range of the context's text replaced.
    edit_.TextUpdating([this](IInspectable const&,
                              CoreTextTextUpdatingEventArgs const& e) {
      OnTextUpdating(e);
    });
    edit_.SelectionUpdating([this](IInspectable const&,
                                   CoreTextSelectionUpdatingEventArgs const& e) {
      const int32_t size = static_cast<int32_t>(contextText_.size());
      editAnchor_ = std::clamp(e.Selection().StartCaretPosition, 0, size);
      editCaret_ = std::clamp(e.Selection().EndCaretPosition, editAnchor_, size);
      e.Result(CoreTextSelectionUpdatingResult::Succeeded);
    });
    // How the keyboard would have what it composes shown, underlined: the
    // engine's field shows composition text of its own.
    edit_.FormatUpdating(
        [](IInspectable const&, CoreTextFormatUpdatingEventArgs const& e) {
          e.Result(CoreTextFormatUpdatingResult::Succeeded);
        });
    // Where the field is, for the keyboard's own windows (the candidates of a
    // composing keyboard): on the screen and in raw pixels, as Microsoft's
    // sample gives them (which warns that candidates do not appear for bounds
    // of no width or height). The shell does not know the field's rect: the
    // text is taken to be where the page was last touched -- a field is
    // tapped to be typed into -- a line high (megler-w10m).
    edit_.LayoutRequested([this](IInspectable const&,
                                 CoreTextLayoutRequestedEventArgs const& e) {
      const Rect window = CoreWindow::GetForCurrentThread().Bounds();
      const float scale = static_cast<float>(rawPerView_ > 0 ? rawPerView_ : 1);
      const float line = 24;
      float x = 0, y = 0;
      if (lastTouchKnown_) {
        x = std::min(std::max(lastTouch_.X, 0.0f),
                     std::max(window.Width - 2, 0.0f));
        y = std::min(std::max(lastTouch_.Y - line / 2, 0.0f),
                     std::max(window.Height - line, 0.0f));
      }
      auto bounds = e.Request().LayoutBounds();
      bounds.ControlBounds(Rect{window.X * scale, window.Y * scale,
                                window.Width * scale, window.Height * scale});
      bounds.TextBounds(Rect{(window.X + x) * scale, (window.Y + y) * scale,
                             2 * scale, line * scale});
    });
    // A composing keyboard (Chinese pinyin, Japanese kana: what is typed
    // stays its own until a candidate is chosen) says when it begins and
    // when it is over.
    edit_.CompositionStarted([this](IInspectable const&,
                                    CoreTextCompositionStartedEventArgs const&) {
      // The args say only whether it was cancelled: where it starts is where
      // the caret last was, which TextUpdating keeps true (a composing
      // keyboard types from the caret).
      composing_ = true;
      composingFrom_ = std::clamp(editCaret_, 0,
                                  static_cast<int32_t>(contextText_.size()));
    });
    edit_.CompositionCompleted(
        [this](IInspectable const&,
               CoreTextCompositionCompletedEventArgs const& e) {
          OnCompositionCompleted(e);
        });
    // Windows took the text service's focus (a dialog opened): the page no
    // longer has the keyboard.
    edit_.FocusRemoved([this](IInspectable const&, IInspectable const&) {
      editFocused_ = false;
      EndTyping(false);
    });
  } catch (winrt::hresult_error const& e) {
    edit_ = nullptr;
    Log::Write(L"view: no text-edit context, so typing cannot reach the page: " +
               std::wstring(e.message().c_str()));
  }
}

// The keyboard replaced a range of the context's text. Outside a
// composition that is what the user typed or committed: the difference goes
// to the engine (backspaces for what went, text for what came). Inside one,
// the whole composition's text goes as composition, and nothing is
// committed -- the user has not confirmed anything yet.
void EngineView::OnTextUpdating(CoreTextTextUpdatingEventArgs const& e) {
  const CoreTextRange range = e.Range();
  const int32_t size = static_cast<int32_t>(contextText_.size());
  const int32_t start = std::clamp(range.StartCaretPosition, 0, size);
  const int32_t end = std::clamp(range.EndCaretPosition, start, size);
  const std::wstring inserted(e.Text().c_str(), e.Text().size());
  const std::wstring before = contextText_;
  contextText_ = before.substr(0, static_cast<size_t>(start)) + inserted +
                 before.substr(static_cast<size_t>(end));
  const CoreTextRange selection = e.NewSelection();
  editAnchor_ = std::clamp(selection.StartCaretPosition, 0,
                           static_cast<int32_t>(contextText_.size()));
  editCaret_ =
      std::clamp(selection.EndCaretPosition, editAnchor_,
                 static_cast<int32_t>(contextText_.size()));
  e.Result(CoreTextTextUpdatingResult::Succeeded);
  if (!typing_) return;

  if (!composing_) {
    // A line feed in what the keyboard sends is its Enter (it also often
    // comes as a key: OnKeyDown keeps them apart).
    const bool enter =
        inserted.find(L'\r') != std::wstring::npos ||
        inserted.find(L'\n') != std::wstring::npos;
    RelayText(before);
    if (enter) {
      enterByText_ = std::chrono::steady_clock::now();
      SendKey(13);
    }
    // The mirror begun afresh once it has grown long, so a keyboard's own
    // window does not read a field of unbounded length. Posted: the text
    // service may not be told of a change while it is telling of one
    // (megler-w10m).
    if (contextText_.size() > 8192) ResetMirror();
    return;
  }
  // What is being composed, from where the composition began: the field may
  // hold committed text before it.
  const std::wstring composed =
      contextText_.substr(static_cast<size_t>(
          std::clamp(composingFrom_, 0, static_cast<int32_t>(contextText_.size()))));
  if (Api().input_composition) {
    Api().input_composition(reinterpret_cast<const uint16_t*>(composed.c_str()),
                            static_cast<int32_t>(composed.size()));
  }
}

// The composition is over: the user chose a candidate (the final text sits
// in the context's text where the composition was), or dismissed it.
void EngineView::OnCompositionCompleted(
    CoreTextCompositionCompletedEventArgs const& e) {
  composing_ = false;
  bool canceled = false;
  try {
    canceled = e.IsCanceled();
  } catch (winrt::hresult_error const&) {
  }
  if (typing_) {
    if (canceled) {
      if (Api().input_composition) {
        Api().input_composition(reinterpret_cast<const uint16_t*>(L""), 0);
      }
    } else {
      // Commit what became of the composition. The engine clears the
      // composition as it commits (VwInputMethod::CommitText). The args say
      // only whether it was cancelled and how it was segmented: where the
      // final text sits is where the composition began (composingFrom_) to
      // where the caret now is, which TextUpdating kept true throughout.
      const int32_t size = static_cast<int32_t>(contextText_.size());
      const int32_t start = std::clamp(composingFrom_, 0, size);
      const int32_t end = std::clamp(editCaret_, start, size);
      const std::wstring final_ =
          contextText_.substr(static_cast<size_t>(start),
                              static_cast<size_t>(end - start));
      if (!final_.empty() && Api().input_text) {
        Api().input_text(reinterpret_cast<const uint16_t*>(final_.c_str()),
                         static_cast<int32_t>(final_.size()));
      }
    }
  }
  // The composition's text leaves the mirror: the shell holds nothing once
  // it is over. Posted: not inside the event (megler-w10m).
  PostToUi([this]() {
    if (!edit_) return;
    try {
      CoreTextRange all{};
      all.StartCaretPosition = 0;
      all.EndCaretPosition = static_cast<int32_t>(contextText_.size());
      contextText_.clear();
      editAnchor_ = editCaret_ = 0;
      CoreTextRange caret{};
      edit_.NotifyTextChanged(all, 0, caret);
    } catch (winrt::hresult_error const&) {
    }
  });
}

// The keyboard's text changes reach the engine as the difference from what
// it has: Backspace keys for what went, text for what came. Normally that
// is just the typed characters; a keyboard that replaces a word (a
// suggestion taken) becomes some backspaces and the word.
void EngineView::RelayText(std::wstring const& before) {
  if (!Api().input_text && !Api().input_key) return;
  const std::wstring& now = contextText_;
  size_t common = 0;
  while (common < before.size() && common < now.size() &&
         before[common] == now[common]) {
    ++common;
  }
  // Not between the two halves of a character outside the basic plane.
  if (common > 0 && common < now.size() && IsHighSurrogate(now[common - 1])) {
    --common;
  }
  // One Backspace for each character that is no longer there (a pair of
  // halves is one).
  int32_t gone = 0;
  for (size_t i = common; i < before.size(); ++i) {
    if (!IsLowSurrogate(before[i]) || i == common) ++gone;
  }
  for (int32_t i = 0; i < gone; ++i) SendKey(8);
  if (now.size() > common && Api().input_text) {
    Api().input_text(reinterpret_cast<const uint16_t*>(now.c_str() + common),
                     static_cast<int32_t>(now.size() - common));
  }
}

// The mirror begun afresh: the context's text is empty, the caret at 0, and
// the text service told. Posted, so it never lands inside one of the text
// service's own events -- a change told while it is telling of one ends a
// composition (megler-w10m).
void EngineView::ResetMirror() {
  PostToUi([this]() {
    if (!edit_) return;
    try {
      CoreTextRange all{};
      all.StartCaretPosition = 0;
      all.EndCaretPosition = static_cast<int32_t>(contextText_.size());
      contextText_.clear();
      editAnchor_ = editCaret_ = 0;
      CoreTextRange caret{};
      edit_.NotifyTextChanged(all, 0, caret);
    } catch (winrt::hresult_error const&) {
    }
  });
}

void EngineView::OnKeyDown(KeyEventArgs const& args) {
  if (!typing_) return;
  const int32_t code = static_cast<int32_t>(args.VirtualKey());
  const uint32_t modifiers = HeldModifiers();
  // A keyboard's shortcuts (Ctrl+A, C, V, X, Z; Ctrl+L, T, W...) make no
  // text: with Ctrl or Alt held, a letter or a digit goes to the engine as
  // a key.
  const bool shortcut =
      (modifiers & (2 | 4)) &&
      ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9'));
  bool editing = false;
  switch (code) {
    case 8:    // Back
    case 9:    // Tab
    case 13:   // Enter
    case 27:   // Escape
    case 33: case 34: case 35: case 36:  // PageUp, PageDown, End, Home
    case 37: case 38: case 39: case 40:  // arrows
    case 46:   // Delete
      editing = true;
      break;
    default:
      break;
  }
  if (!shortcut && !editing) return;
  args.Handled(true);

  if (code == 8) {
    // The text service deletes nothing for a text-edit context: Backspace
    // comes as a key, and the field it belongs to deletes (Microsoft's
    // sample; megler-w10m). The mirror drops the character before its caret,
    // and the engine's field does the same through the key.
    if (editCaret_ > 0 &&
        editCaret_ <= static_cast<int32_t>(contextText_.size())) {
      int32_t from = editCaret_ - 1;
      // (A character outside the basic plane is two halves, and one Backspace.)
      if (from > 0 && IsLowSurrogate(contextText_[from]) &&
          IsHighSurrogate(contextText_[from - 1])) {
        --from;
      }
      const int32_t to = editCaret_;
      contextText_.erase(static_cast<size_t>(from),
                         static_cast<size_t>(to - from));
      editAnchor_ = editCaret_ = from;
      try {
        CoreTextRange gone{};
        gone.StartCaretPosition = from;
        gone.EndCaretPosition = to;
        CoreTextRange caret{};
        caret.StartCaretPosition = caret.EndCaretPosition = from;
        edit_.NotifyTextChanged(gone, 0, caret);
      } catch (winrt::hresult_error const&) {
      }
    }
    SendKey(8);
    return;
  }

  // Enter: what the keyboard's line feed already sent a moment ago is the
  // same Enter (megler-w10m).
  if (code == 13) {
    if (std::chrono::steady_clock::now() - enterByText_ <
        std::chrono::milliseconds(150)) {
      return;
    }
    SendKey(13);
    return;
  }

  // The rest: a key to the engine, and -- while nothing is being composed --
  // the mirror begun afresh, for the field has changed in ways the shell
  // cannot mirror (the caret moved, a paste, a word deleted). While a
  // composition is up these keys are not forwarded at all: they are the
  // composition's own, and a change told to the text service would end it.
  if (composing_) return;
  SendKey(code);
  if (shortcut || code == 9 || code == 27 || code == 46 ||
      (code >= 33 && code <= 40)) {
    ResetMirror();
  }
}

void EngineView::TakeFocus() {
  try {
    edit_.NotifyFocusEnter();
    editFocused_ = true;
  } catch (winrt::hresult_error const&) {
  }
}

void EngineView::DropFocus() {
  if (!editFocused_) return;
  editFocused_ = false;
  try {
    edit_.NotifyFocusLeave();
  } catch (winrt::hresult_error const&) {
  }
}

void EngineView::ReportKeyboard(Rect occluded) {
  if (!Api().set_keyboard_inset) return;
  int32_t pixels = 0;
  // Only a keyboard typing into the page covers the page: one raised for the
  // address bar is the chrome's business.
  if (occluded.Height > 0 && typing_) {
    // What the keyboard covers of the room, whatever lies below it.
    try {
      const Point origin =
          root_.TransformToVisual(nullptr).TransformPoint(Point{0, 0});
      const double bottom = origin.Y + root_.ActualHeight();
      const double covered = std::max(0.0, bottom - occluded.Y);
      pixels = static_cast<int32_t>(covered * rawPerView_ + 0.5);
    } catch (winrt::hresult_error const&) {
      pixels = static_cast<int32_t>(occluded.Height * rawPerView_ + 0.5);
    }
  }
  Log::Write(L"view: keyboard covers " + std::to_wstring(pixels) + L" px");
  Api().set_keyboard_inset(pixels);
}

void EngineView::ApplyInputKind(int32_t kind) {
  if (kind == sinkKind_) return;
  sinkKind_ = kind;
  if (!edit_) return;
  CoreTextInputScope scope = CoreTextInputScope::Default;
  switch (kind) {
    // (Plain text is the scope the keyboard starts with: Default.)
    case 1: case 8: scope = CoreTextInputScope::Default; break;
    case 2: scope = CoreTextInputScope::Password; break;
    case 3: scope = CoreTextInputScope::Search; break;
    case 4: scope = CoreTextInputScope::EmailAddress; break;
    case 5: scope = CoreTextInputScope::Number; break;
    case 6: scope = CoreTextInputScope::TelephoneNumber; break;
    case 7: scope = CoreTextInputScope::Url; break;
    default: break;
  }
  try {
    edit_.InputScope(scope);
  } catch (winrt::hresult_error const&) {
  }
}

// Whether the keyboard has something to do: a new request for it, a request
// withdrawn while it is up, or another kind of field while typing.
bool EngineView::TextInputChanged(uint32_t state) const {
  const uint32_t kind = state & kKindMask;
  const bool wanted = kind && (state & kKeyboardWanted);
  // A field clicked with a mouse asks for no keyboard (Chrome shows the
  // on-screen one for touch and pen only) yet has one to type with.
  const bool clicked = kind && !wanted && byMouse_;
  const uint32_t serial = state >> 8;
  if (wanted && serial != lastTextSerial_) return true;
  if (clicked && !typing_) return true;
  if (!wanted && !clicked && typing_) return true;
  return typing_ && static_cast<int32_t>(kind) != sinkKind_;
}

void EngineView::FollowTextInput() {
  if (!Api().text_input_state) return;
  const uint32_t state = Api().text_input_state();
  const int32_t kind = static_cast<int32_t>(state & kKindMask);
  const bool wanted = kind && (state & kKeyboardWanted);
  const bool clicked = kind && !wanted && byMouse_;
  const uint32_t serial = state >> 8;
  auto pane = InputPane::GetForCurrentView();
  if (clicked && !typing_) {
    // A field clicked with a mouse (Continuum): the keyboard there, a USB or
    // Bluetooth one, types into the edit context; no on-screen keyboard is
    // raised.
    typing_ = true;
    ApplyInputKind(kind);
    TakeFocus();
    Log::Write(L"view: text field clicked, the text service has the focus");
    return;
  }
  if (wanted && serial != lastTextSerial_) {
    // The page asked for the keyboard: the user tapped a field (a page that
    // focuses one by itself does not ask).
    lastTextSerial_ = serial;
    typing_ = true;
    ApplyInputKind(kind);
    TakeFocus();
    // The pane's policy is manual, so ask outright (megler-w10m).
    const bool shown = pane.TryShow();
    Log::Write(std::wstring(L"view: text field, keyboard ") +
               (shown ? L"shown" : L"refused"));
    // A keyboard already up (it was the address bar's) raises no Showing:
    // report what it covers now.
    try {
      if (pane.OccludedRect().Height > 0) ReportKeyboard(pane.OccludedRect());
    } catch (winrt::hresult_error const&) {
    }
  } else if (!wanted && !clicked && typing_) {
    EndTyping(true);
  } else if (typing_ && kind != sinkKind_) {
    // Another kind of field while typing: the text service reads its scope
    // at the next focus, so the focus is left and taken again -- the
    // keyboard stays up (megler-w10m). Never under a composition: a change
    // of the focus ends it.
    if (!composing_) {
      DropFocus();
      ApplyInputKind(kind);
      TakeFocus();
    }
  }
}

// The page no longer has the keyboard: whatever was being composed is
// dropped, the text service's focus goes, and -- when the shell itself is
// taking it away -- the pane hides.
void EngineView::EndTyping(bool hide) {
  const bool wasTyping = typing_;
  typing_ = false;
  composing_ = false;
  if (wasTyping && Api().input_composition) {
    Api().input_composition(reinterpret_cast<const uint16_t*>(L""), 0);
  }
  DropFocus();
  if (wasTyping && Api().set_keyboard_inset) Api().set_keyboard_inset(0);
  if (hide) {
    try {
      InputPane::GetForCurrentView().TryHide();
    } catch (winrt::hresult_error const&) {
    }
  }
}

void EngineView::HideKeyboard() {
  EndTyping(true);
}

bool EngineView::HandleBack() {
  // The keyboard first: closing it is all a back press is for while it is up.
  bool keyboard = false;
  try {
    keyboard = InputPane::GetForCurrentView().Visible();
  } catch (winrt::hresult_error const&) {
  }
  if (keyboard) {
    PostToUi([]() {
      try {
        InputPane::GetForCurrentView().TryHide();
      } catch (winrt::hresult_error const&) {
      }
    });
    return true;
  }
  return Api().back_button && Api().back_button() == 1;
}

}  // namespace venetium_w10m::client
