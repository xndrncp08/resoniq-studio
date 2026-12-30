// The plugin's editor: owns the backend, the services and the PluginRoot, and
// is the window around them. The window's size and the interface's zoom are
// two separate things: a larger window shows more of the workspace, the zoom
// draws it larger (views/RootViewport.h).
//
// The standalone app's window is an ordinary desktop window: any size, full
// screen, on any display. A hosted editor asks its host for its size, and the
// iPad app's window is the screen (kiosk_).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DarkLookAndFeel.h"
#include "backend/ProcessorBackend.h"
#include "core/Design.h"
#include "core/Fonts.h"
#include "services/HttpClient.h"
#include "services/Services.h"
#include "services/Tone3000Session.h"
#include "views/AppMenu.h"
#include "views/Opening.h"
#include "views/PluginRoot.h"
#include "views/RootViewport.h"
#include "widgets/KnobFace.h"

namespace t3k::ui {

class NativeEditor : public juce::AudioProcessorEditor, public Shell {
public:
  explicit NativeEditor(TONE3000Processor& owner);
  ~NativeEditor() override;

  bool canFillScreen() const override;
  void toggleFillScreen() override;

  void paint(juce::Graphics& g) override;
  void paintOverChildren(juce::Graphics& g) override;
  void resized() override;
  void visibilityChanged() override;
  void parentHierarchyChanged() override;
  bool keyPressed(const juce::KeyPress& key) override;

  // JUCE 9 leaves Windows multi-touch off unless the editor opts in. Without
  // it the HWND is never registered for touch and WM_POINTER falls through to
  // DefWindowProc, which runs Windows' own tap/press-and-hold recogniser and
  // only emits emulated mouse messages once the finger lifts: our hold timers
  // (knob advanced popover, tile menus) never get a mouseDown to start from.
  // Opting in delivers touch as it happens. The cost is WM_GESTURE going away
  // (no mouseMagnify), which nothing here uses.
  bool usesWindowsMultiTouch() const override { return true; }

private:
  // The smallest window; the workspace scrolls in one this small.
  static constexpr int kMinWidth = 640, kMinHeight = 420, kMaxSide = 16384;

  juce::Point<int> startSize() const;

  // The per-machine preferences file. Every plugin instance in the process
  // reads and writes the same file, and PropertiesFile saves its whole
  // in-memory copy, so two instances each holding their own would clobber
  // each other's writes: one shared instance per process. Across processes
  // (each DAW, the standalone) UiPrefs merges under the lock and saves each
  // write itself, so the file never autosaves.
  struct PrefsFile {
    juce::InterProcessLock lock{"ResoniqStudio.ui-preferences"};
    juce::PropertiesFile file{[this] {
      auto options = TONE3000Processor::uiPreferencesOptions();
      options.processLock = &lock;
      options.millisecondsBeforeSaving = -1;
      return options;
    }()};
  };

  // Release-level bring-up trace (GitHub issue #132: a host crashed on
  // editor open with nothing in the log after the processor's restore line,
  // so the crash could not be placed). One "[Editor]" line per stage, in
  // construction order: entry (with OS / host / display scale), fonts
  // resolved, peer attached (with renderer), first resized, first paint.
  // A truncated sequence in a user's log bisects the crash for free.
  // Declared first so the entry line lands before any other member runs.
  struct Trace {
    explicit Trace(const TONE3000Processor& processor);
  } trace_;
  // Forces the shared typefaces to resolve (into fontsHold_'s cache) and
  // logs it, before PluginRoot's text layout does the same silently.
  // Declared right before the root.
  struct FontsReady {
    FontsReady();
  };
  void logPeerAttached();
  juce::ComponentPeer* loggedPeer_ = nullptr;
  bool loggedFirstResize_ = false;
  bool loggedFirstPaint_ = false;

  TONE3000Processor& processor_;
  // The window is the iPad's screen (the iOS Standalone); see the top of this file.
  const bool kiosk_;
  // Keep the UI's rasterised resources alive for as long as any editor
  // exists, and no longer: on Windows they are Direct2D/DirectWrite-backed
  // and must be gone before the host unloads the module (see equipment::Hold
  // for the DllMain deadlock this prevents). Declared before every member
  // that draws or lays out text.
  Fonts::Hold fontsHold_;
  KnobFaceCacheHold knobFacesHold_;
  // One shared dark theme for JUCE-drawn surfaces (standalone dialogs).
  juce::SharedResourcePointer<DarkLookAndFeel> darkLookAndFeel_;
  juce::SharedResourcePointer<PrefsFile> prefsFile_;
  // Guards resized() against storing a size nobody chose (see
  // parentHierarchyChanged).
  bool restoringSize_ = false;
  ProcessorBackend backend_;
  // Owned here rather than in Services: the session persists its tokens in
  // the prefs, and Services needs the session.
  UiPrefs prefs_;
  HttpClient http_;
  Tone3000Session session_;
  Services services_;
  FontsReady fontsReady_;
  PluginRoot root_;
  RootViewport viewport_;
#if JUCE_MAC
  std::unique_ptr<AppMenu> menu_;  // the standalone app's
  std::unique_ptr<Opening> opening_;  // until it has played
#endif
};

}  // namespace t3k::ui
