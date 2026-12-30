#include "Sessions.h"

#include "Keys.h"
#include "core/Help.h"
#include "core/Paint.h"

namespace t3k::ui::track {

namespace {
constexpr int kRowHeight = 38, kListWidth = 380, kReelMost = 210;
constexpr int kHeading = 26;
}  // namespace

juce::String whenText(juce::Time time, juce::Time now) {
  const auto day = [](juce::Time t) { return t.formatted("%Y%m%d"); };
  if (day(time) == day(now)) return "Today " + time.formatted("%H:%M");
  if (day(time) == day(now - juce::RelativeTime::days(1))) return "Yesterday " + time.formatted("%H:%M");
  return time.formatted(time.getYear() == now.getYear() ? "%d %b" : "%d %b %Y").trimCharactersAtStart("0");
}

juce::Time savedAt(const juce::File& folder) {
  const auto file = folder.getChildFile("session.json");
  return (file.existsAsFile() ? file : folder).getLastModificationTime();
}

bool renameSession(Studio& studio, const juce::String& name) {
  auto* session = studio.workstation().session();
  const auto legal = juce::File::createLegalFileName(name.trim());
  if (session == nullptr || legal.isEmpty() || studio.isRecording()) return false;
  const auto from = session->folder();
  if (legal == from.getFileName()) return true;
  const auto to = from.getSiblingFile(legal);
  // On a disk that ignores case, "take" and "Take" are one folder.
  if (to.exists() && !legal.equalsIgnoreCase(from.getFileName())) return false;
  if (!studio.close()) return false;
  const bool moved = from.moveFileTo(to);
  return studio.open(moved ? to : from) && moved;
}

// ---- the name above the tracks ----

SessionKey::SessionKey(Studio& studio) : studio_(studio) {
  setTitle("Session");
  setHelpText(help::text(help::Key::sessionMenu));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SessionKey::sync() {
  const auto now = studio_.sessionName();
  if (now == name_) return;
  name_ = now;
  setTitle("Session: " + now);
  repaint();
}

void SessionKey::paintButton(juce::Graphics& g, bool over, bool down) {
  const auto b = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(over ? 0xff302c27 : 0xff282521), 0, juce::Colour(0xff1c1a17), b.getBottom()));
  g.fillRect(b);
  paint::hairlineH(g, 0, b.getRight(), b.getBottom() - 1.0f, theme::kBlack);
  g.setColour(theme::kBlack);
  g.fillRect(b.withLeft(b.getRight() - 1.0f));
  auto area = getLocalBounds().withTrimmedLeft(12).withTrimmedRight(12).translated(0, down ? 1 : 0);
  Icons::draw(g, Icon::ChevronDown, area.removeFromRight(12).toFloat().withSizeKeepingCentre(11.0f, 11.0f), over ? theme::kWhite : theme::kGray);
  if (editor_ == nullptr) paint::text(g, name_, area.withTrimmedRight(6), Fonts::sans(12.0f, true), over ? theme::kWhite : theme::kTitanium);
}

void SessionKey::resized() {
  if (editor_ != nullptr) editor_->setBounds(getLocalBounds().reduced(6, 4));
}

void SessionKey::rename() {
  editor_ = std::make_unique<juce::TextEditor>();
  editor_->setFont(Fonts::sans(12.0f, true));
  editor_->setText(name_, juce::dontSendNotification);
  editor_->setTitle("Session name");
  editor_->setInputRestrictions(80);
  editor_->setColour(juce::TextEditor::backgroundColourId, theme::kBlack);
  editor_->setColour(juce::TextEditor::outlineColourId, theme::kAmber.withAlpha(0.65f));
  editor_->setColour(juce::TextEditor::focusedOutlineColourId, theme::kAmber.withAlpha(0.65f));
  addAndMakeVisible(*editor_);
  resized();
  editor_->grabKeyboardFocus();
  editor_->selectAll();
  const auto done = [this](bool keep) {
    const auto typed = editor_->getText();
    // Posted: this comes from the editor itself.
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<SessionKey>(this), keep, typed] {
      if (self == nullptr || self->editor_ == nullptr) return;
      self->editor_.reset();
      self->repaint();
      if (keep && typed.trim() != self->name_) renameSession(self->studio_, typed);
    });
  };
  editor_->onReturnKey = [done] { done(true); };
  editor_->onFocusLost = [done] { done(true); };
  editor_->onEscapeKey = [done] { done(false); };
}

// ---- no session ----

// The one large thing to press.
class Welcome::RecordKey : public Clickable {
public:
  RecordKey() {
    setTitle("Record");
    setHelpText(help::text(help::Key::welcomeRecord));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto b = getLocalBounds().toFloat().reduced(4.0f);
    g.setColour(theme::kBlack.withAlpha(0.7f));
    g.fillEllipse(b.expanded(2.0f));
    const auto ring = b.translated(0.0f, down ? 1.0f : 0.0f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff8d8578), ring.getY(), juce::Colour(0xff2f2a24), ring.getBottom()));
    g.fillEllipse(ring);
    const auto cap = ring.reduced(ring.getWidth() * 0.09f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff3a352e), cap.getY(), juce::Colour(0xff1e1b17), cap.getBottom()));
    g.fillEllipse(cap);
    const auto lens = cap.reduced(cap.getWidth() * 0.27f);
    if (over || down) {
      g.setGradientFill(juce::ColourGradient(theme::kAlert.withAlpha(0.45f), lens.getCentreX(), lens.getCentreY(), theme::kAlert.withAlpha(0.0f),
                                             lens.getCentreX(), cap.getBottom(), true));
      g.fillEllipse(cap);
    }
    const auto red = over ? theme::kAlert.brighter(0.15f) : theme::kAlert;
    g.setGradientFill(juce::ColourGradient(red.brighter(0.25f), lens.getCentreX(), lens.getY() + lens.getHeight() * 0.25f, red.darker(0.55f), lens.getCentreX(),
                                           lens.getBottom() + lens.getHeight() * 0.4f, true));
    g.fillEllipse(lens);
    g.setColour(theme::kBlack.withAlpha(0.6f));
    g.drawEllipse(lens, 1.2f);
  }
};

