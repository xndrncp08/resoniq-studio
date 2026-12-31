#include "GroupShelf.h"

#include <algorithm>

#include "GearRun.h"
#include "WordKey.h"
#include "core/Equipment.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "core/Tween.h"
#include "views/gallery/GalleryGeometry.h"
#include "widgets/Accessible.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/Clickable.h"
#include "widgets/ContextMenu.h"
#include "widgets/TextField.h"

namespace t3k::ui {

namespace {
constexpr int kPadX = 16, kPadTop = 14;
constexpr int kGearHeight = 92, kLift = 4, kStandBack = 4, kLip = 24, kUnderLedge = 14;
constexpr int kHeight = kLift + kGearHeight + kStandBack + kLip, kStep = kHeight + kUnderLedge;
constexpr int kLiftMs = 120, kTools = 48;
constexpr float kNamePx = 11.0f;
}  // namespace

// One group and its name on the lip.
class GroupShelf::Place : public Clickable, public a11y::ContextMenuTarget {
public:
  Place(GroupShelf& shelf, const Groups::Group& group, bool gone)
      : shelf_(shelf),
        group_(group),
        gone_(gone),
        rename_(Icon::Pencil, ChromeIconButton::Tone::plain, help::Key::groupRename),
        remove_(Icon::Trash2, ChromeIconButton::Tone::plain, help::Key::groupDelete),
        undo_("UNDO", help::Key::groupRestore) {
    if (gone) {
      setTitle(group.name + ", deleted");
      setWantsKeyboardFocus(false);
      undo_.setTitle("Undo deleting " + group.name);
      undo_.onClick = [this] { shelf_.services_.groups.restore(); };
      addAndMakeVisible(undo_);
      return;
    }
    juce::StringArray names;
    for (const auto& item : group.gear) names.add(item.tone.title);
    setTitle(group.name);
    setDescription(names.joinIntoString(", "));
    setHelpText(help::shelfGroup(group.name));
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    setViewportIgnoreDragFlag(true);
    onClick = [this] { if (shelf_.onPick) shelf_.onPick(group_); };
    rename_.setTitle("Rename " + group.name);
    rename_.onClick = [this] { edit(); };
    remove_.setTitle("Delete " + group.name);
    remove_.onClick = [this] { shelf_.services_.groups.remove(group_.id); };
    for (auto* tool : {&rename_, &remove_}) {
      addAndMakeVisible(tool);
      tool->addMouseListener(&hover_, false);
    }
    addMouseListener(&hover_, false);
    showTools();
  }

  void buttonStateChanged() override {
    lift_.animateTo(isDown() ? 0.0f : isOver() ? 1.0f : 0.0f, kLiftMs);
    showTools();
    repaint();
  }
  void focusOfChildComponentChanged(FocusChangeType) override { showTools(); }

  void mouseDown(const juce::MouseEvent& e) override {
    if (e.mods.isPopupMenu()) return openMenu(e.getPosition());
    Clickable::mouseDown(e);
  }
  void mouseDrag(const juce::MouseEvent& e) override {
    if (gone_ || e.mods.isPopupMenu()) return;
    if (!carried_ && (!e.mods.isLeftButtonDown() || e.getDistanceFromDragStart() < gallery::kDragDistance)) return Clickable::mouseDrag(e);
    if (!carried_) {
      setState(buttonNormal);  // no longer a click
      carried_ = true;
      repaint();
    }
    if (shelf_.onCarry) shelf_.onCarry(group_, e);
  }
  void mouseUp(const juce::MouseEvent& e) override {
    if (e.mods.isPopupMenu()) return;
    if (!carried_) return Clickable::mouseUp(e);
    carried_ = false;
    repaint();
    if (shelf_.onLetGo) shelf_.onLetGo(group_);
  }
  void keyboardContextMenu() override { openMenu(getLocalBounds().getCentre()); }
  bool keyPressed(const juce::KeyPress& key) override {
    if (gone_ || (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey)) return Clickable::keyPressed(key);
    shelf_.services_.groups.remove(group_.id);
    return true;
  }
  juce::String spokenKeys() const override { return "Delete takes it off the shelf."; }

