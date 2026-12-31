#include "PluginRoot.h"

#include <algorithm>
#include <initializer_list>

#include "core/Help.h"
#include "core/NoDefaultFocus.h"
#include "core/Theme.h"
#include "widgets/Accessible.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

namespace {
constexpr const char* kSetUpPref = "studio.setUp";
constexpr int kToastGap = 24;    // over the console
constexpr int kLowWindow = 560;  // the console folds to make room for the macros
constexpr int kBenchOverMacros = 120;
constexpr int kSettleMs = 160;   // after the last change of size

bool envFlag(const char* name) { return juce::SystemStats::getEnvironmentVariable(name, "") == "1"; }
bool dialogPreviewEnabled() {
  static const bool enabled = envFlag("T3K_DIALOG_PREVIEW");
  return enabled;
}
}  // namespace

PluginRoot::PluginRoot(Services& services)
    : services_(services),
      header_(services),
      hintBar_(services),
      bench_(services),
      faceplate_(services),
      toast_(services.toast),
      hintTracker_(services.hints, *this),
      pointerTracker_(services.pointer, *this) {
  setOpaque(true);
  setFocusContainerType(FocusContainerType::keyboardFocusContainer);
  // Read when a screen reader enters the plugin.
  setDescription("With a control focused, period and comma move to the next and previous group of controls.");

  header_.onToggleTuner = [this](bool show) { setTunerShown(show); };
  header_.views().onSelect = [this](StudioView view) { showView(view); };
  header_.history = [this] { return history(); };
  header_.onUndo = [this] { undo(); };
  header_.onRedo = [this] { redo(); };
  header_.presetBar().beforeSave = [this] { closeTunerThen({}); };
  header_.presetBar().beforeLoad = [this] { showChainThen({}); };
  header_.presetBar().onReset = [this] { showChainThen([&] { services_.chain.resetToDefault(); }); };

  banner_.onAction = [this](BannerAction action) { handleBannerAction(action); };
  a11y::makeGroup(banner_, "Alert");
  banner_.onDismiss = [this](const juce::String& id) { services_.banners.dismiss(id); };

  // Network-dependent entry points pass the connection gate first.
  // One sign-in at a time: the
  // header stays live over the sign-in screen, so a second press is not a
  // second browser tab.
  header_.onLogin = [this] {
    if (signInShown()) return;
    services_.connection.requireConnection([this] { services_.session.login(ToneSession::LoginIntent::plain); });
  };
  header_.onLogout = [this] { logout(); };

  // The add / swap browse flows: + and ⇄ open the library through the load
  // flow, which remembers the target slot or block for the pick.
  bench_.onSelectTone = [this](ChainSide side, const std::string& id) { services_.loadFlow.select(side, id); };
  bench_.onOpenBlock = [this](const std::string& id) { inspect(id); };
  services_.loadFlow.onBrowse = [this](bool tones) {
    setBrowserShown(true);
    if (tones && library_ != nullptr) library_->showTones();
  };
  // A pick landed: a docked library stays for the next one, a floating one
  // is in the way. An open inspector turns to what came.
  services_.loadFlow.onLanded = [this](const std::string& blockId) {
    if (library_ != nullptr && library_->tones() != nullptr) library_->tones()->pickLanded();
    closeAudioSearch();
    if (places_.libraryFloats) setBrowserShown(false);
    if (inspectorShown() && !blockId.empty()) inspect(blockId);
  };
  services_.loadFlow.onRefused = [this](const juce::String& problem) { services_.toast.show(problem); };
  // A browse-intent login (a sign-in CTA inside the browser) comes back to
  // the browser.
  services_.session.onAuthenticated = [this] {
    setBrowserShown(true);
    if (library_ != nullptr) library_->showTab(Library::Tab::tones);
  };

  header_.onOpenSettings = [this] { openSettings(); };
  services_.openSettings = [this] { openSettings(); };
  // Both belong to the rig: from another view they lead there.
  const auto togglePanel = [this](Panels::Id id) {
    const bool away = pageView_ != StudioView::rig;
    showView(StudioView::rig);
    services_.panels.setOpen(id, away || !services_.panels.isOpen(id));
  };
  header_.onToggleLibrary = [this, togglePanel] {
    if (browserShown()) services_.loadFlow.clearPendingTargets();
    togglePanel(Panels::Id::library);
  };
  header_.onToggleInspector = [togglePanel] { togglePanel(Panels::Id::inspector); };
  hintBar_.onToggleMacros = [togglePanel] { togglePanel(Panels::Id::macros); };
  faceplate_.onFold = [this] {
    // Folded to make room for the macros: they give it back.
    if (places_.consoleFolded && macros_ != nullptr && services_.panels.isOpen(Panels::Id::console)) services_.panels.setOpen(Panels::Id::macros, false);
    else services_.panels.toggle(Panels::Id::console);
  };

  addAndMakeVisible(header_);
  addAndMakeVisible(bench_);
  addAndMakeVisible(faceplate_);
  addAndMakeVisible(hintBar_);
  addChildComponent(banner_);
  const auto divide = [this](Divider& edge, Panels::Id id, help::Key hint) {
    edge.setHelpText(help::text(hint));
    edge.width = [this, id] {
      return (id == Panels::Id::library ? places_.library : places_.inspector).getWidth();
    };
    edge.onDrag = [this, id](int width) { services_.panels.setWidth(id, width); };
    edge.onDone = [this, id] { services_.panels.keepWidth(id); };
    edge.onReset = [this, id] { services_.panels.resetWidth(id); };
    addChildComponent(edge);
  };
  divide(libraryEdge_, Panels::Id::library, help::Key::dividerLibrary);
  divide(inspectorEdge_, Panels::Id::inspector, help::Key::dividerInspector);

  // Popovers, toast and modals sit above everything; the layer itself is
  // click-through.
  overlay_.setInterceptsMouseClicks(false, true);
  addAndMakeVisible(overlay_);
  overlay_.addChildComponent(toast_);

  addMouseListener(&focusPolicy_, true);
  services_.banners.addListener(this);
  services_.connection.addListener(this);
  services_.updates.addListener(this);
  services_.session.addListener(this);
  services_.backend.addListener(this);
  services_.panels.addListener(this);
  panelsChanged();
  bannerChanged();
  connectionProblemChanged();
  updateNoticeChanged();
  authFlowChanged();
  sessionChanged();
  // A new player starts by plugging in. Whoever has gear on the bench has done so.
  if (services_.studio.available() && !services_.prefs.getBool(kSetUpPref, false)) {
    const auto& state = services_.chain.state();
    const bool empty = std::none_of(std::begin(kChainSides), std::end(kChainSides), [&](ChainSide side) {
      return std::any_of(state.lane(side).begin(), state.lane(side).end(), [](const ChainItem& item) { return item.isTone(); });
    });
    if (empty) setSetupShown(true);
  }
  // Queued after the initial store notifications so the sample is present
  // when the host first hands keyboard focus to this editor.
  if (dialogPreviewEnabled() && envFlag("T3K_DIALOG_PREVIEW_ON_OPEN")) {
    juce::MessageManager::callAsync([self = juce::Component::SafePointer(this)] {
      if (self != nullptr) self->previewDialog(DialogPreview::update);
    });
  }
}

