#include "NativeEditor.h"

#include <cmath>

#include "core/Fonts.h"
#include "core/Theme.h"
#include "core/WindowChrome.h"

namespace t3k::ui {

namespace {

// Bring-up trace lines share one prefix so a user's log can be grepped for
// the editor's stages next to the "[Processor]" / "[Restore]" ones.
void trace(const juce::String& message) { juce::Logger::writeToLog("[Editor] " + message); }

juce::String formatScale(double scale) { return juce::String(scale, 2) + "x"; }

// "Direct2D" / "Software Renderer" on Windows; the index is opaque without
// the peer's own names, so fall back to it only when the list is empty.
juce::String rendererName(const juce::ComponentPeer& peer) {
  const auto engines = const_cast<juce::ComponentPeer&>(peer).getAvailableRenderingEngines();
  const int index = peer.getCurrentRenderingEngine();
  if (juce::isPositiveAndBelow(index, engines.size())) return engines[index];
  return "engine " + juce::String(index) + " of " + juce::String(engines.size());
}

using Wrapper = juce::AudioProcessor::WrapperType;

// The build's TONE3000 configuration, plus what this process can do about
// signing in: the iOS AUv3 has no browser (nor a sheet to present), so it
// signs in by device code or through the app (Tone3000Session.h).
Tone3000Session::Config sessionConfig(Wrapper wrapper) {
  auto config = Tone3000Session::Config::fromBuild();
  config.signInViaApp = design::kIos && wrapper == Wrapper::wrapperType_AudioUnitv3;
  return config;
}

}  // namespace

NativeEditor::Trace::Trace(const TONE3000Processor& processor) {
  // Everything a Windows-10-vs-11 / host-specific report needs in one line:
  // OS, JUCE, plugin format + host, and the display scale the peer will be
  // created at (DPI is the usual suspect when only one machine crashes).
  juce::String line = "Constructing: " + juce::SystemStats::getOperatingSystemName() +
                      (juce::SystemStats::isOperatingSystem64Bit() ? " (64-bit)" : " (32-bit)") +
                      " | JUCE " + juce::SystemStats::getJUCEVersion().fromFirstOccurrenceOf("v", false, false) +
                      " | " + juce::AudioProcessor::getWrapperTypeDescription(processor.wrapperType) +
                      " in " + juce::String(juce::PluginHostType().getHostDescription());
  const auto& displays = juce::Desktop::getInstance().getDisplays();
  if (const auto* display = displays.getPrimaryDisplay()) {
    line << " | display " << juce::roundToInt(display->logicalBounds.getWidth()) << "x"
         << juce::roundToInt(display->logicalBounds.getHeight()) << " @ " << formatScale(display->scale)
         << " (dpi " << juce::roundToInt(display->dpi) << ")";
  } else {
    line << " | display: none";
  }
  line << " | displays " << displays.displays.size()
       << " | globalScale " << formatScale(juce::Desktop::getInstance().getGlobalScaleFactor());
  trace(line);
}

NativeEditor::FontsReady::FontsReady() {
  // Resolving these touches the OS font system (DirectWrite on Windows) and
  // decodes the embedded faces; if that is where a machine dies, the log
  // stops between "Constructing" and this line.
  const auto sans = Fonts::sans(14.0f);
  const auto mono = Fonts::mono(14.0f);
  trace("Fonts ready: sans=" + sans.getTypefaceName() +
        (sans.getTypefacePtr() != nullptr ? "" : " (NULL TYPEFACE)") + " | mono=" +
        mono.getTypefaceName() + (mono.getTypefacePtr() != nullptr ? "" : " (NULL TYPEFACE)"));
}

void NativeEditor::logPeerAttached() {
  // Once per native window: hosts can re-parent the editor (and the
  // standalone flips its title bar, see parentHierarchyChanged), each of
  // which may hand us a new peer with a different renderer or scale.
  auto* peer = getPeer();
  if (peer == nullptr || peer == loggedPeer_) return;
  const bool reattached = loggedPeer_ != nullptr;
  loggedPeer_ = peer;
  trace(juce::String(reattached ? "Peer re-attached" : "Peer attached") +
        ": renderer=" + rendererName(*peer) +
        " | platformScale " + formatScale(peer->getPlatformScaleFactor()) +
        " | editor " + juce::String(getWidth()) + "x" + juce::String(getHeight()) +
        " | peerBounds " + peer->getBounds().toString());
}

NativeEditor::NativeEditor(TONE3000Processor& owner)
    : AudioProcessorEditor(&owner),
      trace_(owner),
      processor_(owner),
      kiosk_(design::kIos && owner.wrapperType == Wrapper::wrapperType_Standalone),
      backend_(owner, *this),
      prefs_(&prefsFile_->file, &prefsFile_->lock),
      session_(backend_, prefs_, http_, sessionConfig(owner.wrapperType)),
      services_(backend_, session_, *this, prefs_),
      root_(services_),
      viewport_(services_.zoom, root_) {
  // Dark-theme every JUCE-drawn surface outside the root (standalone audio
  // settings dialog etc.). SharedResourcePointer keeps one instance across
  // plugin instances in the same process.
  juce::LookAndFeel::setDefaultLookAndFeel(&darkLookAndFeel_.get());
  setOpaque(true);
  addAndMakeVisible(viewport_);
  // Nothing polls or repaints while the window is minimised or the editor
  // hidden (isShowing covers both); visibilityChanged /
  // parentHierarchyChanged wake the clock when it is back.
  services_.clock.visible = [this] { return isShowing(); };

  const auto start = startSize();
  if (kiosk_) {
    setResizable(false, false);
  } else {
    // The standalone's window has its own edges to drag.
    setResizable(true, !StandaloneAudioSettings::isAvailable());
    setResizeLimits(kMinWidth, kMinHeight, kMaxSide, kMaxSide);
  }
  setSize(start.x, start.y);
#if JUCE_MAC
  if (StandaloneAudioSettings::isAvailable()) {
    menu_ = std::make_unique<AppMenu>(root_);
    if (!reducedMotion()) addAndMakeVisible(*(opening_ = std::make_unique<Opening>()));
  }
#endif
  // Separates a crash inside PluginRoot's construction (log stops at "Fonts
  // ready") from one in the host's window attach (stops here).
  trace("Constructed: " + juce::String(getWidth()) + "x" + juce::String(getHeight()));
}

NativeEditor::~NativeEditor() = default;

// As the user left it, or the default; the standalone's fits the display.
juce::Point<int> NativeEditor::startSize() const {
  juce::Point<int> size(processor_.editorWidth.load(), processor_.editorHeight.load());
  if (size.x < kMinWidth || size.y < kMinHeight) size = {workspace::kDefaultWidth, workspace::kDefaultHeight};
  if (!StandaloneAudioSettings::isAvailable()) return size;
  if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
    constexpr int kTitleBar = 40;
    const auto room = display->userBounds.toNearestInt();
    size.x = juce::jlimit(kMinWidth, juce::jmax(kMinWidth, room.getWidth()), size.x);
    size.y = juce::jlimit(kMinHeight, juce::jmax(kMinHeight, room.getHeight() - kTitleBar), size.y);
  }
  return size;
}

