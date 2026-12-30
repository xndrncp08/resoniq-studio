// The Track view: where an idea is recorded dry and through the rig at once,
// arranged, and played again through other rigs.
#include "Bridge.h"
#include "Deck.h"
#include "Ruler.h"
#include "Sessions.h"
#include "core/Paint.h"
#include "views/Page.h"

namespace t3k::ui {

namespace track {

namespace {

constexpr int kNarrowPage = 860;   // the track modules give up width
constexpr int kLeastForBridge = 400;

class TrackView : public Page, private Desk::Listener {
public:
  explicit TrackView(Services& services)
      : desk_(services), bridge_(desk_), session_(services.studio), ruler_(desk_), deck_(desk_), head_(desk_), welcome_(services.studio) {
    setTitle("Track");
    setOpaque(true);
    for (auto* c : std::initializer_list<juce::Component*>{&bridge_, &deck_, &ruler_, &session_, &head_, &welcome_}) addChildComponent(c);
    session_.onClick = [this] { openSessionMenu(); };
    desk_.addListener(this);
    sessionShown();
  }
  ~TrackView() override { desk_.removeListener(this); }

  DragScroller* scroller() override { return isOpen() ? &deck_.scroller() : nullptr; }
  bool pageKey(const juce::KeyPress& key) override { return isOpen() && deck_.clipKey(key); }
  // From a control in here that did not take the key itself.
  bool keyPressed(const juce::KeyPress& key) override { return pageKey(key); }

  void paint(juce::Graphics& g) override { g.fillAll(theme::kPanelBg); }

  void resized() override {
    if (getWidth() <= 0) return;
    auto area = getLocalBounds();
    welcome_.setBounds(area);
    const bool narrow = getWidth() < kNarrowPage;
    deck_.setHeadWidth(narrow ? TrackHead::kNarrow : TrackHead::kWide);
    const int lanes = deck_.lanesX();
    desk_.timeline.setWidth(getWidth() - lanes);
    bridge_.setVisible(isOpen() && getHeight() >= kLeastForBridge);
    if (bridge_.isVisible()) bridge_.setBounds(area.removeFromTop(Bridge::kHeight));
    const auto top = area.removeFromTop(Ruler::kHeight);
    session_.setBounds(top.withWidth(lanes));
    ruler_.setBounds(top.withTrimmedLeft(lanes));
    deck_.setBounds(area);
    head_.setBounds(0, top.getY(), PlayHead::kGlow + PlayHead::kRight, top.getHeight() + area.getHeight());
    head_.place(lanes);
  }

private:
  bool isOpen() const { return desk_.data() != nullptr; }

  void sessionShown() override {
    const bool open = isOpen();
    if (open != session_.isVisible() || open == welcome_.isVisible()) {
      welcome_.setVisible(!open);
      if (!open) welcome_.sync();
      for (auto* c : std::initializer_list<juce::Component*>{&deck_, &ruler_, &session_}) c->setVisible(open);
      resized();
    }
    session_.sync();
    head_.place(deck_.lanesX());
    head_.repaint();
  }
  void timelineMoved() override { head_.place(deck_.lanesX()); }
  void transportMoved() override {
    // The page turns under a play head that has run off it, unless something
    // is being held.
    if (desk_.studio.isPlaying() && !desk_.isDragging() && !isMouseButtonDown(true) && desk_.timeline.x(static_cast<double>(desk_.studio.position())) >= desk_.timeline.width())
      desk_.moveTimeline([this](Timeline& t) { t.follow(desk_.studio.position()); });
    head_.place(deck_.lanesX());
  }

  void openSessionMenu() {}

  Desk desk_;
  Bridge bridge_;
  SessionKey session_;
  Ruler ruler_;
  Deck deck_;
  PlayHead head_;
  Welcome welcome_;
};

}  // namespace

std::unique_ptr<Page> make(Services& services) { return std::make_unique<TrackView>(services); }

}  // namespace track

std::unique_ptr<Page> makeTrackView(Services& services) { return track::make(services); }

}  // namespace t3k::ui