PluginRoot::~PluginRoot() {
  removeMouseListener(&focusPolicy_);
  if (keyWindow_ != nullptr) keyWindow_->removeKeyListener(&focusPolicy_);
  services_.session.onAuthenticated = nullptr;
  services_.loadFlow.onBrowse = nullptr;
  services_.loadFlow.onLanded = nullptr;
  services_.loadFlow.onRefused = nullptr;
  services_.panels.removeListener(this);
  services_.backend.removeListener(this);
  services_.session.removeListener(this);
  services_.updates.removeListener(this);
  services_.connection.removeListener(this);
  services_.banners.removeListener(this);
}

// Modals
juce::Image PluginRoot::snapshotBeneathOverlay(float scale) {
  juce::Image image(juce::Image::ARGB, juce::jmax(1, juce::roundToInt(getWidth() * scale)),
                    juce::jmax(1, juce::roundToInt(getHeight() * scale)), true);
  juce::Graphics g(image);
  g.addTransform(juce::AffineTransform::scale(scale));
  g.fillAll(theme::kBlack);
  for (auto* child : getChildren()) {
    if (child == &overlay_ || !child->isVisible()) continue;
    g.saveState();
    g.setOrigin(child->getPosition());
    child->paintEntireComponent(g, true);
    g.restoreState();
  }
  return image;
}

template <typename Modal, typename... Args>
std::unique_ptr<Modal> PluginRoot::openModal(Args&&... args) {
  if (frontModal() == nullptr && !modalOpener_.remembered()) modalOpener_.remember(*this);
  auto modal = std::make_unique<Modal>([this](float scale) { return snapshotBeneathOverlay(scale); },
                                       std::forward<Args>(args)...);
  modal->setBounds(getLocalBounds());
  overlay_.addAndMakeVisible(*modal);
  return modal;
}

void PluginRoot::restackModals() {
  if (audioSearch_) audioSearch_->toFront(false);
  if (updateNotice_) updateNotice_->toFront(false);
  if (connectionModal_) connectionModal_->toFront(false);
  // The dialog in front holds the keyboard while it is up; when the last
  // one goes, focus returns to the control it opened over.
  if (connectionModal_ && updateNotice_) updateNotice_->releaseFocus();
  if (audioSearch_ && (connectionModal_ || updateNotice_)) audioSearch_->releaseFocus();
  if (auto* top = frontModal()) top->takeFocus();
  else modalOpener_.restore();
}

ModalLayer* PluginRoot::frontModal() const {
  if (connectionModal_) return connectionModal_.get();
  if (updateNotice_) return updateNotice_.get();
  return audioSearch_.get();
}

// The dialog's own buttons close it, so it goes on the next message-loop
// turn rather than under their feet.
void PluginRoot::openAudioSearch() {
  if (audioSearch_ != nullptr || library_ == nullptr || !services_.session.authenticated()) return;
  auto modal = openModal<AudioSearchModal>(services_);
  const auto close = [self = juce::Component::SafePointer(this)] {
    juce::MessageManager::callAsync([self] {
      if (self != nullptr) self->closeAudioSearch();
    });
  };
  modal->onDismiss = close;
  modal->onSearch = [self = juce::Component::SafePointer(this), close](AudioSearch search) {
    if (self != nullptr && self->library_ != nullptr && self->library_->tones() != nullptr)
      self->library_->tones()->startAudioSearch(std::move(search));
    close();
  };
  audioSearch_ = std::move(modal);
  restackModals();
}

void PluginRoot::closeAudioSearch() {
  if (audioSearch_ == nullptr) return;
  audioSearch_.reset();
  restackModals();
}

