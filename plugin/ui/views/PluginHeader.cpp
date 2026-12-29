#include "PluginHeader.h"

#include "core/Brand.h"
#include "core/CustomIcons.h"
#include "core/Design.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr int kPadX = 24;
constexpr int kGroupGap = 24;  // between header items
constexpr int kPairGap = 8;    // tight pairs (undo/redo)
constexpr int kMarkSize = 28;
}  // namespace

PluginHeader::PluginHeader(Services& services)
    : services_(services),
      presetBar_(services),
      tuner_(custom_icons::kTuningFork, 28, 18) {
  addAndMakeVisible(views_);
  addAndMakeVisible(presetBar_);

  tuner_.setHelpText(help::text(help::Key::tuner));
  tuner_.setFillWhenActive(true);
  tuner_.onClick = [this] {
    if (onToggleTuner) onToggleTuner(!tunerShown_);
  };
  tools_.addAndMakeVisible(tuner_);

  undo_.setHelpText(help::text(help::Key::undo));
  undo_.onClick = [this] {
    if (onUndo) onUndo();
  };
  redo_.setHelpText(help::text(help::Key::redo));
  redo_.onClick = [this] {
    if (onRedo) onRedo();
  };
  tools_.addAndMakeVisible(undo_);
  tools_.addAndMakeVisible(redo_);

  account_.onOpenSettings = [this] {
    if (onOpenSettings) onOpenSettings();
  };
  account_.onLogin = [this] {
    if (onLogin) onLogin();
  };
  account_.onLogout = [this] {
    if (onLogout) onLogout();
  };
  tools_.addAndMakeVisible(account_);
  addAndMakeVisible(tools_);

  // Left to right, as the bar reads (JUCE would sort by top edge first).
  views_.setExplicitFocusOrder(1);
  presetBar_.setExplicitFocusOrder(2);
  tools_.setExplicitFocusOrder(3);
  int order = 1;
  for (juce::Component* c : std::initializer_list<juce::Component*>{&tuner_, &undo_, &redo_, &account_})
    c->setExplicitFocusOrder(order++);

  services_.chain.addListener(this);
  services_.session.addListener(this);
  sessionChanged();
  chainChanged(services_.chain.state());
  setTunerShown(false);
  setSize(design::kWidth, kHeight);
}

PluginHeader::~PluginHeader() {
  services_.session.removeListener(this);
  services_.chain.removeListener(this);
}

void PluginHeader::sessionChanged() {
  const auto& session = services_.session;
  account_.setAuthenticated(session.authenticated());
  const auto user = session.user();
  account_.setDisplayName(user ? user->name() : juce::String());
  const auto url = user ? user->avatarUrl : juce::String();
  if (url == avatarUrl_ && (url.isNotEmpty() || !session.authenticated())) return;
  avatarUrl_ = url;
  account_.setAvatar(services_.images, url);
}

void PluginHeader::setTunerShown(bool shown) {
  tunerShown_ = shown;
  // Lit + HIGHLIGHT fill while the tuner is up; the icon itself stays white.
  tuner_.setActive(true);
  tuner_.setFillWhenActive(shown);
}

void PluginHeader::chainChanged(const ChainState& state) {
  undo_.setEnabled(state.canUndo);
  redo_.setEnabled(state.canRedo);
}

void PluginHeader::paint(juce::Graphics& g) {
  g.fillAll(theme::kBlack);
  paint::hairlineH(g, 0, static_cast<float>(getWidth()), static_cast<float>(getHeight() - 1),
                   theme::kBorder);
  Brand::drawStudioMark(g, juce::Rectangle<float>(kMarkSize, kMarkSize).withPosition(kPadX, (getHeight() - 1 - kMarkSize) / 2.0f),
                        theme::kWhite);
}

void PluginHeader::resized() {
  // The 1px bottom border is inside the 64px box; items centre in the 63px
  // content row like the flex container did.
  auto area = getLocalBounds().withTrimmedBottom(1).reduced(kPadX, 0);
  // 31.5 in the browser; rounding up puts even-height boxes where the
  // browser's anti-aliased edges land.
  const int cy = (area.getHeight() + 1) / 2;
  auto place = [&](juce::Component& c, int right) {
    c.setBounds(right - c.getWidth(), cy - c.getHeight() / 2, c.getWidth(), c.getHeight());
    return c.getX();
  };

  views_.setTopLeftPosition(area.getX() + kMarkSize + 12, cy - views_.getHeight() / 2);
  tools_.setBounds(getLocalBounds());  // placed in header coordinates, then fitted

  // Right group, laid out from the right edge: account, undo/redo, tuner,
  // presets.
  int x = place(account_, area.getRight()) - kGroupGap;
  x = place(redo_, x) - kPairGap;
  x = place(undo_, x) - kGroupGap;
  x = place(tuner_, x) - kGroupGap;
  tools_.fitToChildren();
  place(presetBar_, x);
}

}  // namespace t3k::ui