  void resized() override {
    auto lip = getLocalBounds().removeFromBottom(kLip);
    auto tools = lip.removeFromRight(kTools + 8).withTrimmedRight(8);
    remove_.setBounds(tools.removeFromRight(20).withSizeKeepingCentre(20, 20));
    rename_.setBounds(tools.removeFromRight(24).withSizeKeepingCentre(20, 20));
    undo_.setBounds(getLocalBounds().withTrimmedBottom(kLip).withSizeKeepingCentre(undo_.widthFor() + 8, 26));
    if (name_ != nullptr) name_->setBounds(nameArea());
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const auto lit = over || hasKeyboardFocus(true);
    if (name_ == nullptr)
      paint::text(g, gone_ ? "Deleted " + group_.name : group_.name, nameArea().withTrimmedTop(2), Fonts::sans(kNamePx, /*bold=*/true),
                  gone_ ? theme::kGray : lit && !carried_ ? theme::kWhite : theme::kMuted, juce::Justification::centred);
    if (carried_ || gone_) return;
    const auto box = juce::Rectangle<int>(kPadX, kLift, getWidth() - 2 * kPadX, kGearHeight).toFloat();
    if (group_.gear.empty()) {  // saved elsewhere: what is in it is not known
      const auto ring = box.withSizeKeepingCentre(34, 34);
      const float y = ring.getCentreY();
      gallery::drawCable(g, gallery::cablePath({ring.getX() - 40, y}, {ring.getRight() + 40, y}, y, true), {});
      return gallery::drawSocket(g, ring, over);
    }
    const auto shadow = juce::Rectangle<float>(box.getWidth() * 0.8f, 9.0f).withCentre({box.getCentreX(), box.getBottom() - 1.0f});
    g.setGradientFill(juce::ColourGradient(theme::kBlack.withAlpha(0.75f), shadow.getCentre(), theme::kBlack.withAlpha(0.0f),
                                           {shadow.getRight(), shadow.getCentreY()}, true));
    g.fillRect(shadow);
    gear_run::draw(g, group_.gear, box.translated(0, -kLift * lift_.value()), over);
  }

private:
  struct Hover : juce::MouseListener {
    explicit Hover(Place& p) : place(p) {}
    void mouseEnter(const juce::MouseEvent&) override { place.showTools(); }
    void mouseExit(const juce::MouseEvent&) override { place.showTools(); }
    Place& place;
  };

  juce::Rectangle<int> nameArea() const { return getLocalBounds().removeFromBottom(kLip).reduced(kTools + 8, 0); }

  void showTools() {
    const bool shown = !gone_ && name_ == nullptr && (isOver() || rename_.isOver() || remove_.isOver() || hasKeyboardFocus(true) || shelf_.services_.pointer.coarse());
    for (auto* tool : {&rename_, &remove_}) tool->setAlpha(shown ? 1.0f : 0.0f);
  }

  void openMenu(juce::Point<int> at) {
    if (gone_) return;
    menu_ = std::make_unique<ContextMenu>(std::vector<ContextMenu::Item>{
        {"Rename", Icon::Pencil, help::Key::groupRename, [this] { edit(); }},
        {"Delete", Icon::Trash2, help::Key::groupDelete, [this] { shelf_.services_.groups.remove(group_.id); }},
    });
    menu_->openAtPoint(*this, at);
  }