// Sample dialogs for the manual screen-reader checks in a real host
// (testbed/accessibility.md), off unless the process was started with
// T3K_DIALOG_PREVIEW=1: Ctrl+Alt+Shift+U / O / S. No version endpoint,
// download, retry or saved snooze.
bool PluginRoot::previewDialogKey(const juce::KeyPress& key) {
  const auto mods = key.getModifiers();
  if (!mods.isCtrlDown() || !mods.isAltDown() || !mods.isShiftDown() || !dialogPreviewEnabled()) return false;
  if (key.isKeyCode('U')) previewDialog(DialogPreview::update);
  else if (key.isKeyCode('O')) previewDialog(DialogPreview::offline);
  else if (key.isKeyCode('S')) previewDialog(DialogPreview::insecure);
  else return false;
  return true;
}

void PluginRoot::previewDialog(DialogPreview kind) {
  if (frontModal() != nullptr) return;
  const auto close = [self = juce::Component::SafePointer(this)] {
    juce::MessageManager::callAsync([self] {
      if (self == nullptr) return;
      self->updateNotice_.reset();
      self->connectionModal_.reset();
      self->restackModals();
    });
  };
  if (kind == DialogPreview::update) {
    auto modal = openModal<UpdateNotice>(UpdateInfo{"0.0.0-test",
        "<p>This is an accessibility test. No update is required. Tab through the buttons, then press Escape to close.</p>", ""});
    modal->onRemindLater = [close](int) { close(); };
    updateNotice_ = std::move(modal);
  } else {
    auto modal = openModal<ConnectionModal>(
        kind == DialogPreview::offline ? ConnectionGate::Problem::offline : ConnectionGate::Problem::insecure, false);
    modal->onDismiss = close;
    modal->onRetry = close;
    connectionModal_ = std::move(modal);
  }
  restackModals();
}

// The sign-in screen is up exactly while the flow is not idle; the screen
// itself follows the phase moves. Posted: the change arrives from inside
// the button handler that started it.
void PluginRoot::authFlowChanged() {
  juce::MessageManager::callAsync([self = juce::Component::SafePointer(this)] {
    if (self == nullptr) return;
    const bool inFlight = self->services_.session.authFlow().phase != ToneSession::AuthFlow::Phase::idle;
    if (inFlight == self->signInShown()) return;
    if (inFlight) {
      self->signInOpener_.remember(*self);
      self->announceSignIn_ = !self->services_.session.authenticated();
      self->signIn_ = std::make_unique<SignInScreen>(self->services_);
      self->addChildComponent(*self->signIn_);
      self->services_.hints.setHover({});
    } else {
      const bool focusInside = self->signIn_->hasKeyboardFocus(true);
      if (self->services_.session.authenticated()) self->sessionChanged();  // announces the landing
      self->signIn_.reset();
      self->syncTakeovers();
      self->resized();
      // The keyboard was on the page: back to what opened it (a control the
      // page covered shows again only now), else the account button, which
      // now reads as signed in.
      if (focusInside && !self->signInOpener_.restore()) self->header_.focusAccount();
      self->signInOpener_.forget();
      return;
    }
    self->syncTakeovers();
    self->resized();
    // Into the page as it opens, when the keyboard was in the plugin.
    if (self->signInOpener_.remembered() && self->signIn_ != nullptr) a11y::focusFirst(*self->signIn_);
  });
}

// A sign-in started here speaks its landing once (the account button's own
// description follows the session in PluginHeader).
void PluginRoot::sessionChanged() {
  if (!services_.session.authenticated()) closeAudioSearch();  // it needs the session
  if (!announceSignIn_ || !services_.session.authenticated()) return;
  announceSignIn_ = false;
  const auto user = services_.session.user();
  help::announce(user && user->name().isNotEmpty() ? "Signed in as " + user->name() : juce::String("Signed in"));
}

// Store changes arrive from inside a modal's own button handler, so the
// modal is rebuilt on the next message-loop turn rather than under its feet.
void PluginRoot::connectionProblemChanged() {
  juce::MessageManager::callAsync([self = juce::Component::SafePointer(this)] {
    if (self == nullptr) return;
    const auto& problem = self->services_.connection.problem();
    self->connectionModal_.reset();
    if (!problem) { self->restackModals(); return; }
    auto& s = self->services_;
    auto modal = self->openModal<ConnectionModal>(*problem, s.backend.canOpenDateTimeSettings());
    modal->onRetry = [&s] { s.connection.retry(); };
    modal->onDismiss = [&s] { s.connection.dismiss(); };
    modal->onOpenDateTimeSettings = [&s] { s.backend.openDateTimeSettings(); };
    self->connectionModal_ = std::move(modal);
    self->restackModals();
  });
}

void PluginRoot::updateNoticeChanged() {
  juce::MessageManager::callAsync([self = juce::Component::SafePointer(this)] {
    if (self == nullptr) return;
    const auto& notice = self->services_.updates.notice();
    self->updateNotice_.reset();
    if (!notice) { self->restackModals(); return; }
    auto& s = self->services_;
    auto modal = self->openModal<UpdateNotice>(*notice);
    modal->onRemindLater = [&s](int days) { s.updates.remindLater(days); };
    self->updateNotice_ = std::move(modal);
    self->restackModals();
  });
}

// The banner takes a strip under the rail and everything else moves down.
void PluginRoot::bannerChanged() {
  const auto& active = services_.banners.active();
  const bool arrives = active && !banner_.isVisible();
  if (active) {
    banner_.setSpec(*active);
    describeBanner(*active);
  }
  // The set-up says what a banner about the devices would.
  const bool shown = active.has_value() && setup_ == nullptr;
  if (banner_.isVisible() == shown) return;
  banner_.setVisible(shown);
  resized();
  if (arrives && shown) help::announce(plainText(active->content));
}

