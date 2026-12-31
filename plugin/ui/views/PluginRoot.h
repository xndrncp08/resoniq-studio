// Top-level native UI: the rail along the top, the bench between the library
// and the inspector, the console and the status strip under them, and the
// overlay layer for popovers, the toast and modals.
//
// Every size it is given is laid out for (core/Workspace.h says where things
// go); RootViewport zooms it and scrolls it when a window is smaller than the
// least it can be. The side panels are docked beside the bench, resized by
// their dividers and remembered (services/Panels.h), and float over it where
// there is no room for them. The tuner covers the bench, the sign-in screen
// everything between the rail and the strip, Stage and Settings the window.
//
// Keyboard focus is the keyboard user's alone (plugin/docs/native-ui.md 5.8a).
// Nothing is focused by default and no click or touch focuses a control, so
// with the mouse every key the UI does not claim reaches the host through
// NativeEditor. Tab enters the screen in front; from there a control keeps
// focus until Escape or a press elsewhere, and a screen, menu or dialog
// opened from a focused control takes focus and hands it back on close.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

#include "AppBanner.h"
#include "Faceplate.h"
#include "HintBar.h"
#include "SetupView.h"
#include "Page.h"
#include "PluginHeader.h"
#include "SignInScreen.h"
#include "StageView.h"
#include "ToastView.h"
#include "TunerView.h"
#include "browser/Library.h"
#include "block/Inspector.h"
#include "core/DelayedCall.h"
#include "core/Equipment.h"
#include "core/Workspace.h"
#include "gallery/ChainView.h"
#include "modals/AudioSearchModal.h"
#include "modals/ConnectionModal.h"
#include "modals/UpdateNotice.h"
#include "rig/MacroStrip.h"
#include "settings/SettingsScreen.h"
#include "services/Services.h"
#include "widgets/Accessible.h"
#include "widgets/Divider.h"
#include "widgets/Popover.h"

