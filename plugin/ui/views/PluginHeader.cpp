#include "PluginHeader.h"

#include "core/Brand.h"
#include "core/CustomIcons.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr int kPadX = 12;
constexpr int kGroupGap = 14;   // between header items
constexpr int kTight = 840;     // a rail narrower than this closes its gaps
constexpr int kPairGap = 2;     // tight pairs (undo/redo)
constexpr int kMarkSize = 24;
constexpr int kWordmark = 110;
constexpr int kWindowPad = 6, kWindowGap = 10;  // inside the program window
constexpr int kWindowMargin = 16;               // and around it
}  // namespace

PluginHeader::PluginHeader(Services& services)
    : services_(services),
      library_(custom_icons::kPanelLeft, 28, 18),
      inspector_(custom_icons::kPanelRight, 28, 18),
      views_(services.studio.available()),
      presetBar_(services),
      snapshots_(services),
      tuner_(custom_icons::kTuningFork, 28, 18) {
  library_.setHelpText(help::text(help::Key::libraryToggle));
  library_.setTitle("Library");
  library_.onClick = [this] {
    if (onToggleLibrary) onToggleLibrary();
  };
  inspector_.setHelpText(help::text(help::Key::inspectorToggle));
  inspector_.setTitle("Inspector");
  inspector_.onClick = [this] {
    if (onToggleInspector) onToggleInspector();
  };
  for (auto* button : {&library_, &inspector_}) {
    button->setToggleable(true);
    button->setFillWhenActive(true);
  }
  addAndMakeVisible(library_);
  addAndMakeVisible(views_);
  addAndMakeVisible(presetBar_);
  addAndMakeVisible(snapshots_);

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
  tools_.addAndMakeVisible(inspector_);
  addAndMakeVisible(tools_);

  // Left to right, as the bar reads (JUCE would sort by top edge first).
  int order = 1;
  for (juce::Component* c : std::initializer_list<juce::Component*>{&library_, &views_, &presetBar_, &snapshots_, &tools_})
    c->setExplicitFocusOrder(order++);
  order = 1;
  for (juce::Component* c : std::initializer_list<juce::Component*>{&undo_, &redo_, &tuner_, &account_, &inspector_})
    c->setExplicitFocusOrder(order++);

  services_.chain.addListener(this);
  services_.studio.addListener(this);
  services_.session.addListener(this);
  sessionChanged();
  syncHistory();
  setTunerShown(false);
}

PluginHeader::~PluginHeader() {
  services_.session.removeListener(this);
  services_.chain.removeListener(this);
  services_.studio.removeListener(this);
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

void PluginHeader::setPanels(bool library, bool inspector) {
  library_.setActive(library);
  library_.setToggleState(library, juce::dontSendNotification);
  inspector_.setActive(inspector);
  inspector_.setToggleState(inspector, juce::dontSendNotification);
}

void PluginHeader::syncHistory() {
  const auto& state = services_.chain.state();
  const auto [canUndo, canRedo] = history ? history() : std::pair{state.canUndo, state.canRedo};
  undo_.setEnabled(canUndo);
  redo_.setEnabled(canRedo);
}

void PluginHeader::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(theme::kSurfaceRaised, 0, theme::kSurface, box.getBottom()));
  g.fillRect(box);
  paint::hairlineH(g, 0, box.getRight(), box.getBottom() - 1, theme::kBlack);
  if (!mark_.isEmpty()) {
    auto brand = mark_;
    Brand::drawStudioMark(g, brand.removeFromLeft(kMarkSize).toFloat(), theme::kAmber);
    if (!brand.isEmpty()) {
      brand.removeFromLeft(8);
      g.setFont(Fonts::panel(11.5f));
      g.setColour(theme::kWhite);
      g.drawText("RESONIQ", brand.removeFromTop(14), juce::Justification::centredLeft, false);
      g.setFont(Fonts::mono(9.0f));
      g.setColour(theme::kTitanium);
      g.drawText("S T U D I O", brand, juce::Justification::centredLeft, false);
    }
  }

  // The program window: glass let into the metal.
  const auto window = window_.toFloat();
  paint::fill(g, window, 6.0f, juce::Colour(0xff070605));
  juce::Graphics::ScopedSaveState state(g);
  juce::Path glass;
  glass.addRoundedRectangle(window, 6.0f);
  g.reduceClipRegion(glass);
  g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack, window.getY(), theme::kBlack.withAlpha(0.0f), window.getY() + 9.0f));
  g.fillRect(window);
  paint::border(g, window, 6.0f, theme::kWhite.withAlpha(0.10f));
  const auto seam = static_cast<float>(snapshots_.getX() - kWindowGap / 2);
  g.setColour(theme::kWhite.withAlpha(0.10f));
  g.drawLine(seam + 3.0f, window.getY() + 8.0f, seam - 3.0f, window.getBottom() - 8.0f, 1.0f);
}