void PluginRoot::describeBanner(const BannerSpec& spec) {
  const auto text = plainText(spec.content);
  banner_.setDescription(text);
  // Its buttons keep their visible labels as names ("Open Settings",
  // "Ignore") and carry the alert as context.
  for (auto* child : banner_.getChildren())
    if (auto* button = dynamic_cast<juce::Button*>(child)) button->setDescription(text);
}

void PluginRoot::parentHierarchyChanged() {
  if (auto* top = getTopLevelComponent(); top != this && top != keyWindow_.getComponent()) {
    if (keyWindow_ != nullptr) keyWindow_->removeKeyListener(&focusPolicy_);
    keyWindow_ = top;
    top->addKeyListener(&focusPolicy_);
  }
}

// Keyboard focus (see the header): JUCE's tab order, with no default.
std::unique_ptr<juce::ComponentTraverser> PluginRoot::createKeyboardFocusTraverser() {
  return std::make_unique<NoDefaultFocus>();
}

bool PluginRoot::FocusPolicy::keyPressed(const juce::KeyPress& key, juce::Component*) {
  if (root_.previewDialogKey(key) || root_.zoomKey(key)) return true;
  // Focus resting on the window itself (a standalone DocumentWindow takes
  // it when the OS activates it) is nothing focused as far as the UI goes.
  auto* focused = juce::Component::getCurrentlyFocusedComponent();
  if (focused != nullptr && !root_.isParentOf(focused)) focused = nullptr;

  // A dialog is the whole UI while it is up: Tab and Escape are its own
  // even before it has the focus, and a key that would act on a control
  // behind it moves the focus to it instead. Other keys it leaves alone,
  // so Space and Enter still reach the host.
  if (auto* modal = root_.frontModal()) {
    if (key == juce::KeyPress::escapeKey || key.isKeyCode(juce::KeyPress::tabKey)) return modal->keyPressed(key);
    if (focused == nullptr || focused == modal || modal->isParentOf(focused)) return false;
    modal->takeFocus();
    return true;
  }
  // Shift+F10 (and the Applications key): the context menu or Advanced
  // panel of the focused control, or of the group it sits in.
  if (a11y::isContextMenuKey(key)) {
    for (auto* c = focused; c != nullptr && c != &root_; c = c->getParentComponent())
      if (auto* target = dynamic_cast<a11y::ContextMenuTarget*>(c)) {
        target->keyboardContextMenu();
        return true;
      }
    return false;
  }
  if (focused != nullptr) return false;
  if (auto* page = root_.frontPage(); page != nullptr && page->pageKey(key)) return true;
  // A screen opened with the mouse leaves nothing focused, so its Escape
  // arrives here rather than through PluginRoot::keyPressed.
  if (key == juce::KeyPress::escapeKey) return root_.closeFrontScreen();
  if (key.isKeyCode(juce::KeyPress::tabKey)) {
    // The Settings takeover is its own Tab cycle while it is up: its content
    // is out of the root's order, and the chrome under it must stay out of
    // reach.
    auto* settings = root_.settingsInFront();
    const auto order = juce::KeyboardFocusTraverser().getAllComponents(
        settings != nullptr ? static_cast<juce::Component*>(settings) : &root_);
    if (order.empty()) return false;
    (key.getModifiers().isShiftDown() ? order.back() : order.front())->grabKeyboardFocus();
    return true;
  }
  // The scroll keys move what is on the screen, as a browser scrolls
  // its document with nothing focused. (With a control focused they bubble
  // up from it to the scroller around it instead, DragScroller::keyPressed,
  // so this is the only route they need here.)
  return root_.transportKey(key) || root_.scrollByKey(key);
}

bool PluginRoot::FocusPolicy::keyStateChanged(bool, juce::Component*) {
#if JUCE_WINDOWS
  // JUCE reports VK_APPS through key-state callbacks rather than keyPressed.
  const bool down = juce::KeyPress::isKeyCurrentlyDown(a11y::kApplicationsKey);
  if (down && !std::exchange(applicationsKeyDown_, down)) return keyPressed(juce::KeyPress(a11y::kApplicationsKey), nullptr);
  applicationsKeyDown_ = down;
#endif
  return false;
}

SettingsScreen* PluginRoot::settingsInFront() const {
  // A modal over the page takes the keyboard with it.
  if (frontModal() != nullptr) return nullptr;
  return settings_.get();
}

Page* PluginRoot::frontPage() const {
  const bool covered = frontModal() != nullptr || settings_ != nullptr || setup_ != nullptr || stage_ != nullptr || tuner_ != nullptr || signIn_ != nullptr;
  return covered ? nullptr : page_.get();
}

bool PluginRoot::scrollByKey(const juce::KeyPress& key) {
  const auto take = [&](DragScroller* s) { return s != nullptr && s->scrollByKey(key); };
  if (frontModal() != nullptr) return false;  // behind a scrim: nothing moves
  if (settings_ != nullptr) return take(&settings_->scroller());
  if (setup_ != nullptr || stage_ != nullptr || tunerShown() || signInShown()) return false;  // none of them scrolls
  if (page_ != nullptr) return take(page_->scroller());
  auto* library = library_ != nullptr ? &library_->scroller() : nullptr;
  auto* inspector = inspector_ != nullptr ? &inspector_->scroller() : nullptr;
  if (library != nullptr && places_.libraryFloats) return take(library);
  if (inspector != nullptr && places_.inspectorFloats) return take(inspector);
  // A docked panel gets the keys the bench has no use for: up and down.
  return take(&bench_.scroller()) || take(inspector) || take(library);
}