class Welcome::Row : public Clickable {
public:
  Row(const juce::File& folder) : folder_(folder), when_(whenText(savedAt(folder))) {
    setTitle(folder.getFileName() + ", " + when_);
    setHelpText(help::text(help::Key::welcomeSession));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  const juce::File& folder() const { return folder_; }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    auto b = getLocalBounds();
    if (over) paint::fill(g, b.toFloat(), 4.0f, theme::kHighlight);
    paint::hairlineH(g, 0.0f, static_cast<float>(b.getRight()), static_cast<float>(b.getBottom() - 1), theme::kWhite.withAlpha(0.07f));
    b.reduce(10, 0);
    paint::text(g, when_, b.removeFromRight(118), Fonts::mono(10.0f), theme::kGray, juce::Justification::centredRight);
    paint::text(g, folder_.getFileName(), b.withTrimmedRight(10), Fonts::sans(14.0f, true), over ? theme::kWhite : theme::kTitanium);
  }

private:
  const juce::File folder_;
  const juce::String when_;
};

Welcome::Welcome(Studio& studio) : studio_(studio) {
  setTitle("Sessions");
  addAndMakeVisible(reel_);
  record_ = std::make_unique<RecordKey>();
  record_->onClick = [this] { studio_.toggleRecord(); };
  addAndMakeVisible(*record_);
  auto open = std::make_unique<TinyKey>("Open", "Open session", help::Key::sessionOpen);
  open->onClick = [this] {
    if (onOpen) onOpen();
  };
  open_ = std::move(open);
  addAndMakeVisible(*open_);
  scroller_.setViewedComponent(&rows_, false);
  addAndMakeVisible(scroller_);
  reel_.set(1.0f, 0.35f);
  sync();
}

Welcome::~Welcome() { scroller_.setViewedComponent(nullptr, false); }

void Welcome::sync() {
  const auto now = studio_.recentSessions();
  recent_.clear();
  for (const auto& folder : now) {
    auto row = std::make_unique<Row>(folder);
    // Posted: opening one takes this row away.
    row->onClick = [studio = &studio_, folder, self = juce::Component::SafePointer<Welcome>(this)] {
      juce::MessageManager::callAsync([studio, folder, self] {
        if (self != nullptr) studio->open(folder);
      });
    };
    rows_.addAndMakeVisible(*row);
    recent_.push_back(std::move(row));
  }
  resized();
  repaint();
}

juce::Rectangle<int> Welcome::list() const {
  const int width = std::min(kListWidth, getWidth() * 48 / 100);
  const int height = std::min(getHeight() - 40, kHeading + 4 + juce::jlimit(1, 7, static_cast<int>(recent_.size())) * kRowHeight);
  const int middle = getWidth() < 900 ? getWidth() - width - 24 : getWidth() / 2 + 40;
  return {middle, (getHeight() - height) / 2, width, height};
}

void Welcome::resized() {
  const bool any = !recent_.empty();
  auto right = list();
  // The reel stands left of the middle, or in it with no list to look at.
  const int side = juce::jlimit(90, kReelMost, getHeight() - 60);
  const int gap = 26, key = juce::jlimit(56, 84, side * 2 / 5);
  const int block = side + gap + key;
  const int x = any ? std::max(24, right.getX() - 60 - block - (getWidth() < 900 ? 0 : 20)) : (getWidth() - block - 150) / 2;
  const int y = (getHeight() - side) / 2;
  reel_.setBounds(x, y, side, side);
  record_->setBounds(x + side + gap, y + (side - key) / 2 - 10, key, key);
  auto heading = right.removeFromTop(kHeading);
  const int w = static_cast<TinyKey&>(*open_).bestWidth();
  if (any) open_->setBounds(heading.removeFromRight(w).withSizeKeepingCentre(w, 20));
  else open_->setBounds(record_->getBounds().getCentreX() - w / 2, record_->getBottom() + 34, w, 20);
  scroller_.setVisible(any);
  scroller_.setBounds(right.withTrimmedTop(4));
  rows_.setSize(scroller_.getWidth(), static_cast<int>(recent_.size()) * kRowHeight);
  for (std::size_t i = 0; i < recent_.size(); ++i) recent_[i]->setBounds(0, static_cast<int>(i) * kRowHeight, rows_.getWidth(), kRowHeight);
}

void Welcome::paint(juce::Graphics& g) {
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff1f1c19), 0, juce::Colour(0xff131210), static_cast<float>(getHeight())));
  g.fillAll();
  const auto key = record_->getBounds();
  paint::text(g, "RECORD", {key.getCentreX() - 60, key.getBottom() + 6, 120, 14}, Fonts::panel(10.0f), theme::kTitanium, juce::Justification::centred);
  if (recent_.empty()) return;
  const auto heading = list().withHeight(kHeading);
  paint::panelHeading(g, heading.withTrimmedLeft(10), "Recent");
  paint::hairlineH(g, static_cast<float>(heading.getX()), static_cast<float>(heading.getRight()), static_cast<float>(heading.getBottom() + 3), theme::kWhite.withAlpha(0.14f));
}

}  // namespace t3k::ui::track