namespace t3k::ui {

class PluginRoot : public juce::Component,
                   public OverlayHost,
                   private BannerStore::Listener,
                   private ConnectionGate::Listener,
                   private UpdateCheck::Listener,
                   private ToneSession::Listener,
                   private Backend::Listener,
                   private Panels::Listener {
public:
  explicit PluginRoot(Services& services);
  ~PluginRoot() override;

  Services& services() { return services_; }
  juce::Component& overlayLayer() override { return overlay_; }
  // Everything under the overlay layer, for the modals' blurred scrims.
  juce::Image snapshotBeneathOverlay(float scale);

  // The tuner covers the bench; the pitch detector runs only while it is up.
  void setTunerShown(bool shown);
  bool tunerShown() const { return tuner_ != nullptr; }
  // The library panel (tones and pedals), mounted only while open.
  void setBrowserShown(bool shown) { services_.panels.setOpen(Panels::Id::library, shown); }
  bool browserShown() const { return library_ != nullptr; }
  bool inspectorShown() const { return inspector_ != nullptr; }
  // Cmd+, Cmd- and Cmd0: ours outright in the app; in a host only while a
  // control here has the keyboard.
  bool zoomKey(const juce::KeyPress& key);
  // Select a block, opening the inspector on it.
  void inspect(const std::string& blockId);
  const workspace::Places& places() const { return places_; }
  // The sign-in screen is up for as long as a sign-in is in flight (it
  // follows the session's AuthFlow).
  bool signInShown() const { return signIn_ != nullptr; }

  // Settings covers the whole window under the overlay layer; mounted only
  // while open. Banner actions and the
  // account menu land on System (setup first); hosted builds have one page.
  void openSettings(SettingsScreen::Tab tab = SettingsScreen::Tab::system);
  void closeSettings();
  SettingsScreen* settings() { return settings_.get(); }

  // The studio's views (the rail's tabs). Track and Lab take the place of the
  // bench and its panels. Stage covers the window, under the overlay layer; any
  // screen opened later covers it.
  void showView(StudioView view);
  StudioView view() const { return stage_ != nullptr ? StudioView::stage : pageView_; }
  Page* page() { return page_.get(); }
  // The same while nothing is over it.
  Page* frontPage() const;
  PresetBar& presetBar() { return header_.presetBar(); }
  Page* tray() { return tray_.get(); }
  // The first-run set-up, over the whole window.
  void setSetupShown(bool shown);
  SetupView* setup() { return setup_.get(); }
  // The rig's history, or in Track the session's.
  void undo();
  std::pair<bool, bool> history() const;  // whether there is a step to undo, and one to redo
  void redo();

  // Escape's close: the screen in front, by its Back / Close path. False
  // when none is open.
  bool closeFrontScreen();

  void paint(juce::Graphics& g) override;
  void resized() override;
  void parentHierarchyChanged() override;
  // Escape closes the screen in front (Settings, Stage, the tuner, the
  // sign-in screen, a floating panel or the one the keyboard is in) by its
  // own Back / Close path and hands focus back to what opened it; with none
  // open it drops a focused control's focus. A text field, a popover and a dialog take
  // their own Escape first.
  bool keyPressed(const juce::KeyPress& key) override;
  std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
  void bannerChanged() override;
  void connectionProblemChanged() override;
  void updateNoticeChanged() override;
  void sessionChanged() override;
  void authFlowChanged() override;
  void tunerToggleRequested() override;
  void panelsChanged() override;
  void libraryChanged();
  // A pedal or a group in the hand, on its way from the shelf to the bench.
  void carryGear(const std::vector<ChainItem>& gear, const juce::MouseEvent& e);
  void inspectorChanged();
  // Space, R and Enter, for the app's own transport.
  bool transportKey(const juce::KeyPress& key);
  // Modals stack in the overlay layer (Plugin.tsx z-order): the tone
  // browser's Search by Audio dialog, the update notice, then the
  // connection modal on top, all above popovers and the toast.
  template <typename Modal, typename... Args>
  std::unique_ptr<Modal> openModal(Args&&... args);
  void restackModals();
  ModalLayer* frontModal() const;
  // The tone browser's Search by Audio dialog. It lives only while the
  // browser is up and a session exists; its result goes to the browser.
  void openAudioSearch();
  void closeAudioSearch();
  // Manual screen-reader QA only (T3K_DIALOG_PREVIEW=1): sample dialogs.
  enum class DialogPreview { update, offline, insecure };
  bool previewDialogKey(const juce::KeyPress& key);
  void previewDialog(DialogPreview kind);
  void handleBannerAction(BannerAction action);
  // Top-bar actions whose effect lands on the main screen leave the tuner
  // first so the result is visible.
  void closeTunerThen(const std::function<void()>& fn);
  // Loading a preset / resetting replaces the chain: show the bench.
  void showChainThen(const std::function<void()>& fn);
  void logout();
  // What shows under the screens that cover it.
  void syncTakeovers();
  // The Settings page when it is open and nothing modal sits over it: the
  // Tab cycle to enter with nothing focused.
  SettingsScreen* settingsInFront() const;
  // The screen in front's main scroller (the Settings page, a floating
  // panel, the bench), where the scroll keys go with nothing focused; none under a modal or on a screen that
  // does not scroll.
  bool scrollByKey(const juce::KeyPress& key);
  // Period and comma move between groups of controls
  // (widgets/AccessibleGroup.h) on the screen in front, once a control has
  // focus. With nothing focused they are the host's, like every other
  // printable key (WCAG 2.1.4).
  bool moveToGroup(bool forward);
  // Focus is in a text field, a menu or deck, or a dialog is up: a key that
  // bubbles out of it is not the screen's.
  bool keysBelongElsewhere(const juce::Component& focused) const;
  // The banner's copy as its description and its buttons', so it can be
  // read again after the one-time announcement.
  void describeBanner(const BannerSpec& spec);

  // What had keyboard focus when a dialog, Settings, the tone browser or
  // the sign-in screen opened, to hand it back on close. Empty after a
  // mouse or touch open, which then leaves focus alone.
  a11y::FocusReturn modalOpener_, settingsOpener_, browserOpener_, signInOpener_;
  // A sign-in started here and not yet announced as landed.
  bool announceSignIn_ = false;
  Services& services_;
  PluginHeader header_;
  HintBar hintBar_;
  ChainView bench_;
  std::unique_ptr<Inspector> inspector_;
  Divider libraryEdge_{"Library width", 1}, inspectorEdge_{"Inspector width", -1};
  std::unique_ptr<MacroStrip> macros_;  // along the foot of the bench
  std::unique_ptr<Library> library_;
  std::unique_ptr<SignInScreen> signIn_;
  std::unique_ptr<TunerView> tuner_;
  std::unique_ptr<StageView> stage_;
  std::unique_ptr<SetupView> setup_;
  std::unique_ptr<Page> page_, tray_;
  StudioView pageView_ = StudioView::rig;  // the view Stage is in front of
  std::unique_ptr<SettingsScreen> settings_;
  Faceplate faceplate_;
  AppBanner banner_;
  juce::Component overlay_;
  ToastView toast_;
  std::unique_ptr<AudioSearchModal> audioSearch_;
  std::unique_ptr<UpdateNotice> updateNotice_;
  std::unique_ptr<ConnectionModal> connectionModal_;
  HintTracker hintTracker_;
  PointerTracker pointerTracker_;
  workspace::Places places_;
  Panels::Id lastOpened_ = Panels::Id::inspector;
  Panels::Id lastRow_ = Panels::Id::macros;  // or the tray: the two that take from the bench's height
  equipment::Hold equipment_;
  DelayedCall settle_;  // the window has stopped changing size

  // The focus rules a browser has and JUCE lacks. Keys with nothing
  // focused go to the window's component, which we are inside of, not
  // above, so Tab-from-nothing and the scroll keys for the screen in
  // front's scroller listen on the window. Pointer presses on unrelated
  // controls release keyboard focus so transport keys can reach the host.
  class FocusPolicy : public juce::KeyListener, public juce::MouseListener {
  public:
    explicit FocusPolicy(PluginRoot& root) : root_(root) {}
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;
    bool keyStateChanged(bool isKeyDown, juce::Component*) override;
    void mouseDown(const juce::MouseEvent& event) override;

  private:
    PluginRoot& root_;
#if JUCE_WINDOWS
    bool applicationsKeyDown_ = false;  // Windows reports the key as a state
#endif
  };
  FocusPolicy focusPolicy_{*this};
  juce::Component::SafePointer<juce::Component> keyWindow_;
};

}  // namespace t3k::ui