void PluginRoot::FocusPolicy::mouseDown(const juce::MouseEvent& event) {
  // A text field may already have taken focus in its own mouseDown.
  auto* focused = juce::Component::getCurrentlyFocusedComponent();
  auto* pressed = event.eventComponent;
  if (focused == nullptr || pressed == nullptr || !root_.isParentOf(focused)) return;
  if (focused == pressed || focused->isParentOf(pressed) || pressed->isParentOf(focused)) return;
  focused->giveAwayKeyboardFocus();
}

bool PluginRoot::zoomKey(const juce::KeyPress& key) {
  const auto mods = key.getModifiers();
  if (!mods.isCommandDown() || mods.isAltDown()) return false;
  if (!services_.chain.state().standalone && !hasKeyboardFocus(true)) return false;
  const auto is = [&](std::initializer_list<int> codes) {
    return std::any_of(codes.begin(), codes.end(), [&](int code) { return key.isKeyCode(code); });
  };
  if (is({'=', '+', juce::KeyPress::numberPadAdd})) services_.zoom.step(1);
  else if (is({'-', juce::KeyPress::numberPadSubtract})) services_.zoom.step(-1);
  else if (is({'0', juce::KeyPress::numberPad0})) services_.zoom.actualSize();
  else return false;
  help::announce("Zoom " + services_.zoom.label());
  return true;
}

// A text field, a menu or deck, or a dialog has the keyboard: a key that
// bubbles out of it is still not the screen's to act on.
bool PluginRoot::keysBelongElsewhere(const juce::Component& focused) const {
  if (frontModal() != nullptr || overlay_.isParentOf(&focused)) return true;
  for (auto* c = &focused; c != nullptr && c != this; c = c->getParentComponent())
    if (dynamic_cast<const juce::TextEditor*>(c) != nullptr) return true;
  return false;
}

bool PluginRoot::moveToGroup(bool forward) {
  auto* settings = settingsInFront();
  auto* group = a11y::moveToGroup(settings != nullptr ? static_cast<juce::Component&>(*settings) : *this, forward);
  if (group == nullptr) return false;
#if JUCE_MAC
  // NVDA and Narrator name a group as focus enters it; VoiceOver reads only
  // the control, so say where it landed.
  help::announce(group->getTitle() + " group");
#endif
  return true;
}

// Keys bubble up to here from a focused control, so this is the keyboard
// user's path only: with nothing focused (any mouse or touch use) every key
// goes to FocusPolicy and, unclaimed there, on to the host.
bool PluginRoot::keyPressed(const juce::KeyPress& key) {
  auto* focused = getCurrentlyFocusedComponent();
  if (focused == nullptr || !isParentOf(focused)) return false;
  const bool screenKeys = !keysBelongElsewhere(*focused);
  bool forward = true;
  if (a11y::isGroupKey(key, forward)) return screenKeys && moveToGroup(forward);
  if (screenKeys && transportKey(key)) return true;
  if (key != juce::KeyPress::escapeKey) return false;
  // Escape is the screen's Back; with no screen open, or from a field, menu
  // or dialog that let it through, it drops the focus.
  if (screenKeys && closeFrontScreen()) return true;
  focused->giveAwayKeyboardFocus();
  return true;
}

bool PluginRoot::closeFrontScreen() {
  if (settings_ != nullptr) {
    closeSettings();  // returns focus to settingsOpener_
    return true;
  }
  if (setup_ != nullptr) {
    setSetupShown(false);
    return true;
  }
  if (stage_ != nullptr) {
    showView(pageView_);
    return true;
  }
  if (tunerShown()) {
    setTunerShown(false);  // returns focus to the tuner button
    return true;
  }
  if (signInShown()) {
    signIn_->back();  // the page's back arrow; authFlowChanged returns focus to signInOpener_
    return true;
  }
  // A docked panel is part of the workspace: Escape is its Close only while
  // the keyboard is in it. Posted: it tears down what the focused control
  // sits in, and then returns focus to what opened it.
  const auto close = [this](Panels::Id id) {
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this), id] {
      if (self == nullptr) return;
      if (id == Panels::Id::library) self->services_.loadFlow.clearPendingTargets();
      self->services_.panels.setOpen(id, false);
    });
    return true;
  };
  if (library_ != nullptr && (places_.libraryFloats || library_->hasKeyboardFocus(true))) return close(Panels::Id::library);
  if (inspector_ != nullptr && (places_.inspectorFloats || inspector_->hasKeyboardFocus(true))) return close(Panels::Id::inspector);
  return false;
}

void PluginRoot::handleBannerAction(BannerAction action) {
  switch (action) {
    case BannerAction::openSettings:
      openSettings(SettingsScreen::Tab::system);
      break;
    case BannerAction::switchToAsio:
      services_.audioDevice.setDeviceType("ASIO");
      break;
    case BannerAction::openMicSettings:
      services_.audioDevice.openMicSettings();
      break;
    case BannerAction::resumeOutput:
      services_.backend.clearOutputRunaway();
      break;
  }
}

// Takeovers
void PluginRoot::setTunerShown(bool shown) {
  if (shown == tunerShown()) return;
  // A MIDI toggle can arrive while the DAW owns focus. Move focus only
  // within an active editor, and on close only if the tuner held it.
  const bool moveFocus = frontModal() == nullptr && getPeer() != nullptr && getPeer()->isFocused()
      && (shown ? hasKeyboardFocus(true) : tuner_->hasKeyboardFocus(true));
  if (shown) {
    tuner_ = std::make_unique<TunerView>(services_);
    tuner_->onClose = [this] { setTunerShown(false); };
    addAndMakeVisible(*tuner_, getIndexOfChildComponent(&bench_) + 1);
  } else {
    tuner_.reset();
  }
  syncTakeovers();
  header_.setTunerShown(shown);
  resized();
  if (!moveFocus) return;
  if (shown) tuner_->grabKeyboardFocus();
  else header_.focusTunerButton();
}