bool NativeEditor::canFillScreen() const {
  return !kiosk_ && processor_.wrapperType == Wrapper::wrapperType_Standalone && getPeer() != nullptr &&
         dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent()) != nullptr;
}

void NativeEditor::toggleFillScreen() {
  if (!canFillScreen()) return;
  auto& window = *static_cast<juce::DocumentWindow*>(getTopLevelComponent());
  window.setFullScreen(!window.isFullScreen());
}

void NativeEditor::paint(juce::Graphics& g) { g.fillAll(juce::Colours::black); }

void NativeEditor::paintOverChildren(juce::Graphics& g) {
  // Not paint(): the opaque root covers us, so JUCE clips our own paint to
  // nothing and never calls it. This runs after the whole tree has painted
  // once, which is the marker we want.
  if (loggedFirstPaint_) return;
  loggedFirstPaint_ = true;
  // The peer exists by now even if parentHierarchyChanged never saw it.
  logPeerAttached();
#if JUCE_MAC
  if (opening_ != nullptr) {
    opening_->onDone = [this] {
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<NativeEditor>(this)] {
        if (self != nullptr) self->opening_.reset();
      });
    };
    opening_->start();
  }
#endif
  trace("First paint: " + juce::String(getWidth()) + "x" + juce::String(getHeight()) + " | clip " +
        g.getClipBounds().toString());
}

void NativeEditor::resized() {
  if (!loggedFirstResize_) {
    loggedFirstResize_ = true;
    trace("First resized: " + juce::String(getWidth()) + "x" + juce::String(getHeight()) + " (zoom " +
          formatScale(services_.zoom.factor()) + ")");
  }
  viewport_.setBounds(getLocalBounds());
#if JUCE_MAC
  if (opening_ != nullptr) opening_->setBounds(getLocalBounds());
#endif
  // The chosen size, not the screen's while the window fills it.
  if (kiosk_ || restoringSize_) return;
  if (const auto* peer = getPeer(); peer != nullptr && peer->isFullScreen()) return;
  processor_.editorWidth.store(getWidth());
  processor_.editorHeight.store(getHeight());
}

// Key presses reach the editor when no control took them (the peer falls
// back to its component; children pass unused keys up). Space and Enter
// are the host's transport keys, so they go back to it (keyPassthrough.ts).
// Clicking outside the focused control releases plugin focus so transport
// keys can reach this fallback again.
bool NativeEditor::keyPressed(const juce::KeyPress& key) {
  if (key == juce::KeyPress::spaceKey) return backend_.forwardKeyToHost(Backend::HostKey::space);
  if (key == juce::KeyPress::returnKey) return backend_.forwardKeyToHost(Backend::HostKey::enter);
  return false;
}

void NativeEditor::visibilityChanged() { services_.clock.wake(); }

void NativeEditor::parentHierarchyChanged() {
  services_.clock.wake();
  logPeerAttached();
  if (kiosk_ || processor_.wrapperType != Wrapper::wrapperType_Standalone) return;
  if (auto* window = dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent())) {
    // Flipping the native title bar on relayouts the window's content split
    // and can briefly mis-size us; re-assert our exact size so JUCE's own
    // resize listener grows the window to contain us again, and don't let
    // that correction overwrite the stored one.
    const int w = getWidth();
    const int h = getHeight();
    restoringSize_ = true;
    // The zoom button fills the screen, as in any Mac window.
    window->setTitleBarButtonsRequired(juce::DocumentWindow::allButtons, false);
    window->setUsingNativeTitleBar(true);
    // Plugin wrappers read usesWindowsMultiTouch(); the standalone's window
    // owns the peer instead, so opt it in here (see NativeEditor.h).
    window->setUsingWindowsMultiTouch(true);
#if JUCE_MAC
    if (auto* peer = window->getPeer()) tintTitleBar(*peer, theme::kSurfaceRaised);
#endif
    setSize(w, h);
    juce::Component::SafePointer<NativeEditor> self(this);
    juce::MessageManager::callAsync([self] {
      if (self != nullptr) self->restoringSize_ = false;
    });
  }
}

}  // namespace t3k::ui