void PluginHeader::childBoundsChanged(juce::Component* child) {
  if (child == &snapshots_ && !layingOut_) resized();
}

void PluginHeader::resized() {
  if (getWidth() <= 0) return;
  const juce::ScopedValueSetter<bool> busy(layingOut_, true);
  const auto area = getLocalBounds().withTrimmedBottom(1).reduced(kPadX, 0);
  const int cy = area.getCentreY();
  const auto place = [&](juce::Component& c, int right) {
    c.setTopLeftPosition(right - c.getWidth(), cy - c.getHeight() / 2);
    return c.getX();
  };

  const int gap = getWidth() < kTight ? kGroupGap / 2 : kGroupGap, margin = getWidth() < kTight ? kWindowMargin / 2 : kWindowMargin;

  // Right group, laid out from the right edge.
  tools_.setBounds(getLocalBounds());  // placed in rail coordinates, then fitted
  int right = place(inspector_, area.getRight()) - gap;
  right = place(account_, right) - gap;
  right = place(tuner_, right) - gap;
  const int withoutHistory = right;
  right = place(redo_, right) - kPairGap;
  right = place(undo_, right);

  library_.setTopLeftPosition(area.getX(), cy - library_.getHeight() / 2);
  const int left = library_.getRight() + gap;

  // The program window takes what is between, giving things up in turn.
  bool mark = true, names = true;
  int pill = PresetBar::kPillWidth;
  // The app has more tabs, and a menu bar for what it leaves out here.
  bool tight = false, history = true, newKey = true;
  int brandWidth = kMarkSize;
  const auto start = [&] { return left + (mark ? brandWidth + 6 : 0) + views_.widthFor(tight); };
  const auto wanted = [&] {
    return 2 * kWindowPad + PresetBar::widthFor(pill, newKey) + kWindowGap + snapshots_.widthFor(!names);
  };
  const auto over = [&] { return wanted() - (right - start() - 2 * margin); };
  if (start() + kWordmark + margin <= (getWidth() - wanted()) / 2)
    brandWidth += kWordmark;
  if (over() > 0) names = false;
  if (over() > 0) pill = juce::jmax(PresetBar::kPillLeast, pill - over());
  if (over() > 0) mark = false;
  if (over() > 0) tight = true;
  if (over() > 0 && services_.studio.available()) {
    history = false;
    right = withoutHistory;
  }
  if (over() > 0 && services_.studio.available()) newKey = false;
  if (over() < 0) pill = juce::jmin(PresetBar::kPillWidth, pill - over());

  mark_ = mark ? juce::Rectangle<int>(left, cy - kMarkSize / 2, brandWidth, kMarkSize) : juce::Rectangle<int>();
  undo_.setVisible(history);
  redo_.setVisible(history);
  tools_.fitToChildren();
  presetBar_.showNew(newKey);
  views_.setTight(tight);
  views_.setTopLeftPosition(start() - views_.getWidth(), cy - views_.getHeight() / 2);
  snapshots_.setCompact(!names);
  const int width = wanted();
  const int x = juce::jlimit(start() + margin, juce::jmax(start() + margin, right - margin - width),
                             (getWidth() - width) / 2);
  window_ = {x, cy - PresetBar::kHeight / 2, width, PresetBar::kHeight};
  presetBar_.setBounds(x + kWindowPad, window_.getY(), PresetBar::widthFor(pill, newKey), PresetBar::kHeight);
  snapshots_.setTopLeftPosition(presetBar_.getRight() + kWindowGap, window_.getY());
  repaint();
}

}  // namespace t3k::ui