std::pair<bool, bool> PluginRoot::history() const {
  if (view() != StudioView::track) return {services_.chain.state().canUndo, services_.chain.state().canRedo};
  const auto* session = services_.studio.available() ? services_.studio.workstation().session() : nullptr;
  return {session != nullptr && session->undoName().isNotEmpty(), session != nullptr && session->redoName().isNotEmpty()};
}

void PluginRoot::setSetupShown(bool shown) {
  if (shown == (setup_ != nullptr)) return;
  if (shown) {
    closeSettings();
    setTunerShown(false);
    showView(StudioView::rig);
    setup_ = std::make_unique<SetupView>(services_);
    setup_->onStep = [this](int direction) { header_.presetBar().step(direction); };
    setup_->onDone = [this] {
      // From a key inside the view: once its click has unwound.
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
        if (self != nullptr) self->setSetupShown(false);
      });
    };
    addAndMakeVisible(*setup_);
    setup_->toBehind(&overlay_);
    services_.hints.setHover({});
  } else {
    setup_.reset();
    services_.prefs.setBool(kSetUpPref, true);
  }
  bannerChanged();
  syncTakeovers();
  resized();
  if (setup_ != nullptr) setup_->grabKeyboardFocus();  // for Escape
}

void PluginRoot::undo() {
  closeTunerThen([&] {
    if (view() == StudioView::track) services_.studio.undo();
    else services_.chain.undo();
  });
}

void PluginRoot::redo() {
  closeTunerThen([&] {
    if (view() == StudioView::track) services_.studio.redo();
    else services_.chain.redo();
  });
}

bool PluginRoot::transportKey(const juce::KeyPress& key) {
  auto& studio = services_.studio;
  if (!studio.available() || key.getModifiers().isAnyModifierKeyDown() || settings_ != nullptr || setup_ != nullptr) return false;
  if (key.isKeyCode(juce::KeyPress::spaceKey)) studio.togglePlay();
  else if (key.isKeyCode('R')) studio.toggleRecord();
  else if (key.isKeyCode(juce::KeyPress::returnKey)) studio.toStart();
  else return false;
  return true;
}

void PluginRoot::showView(StudioView view) {
  if ((view == StudioView::track || view == StudioView::lab) && !services_.studio.available()) return;
  if (setup_ != nullptr) setSetupShown(false);
  if (view == this->view()) return;
  if (view == StudioView::stage) {
    showChainThen({});
    stage_ = std::make_unique<StageView>(services_);
    stage_->onExit = [this] {
      // From the button inside the view: once its click has unwound.
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
        if (self != nullptr) self->showView(self->pageView_);
      });
    };
    stage_->onStep = [this](int direction) { header_.presetBar().step(direction); };
    addAndMakeVisible(*stage_);
    stage_->toBehind(&overlay_);
    services_.hints.setHover({});
  } else {
    stage_.reset();
    if (view != pageView_) {
      setTunerShown(false);
      pageView_ = view;
      page_ = view == StudioView::track ? makeTrackView(services_) : view == StudioView::lab ? makeLabView(services_) : nullptr;
      if (page_ != nullptr) addChildComponent(*page_, getIndexOfChildComponent(&bench_) + 1);
    }
  }
  header_.views().show(view);
  header_.syncHistory();
  syncTakeovers();
  resized();
  // A page-turner pedal types arrows, so on its own the app takes the keys
  // for Stage; in a host they stay the host's until a control has focus.
  if (stage_ != nullptr && services_.chain.state().standalone) stage_->grabKeyboardFocus();
}

// The MIDI-mapped tuner control. Stage's own tuner is always on.
void PluginRoot::tunerToggleRequested() {
  if (stage_ != nullptr) return;
  // Settings covers the whole window: close it so the tuner shows.
  if (!tunerShown()) closeSettings();
  setTunerShown(!tunerShown());
}

// Panels
void PluginRoot::panelsChanged() {
  const auto& panels = services_.panels;
  if (panels.isOpen(Panels::Id::library) != browserShown()) {
    libraryChanged();
    lastOpened_ = Panels::Id::library;
  }
  if (panels.isOpen(Panels::Id::inspector) != inspectorShown()) {
    inspectorChanged();
    lastOpened_ = Panels::Id::inspector;
  }
  if (panels.isOpen(Panels::Id::macros) != (macros_ != nullptr)) {
    if (macros_ == nullptr) {
      macros_ = std::make_unique<MacroStrip>(services_);
      addChildComponent(*macros_, getIndexOfChildComponent(&bench_) + 1);
      lastRow_ = Panels::Id::macros;
    } else {
      macros_.reset();
    }
  }
  if (panels.isOpen(Panels::Id::tray) != (tray_ != nullptr)) {
    lastRow_ = Panels::Id::tray;
    if (tray_ == nullptr && services_.studio.available()) {
      tray_ = makePracticeTray(services_);
      addChildComponent(*tray_, getIndexOfChildComponent(&faceplate_));
    } else {
      tray_.reset();
    }
  }
  syncTakeovers();
  resized();
}