  // The name in a field on the lip; Return or a click elsewhere keeps it.
  void edit() {
    if (name_ != nullptr) return;
    name_ = std::make_unique<TextField>();
    name_->setAccessibleLabel("Group name");
    name_->setFontSize(12.0f);
    name_->setCornerRadius(theme::kKeyCorner);
    name_->setPadding(2, 6, 6);
    name_->setBackground(juce::Colour(0xff0a0908));
    name_->setBorder(theme::kBorder);
    name_->setJustification(juce::Justification::centred);
    name_->setText(group_.name);
    name_->onEnter = [this] { finish(true); };
    name_->onBlur = [this] { finish(true); };
    name_->onEscape = [this] { finish(false); };
    addAndMakeVisible(*name_);
    resized();
    showTools();
    repaint();
    name_->focus();
  }
  void finish(bool keep) {  // from the field's own callback, so it goes later
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Place>(this), keep] {
      if (safe == nullptr || safe->name_ == nullptr) return;
      const auto name = safe->name_->text().trim();
      safe->name_.reset();
      safe->showTools();
      safe->repaint();
      if (keep && name.isNotEmpty() && name != safe->group_.name && !safe->shelf_.services_.groups.rename(safe->group_.id, name))
        safe->shelf_.services_.toast.show("Could not rename " + safe->group_.name);
    });
  }

  GroupShelf& shelf_;
  const Groups::Group group_;
  const bool gone_;
  bool carried_ = false;
  ChromeIconButton rename_, remove_;
  WordKey undo_;
  std::unique_ptr<TextField> name_;
  std::unique_ptr<ContextMenu> menu_;
  Hover hover_{*this};
  Tween lift_{*this, [this](float) { repaint(); }};
};

// The wall the ledges are on.
class GroupShelf::Wall : public juce::Component {
public:
  explicit Wall(GroupShelf& shelf) : shelf_(shelf) { setOpaque(true); }

  void fill() {
    places_.clear();
    const auto& groups = shelf_.services_.groups;
    for (const auto& group : groups.all()) addAndMakeVisible(*places_.emplace_back(std::make_unique<Place>(shelf_, group, group.id == groups.leaving())));
  }

  void arrange(int width, int least) {
    int y = kPadTop;
    for (auto& place : places_) {
      place->setBounds(0, y, width, kHeight);
      y += kStep;
    }
    setSize(width, std::max(least, y));
    repaint();
  }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    g.fillAll(theme::kBlack);
    equipment::tile(g, "wall", box, 288.0f);
    g.fillAll(theme::kBlack.withAlpha(0.52f));
    constexpr float kTall = kLip / gallery::kLipShare;
    for (const auto& place : places_) {
      const auto board = juce::Rectangle<float>(0, static_cast<float>(place->getBottom()) - kTall, box.getWidth(), kTall);
      const auto under = board.withY(board.getBottom()).withHeight(kUnderLedge);
      g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack.withAlpha(0.6f), under.getY(), theme::kBlack.withAlpha(0.0f), under.getBottom()));
      g.fillRect(under);
      equipment::tile(g, "ledge", board, kTall);
    }
    if (!places_.empty()) return;
    auto area = getLocalBounds().withTrimmedTop(juce::jmin(150, getHeight() / 4)).reduced(kPadX + 8, 0);
    paint::text(g, "No groups yet", area.removeFromTop(26), Fonts::panel(14.0f), theme::kWhite, juce::Justification::centred);
    juce::AttributedString how;
    how.setJustification(juce::Justification::centredTop);
    how.append("Shift-click two blocks on the bench to mark the run between them, then save it.", Fonts::sans(13.0f), theme::kGray);
    how.draw(g, area.withTrimmedTop(8).withHeight(90).toFloat());
  }

private:
  GroupShelf& shelf_;
  std::vector<std::unique_ptr<Place>> places_;
};

GroupShelf::GroupShelf(Services& services) : AccessibleGroup("Groups"), services_(services), wall_(std::make_unique<Wall>(*this)) {
  scroller_.setViewedComponent(wall_.get(), false);
  scroller_.setFocusMargin(kPadTop);
  addAndMakeVisible(scroller_);
  services_.groups.refresh();
  services_.groups.addListener(this);
  wall_->fill();
}

GroupShelf::~GroupShelf() { services_.groups.removeListener(this); }

void GroupShelf::handleAsyncUpdate() {
  const bool keyboard = hasKeyboardFocus(true);
  wall_->fill();
  resized();
  if (keyboard) a11y::focusFirst(*this);
}

void GroupShelf::resized() {
  scroller_.setBounds(getLocalBounds());
  wall_->arrange(getWidth(), getHeight());
}

void GroupShelf::paintOverChildren(juce::Graphics& g) {
  const int y = scroller_.getViewPositionY();
  paint::scrollFades(g, getLocalBounds().toFloat(), 20.0f, y > 0, y + scroller_.getViewHeight() < wall_->getHeight(), theme::kBlack);
}

}  // namespace t3k::ui