void PluginRoot::libraryChanged() {
  const bool shown = !browserShown();
  // The keyboard follows the panel only when it is already in the plugin.
  const bool transferFocus = hasKeyboardFocus(true);
  if (shown) {
    browserOpener_.remember(*this);
    library_ = std::make_unique<Library>(services_);
    // Closing without picking abandons any pending swap / insert target.
    // From the button inside the panel: once its click has unwound.
    library_->onClose = [this] {
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
        if (self == nullptr) return;
        self->services_.loadFlow.clearPendingTargets();
        self->setBrowserShown(false);
      });
    };
    // The sign-in CTAs run the login flow and return to this same panel.
    library_->onSignIn = [this] {
      if (signInShown()) return;
      services_.connection.requireConnection([this] { services_.session.login(ToneSession::LoginIntent::browse); });
    };
    library_->onSearchByAudio = [this] {
      services_.connection.requireConnection([this] { openAudioSearch(); });
    };
    library_->onPick = [this](const FxSpec& pedal) { services_.loadFlow.addPedal(pedal); };
    library_->onCarry = [this](const FxSpec& pedal, const juce::MouseEvent& e) { carryGear({hardware::itemFor(pedal)}, e); };
    library_->onLetGo = [this](const FxSpec& pedal) {
      library_->setAlpha(1.0f);
      if (const auto spot = bench_.letGo()) services_.loadFlow.addPedal(pedal, spot->side, spot->index);
    };
    library_->onPickGroup = [this](const Groups::Group& group) { services_.loadFlow.addGroup(group.id, group.name); };
    library_->onCarryGroup = [this](const Groups::Group& group, const juce::MouseEvent& e) { carryGear(group.gear, e); };
    library_->onLetGoGroup = [this](const Groups::Group& group) {
      library_->setAlpha(1.0f);
      if (const auto spot = bench_.letGo()) services_.loadFlow.addGroup(group.id, group.name, spot->side, spot->index);
    };
    addChildComponent(*library_, getIndexOfChildComponent(&libraryEdge_));
  } else {
    closeAudioSearch();
    bench_.letGo();
    library_.reset();
  }
  if (!transferFocus) {
    if (!shown) browserOpener_.forget();
    return;
  }
  juce::MessageManager::callAsync([self = juce::Component::SafePointer(this), shown] {
    if (self == nullptr || self->browserShown() != shown || self->hasKeyboardFocus(true)) return;
    // Into the panel as it opens; on close back to what opened it.
    if (shown) a11y::focusFirst(self->library_->front());
    else self->browserOpener_.restore(&self->bench_);
  });
}

void PluginRoot::carryGear(const std::vector<ChainItem>& gear, const juce::MouseEvent& e) {
  setTunerShown(false);
  const auto at = getLocalPoint(e.eventComponent, e.getPosition());
  // A floating library is off the bench as soon as the pedal is off it.
  const bool onLibrary = places_.library.contains(at);
  if (places_.libraryFloats && !onLibrary) library_->setAlpha(0.0f);
  const bool covered = (onLibrary && library_->getAlpha() > 0.0f) || (places_.inspectorFloats && places_.inspector.contains(at));
  bench_.carry(gear, e, bench_.getBounds().contains(at) && !covered);
}

void PluginRoot::inspectorChanged() {
  if (inspectorShown()) {
    const bool focusInside = inspector_->hasKeyboardFocus(true);
    const auto block = inspector_->blockId();
    inspector_.reset();
    bench_.setSelected({});
    if (focusInside) bench_.focusTile(block);
    return;
  }
  inspector_ = std::make_unique<Inspector>(services_);
  inspector_->onClose = [this] {
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
      if (self != nullptr) self->services_.panels.setOpen(Panels::Id::inspector, false);
    });
  };
  inspector_->onSelect = [this](const std::string& id) { bench_.setSelected(id); };
  inspector_->onSwap = [this](const std::string& id) {
    services_.loadFlow.select(services_.chain.state().sideOf(id).value_or(ChainSide::left), id);
  };
  addChildComponent(*inspector_, getIndexOfChildComponent(&libraryEdge_));
  inspector_->show({});
  bench_.setSelected(inspector_->blockId());
}

void PluginRoot::inspect(const std::string& blockId) {
  const bool keyboard = bench_.hasKeyboardFocus(true);
  services_.panels.setOpen(Panels::Id::inspector, true);
  if (inspector_ == nullptr) return;
  inspector_->show(blockId);
  bench_.setSelected(inspector_->blockId());
  if (keyboard) a11y::focusFirst(*inspector_);
}

// What a screen covers is hidden, not left painting underneath: the meters
// tick at 30 Hz and would otherwise repaint for nothing.
void PluginRoot::syncTakeovers() {
  const bool stage = stage_ != nullptr || setup_ != nullptr, signIn = signInShown(), tuner = tunerShown();
  const bool rig = pageView_ == StudioView::rig;
  header_.setVisible(!stage);
  hintBar_.setVisible(!stage);
  bench_.setVisible(!stage && !signIn && !tuner && rig);
  if (page_) page_->setVisible(!stage && !signIn && !tuner);
  if (tray_) tray_->setVisible(!stage && !signIn);
  faceplate_.setVisible(!stage && !signIn);
  const bool panels = !stage && !signIn && rig;
  if (library_) library_->setVisible(panels);
  if (inspector_) inspector_->setVisible(panels);
  libraryEdge_.setVisible(library_ != nullptr && panels);
  inspectorEdge_.setVisible(inspector_ != nullptr && panels);
  if (macros_) macros_->setVisible(panels && !tuner);
  hintBar_.setMacrosShown(macros_ != nullptr && rig);
  header_.setPanels(browserShown() && rig, inspectorShown() && rig);
  if (signIn_) signIn_->setVisible(!stage);
}

void PluginRoot::closeTunerThen(const std::function<void()>& fn) {
  setTunerShown(false);
  if (fn) fn();
}

void PluginRoot::showChainThen(const std::function<void()>& fn) {
  setTunerShown(false);
  services_.loadFlow.clearPendingTargets();
  if (places_.libraryFloats) setBrowserShown(false);
  bench_.returnToGallery();
  if (fn) fn();
}

void PluginRoot::logout() {
  services_.loadFlow.clearPendingTargets();
  services_.session.logout();
}

// Layout
void PluginRoot::paint(juce::Graphics& g) { g.fillAll(theme::kBlack); }

void PluginRoot::openSettings(SettingsScreen::Tab tab) {
  if (settings_ != nullptr) {
    settings_->setTab(tab);
    return;
  }
  settings_ = std::make_unique<SettingsScreen>(services_, tab);
  settings_->onClose = [this] { closeSettings(); };
  settings_->setBounds(getLocalBounds());
  // Above the content column, below the overlay layer.
  addChildComponent(*settings_);
  settings_->toBehind(&overlay_);
  settings_->setVisible(true);
  services_.hints.setHover({});

  // Focus left behind the screen (the account button its menu hands focus
  // back to) would strand the keyboard: Tab walks only the Settings page,
  // and Escape would act on a control the screen covers. Move it to the
  // page's first control and remember the opener for the way back.
  if (settingsOpener_.remember(*this)) a11y::focusFirst(*settings_);
}

void PluginRoot::closeSettings() {
  if (settings_ == nullptr) return;
  // Deferred: the close click comes from a button inside the screen.
  juce::MessageManager::callAsync([safe = juce::Component::SafePointer<PluginRoot>(this)] {
    if (safe == nullptr || safe->settings_ == nullptr) return;
    const bool focusInside = safe->settings_->hasKeyboardFocus(true);
    safe->settings_.reset();
    // Keyboard focus was on the page: return it to what opened Settings.
    if (focusInside) safe->settingsOpener_.restore();
    safe->settingsOpener_.forget();
  });
}

void PluginRoot::resized() {
  overlay_.setBounds(getLocalBounds());
  if (settings_ != nullptr) settings_->setBounds(getLocalBounds());
  for (auto* modal : {static_cast<ModalLayer*>(audioSearch_.get()), static_cast<ModalLayer*>(updateNotice_.get()),
                      static_cast<ModalLayer*>(connectionModal_.get())})
    if (modal != nullptr) modal->setBounds(getLocalBounds());

  const auto& panels = services_.panels;
  workspace::Room room;
  room.width = getWidth();
  room.height = getHeight();
  room.libraryOpen = browserShown();
  room.inspectorOpen = inspectorShown();
  room.consoleOpen = panels.isOpen(Panels::Id::console) && !(macros_ != nullptr && pageView_ == StudioView::rig && getHeight() < kLowWindow);
  room.libraryWidth = panels.width(Panels::Id::library);
  room.inspectorWidth = panels.width(Panels::Id::inspector);
  room.banner = banner_.isVisible();
  room.trayOpen = tray_ != nullptr;
  places_ = workspace::arrange(room);

  // While the window moves the renders are drawn from the sizes there are;
  // they are made exact once it rests.
  if (isShowing() && getPeer() != nullptr) {
    equipment_->moving = true;
    settle_.start(kSettleMs, [this] {
      equipment_->moving = false;
      repaint();
    });
  }
  // Two floating panels would cover the bench and each other: the later one
  // stays. Posted, as either may be what is changing the arrangement.
  if (places_.libraryFloats && places_.inspectorFloats)
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
      if (self != nullptr && self->places_.libraryFloats && self->places_.inspectorFloats)
        self->services_.panels.setOpen(self->lastOpened_ == Panels::Id::library ? Panels::Id::inspector : Panels::Id::library, false);
    });
  header_.setBounds(places_.rail);
  banner_.setBounds(places_.banner);
  auto bench = places_.bench;
  if (macros_ != nullptr) {
    // With the tray up in a low window there is room for one of the two.
    if (tray_ != nullptr && bench.getHeight() < MacroStrip::kHeight + kBenchOverMacros)
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<PluginRoot>(this)] {
        if (self != nullptr && self->tray_ != nullptr && self->macros_ != nullptr)
          self->services_.panels.setOpen(self->lastRow_ == Panels::Id::macros ? Panels::Id::tray : Panels::Id::macros, false);
      });
    macros_->setBounds(bench.removeFromBottom(MacroStrip::kHeight));
  }
  bench_.setBounds(bench);
  faceplate_.setFolded(places_.consoleFolded);
  faceplate_.setBounds(places_.console);
  if (page_) page_->setBounds(places_.page);
  if (tray_) tray_->setBounds(places_.tray);
  hintBar_.setBounds(places_.strip);
  if (tuner_) tuner_->setBounds(page_ != nullptr ? places_.page : places_.bench);
  if (library_) library_->setBounds(places_.library);
  if (inspector_) inspector_->setBounds(places_.inspector);
  libraryEdge_.setBounds(places_.library.withLeft(places_.library.getRight() - 1).expanded(Divider::kGrab / 2, 0));
  inspectorEdge_.setBounds(places_.inspector.withWidth(1).expanded(Divider::kGrab / 2, 0));
  if (signIn_) signIn_->setBounds(places_.body);
  if (setup_) setup_->setBounds(getLocalBounds());
  if (stage_) stage_->setBounds(getLocalBounds().withTrimmedTop(places_.banner.getHeight()));
  if (stage_ && banner_.isVisible()) banner_.setBounds(getLocalBounds().removeFromTop(AppBanner::kHeight));

  toast_.setBottomOffset(getHeight() - (signIn_ ? places_.body.getBottom() : macros_ != nullptr && macros_->isVisible() ? bench.getBottom() : places_.page.getBottom()) + kToastGap);
}

}  // namespace t3k::ui
