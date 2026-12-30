// What the four bays of the practice tray share: a bay itself, which stands
// open or folded to its one essential control, the keys on it, and the pop-up
// grid of keys its choices are made from.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/KnobScale.h"
#include "core/Paint.h"
#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/Clickable.h"
#include "widgets/Knob.h"
#include "widgets/Popover.h"

namespace t3k::ui::practice {

inline constexpr int kHeadingY = 9, kHeadingHeight = 14;
inline constexpr int kPad = 14;                // each side of a bay's controls
inline constexpr int kTop = 32, kBottom = 12;  // around them
inline constexpr int kFolded = 96;             // a folded bay's width
inline constexpr int kKeyHeight = 26, kGap = 4;

// Loudness as every knob of the tray has it: gain 0..2 on a taper that gives
// the quiet end its room, read out in dB.
inline float gainAt(float travel) { return 2.0f * travel * travel; }
inline float travelOf(float gain) { return std::sqrt(juce::jlimit(0.0f, 1.0f, gain / 2.0f)); }
const KnobScale& loudness();
std::unique_ptr<Knob> knob(const char* label, help::Key, const KnobScale&, float defaultTravel,
                           Knob::Variant = Knob::Variant::full);

juce::String clockTime(double seconds);  // "1:04"

// A key of the tray. What is on it is drawn, so that it stays sharp and in the
// middle at every zoom.
class Key : public Clickable {
public:
  using Face = std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)>;

  Key(const juce::String& name, help::Key hint, Face face);
  void setLit(bool lit);  // makes it a toggle
  void setFace(Face face);
  void paintButton(juce::Graphics&, bool over, bool down) override;
  // Its right click, and the keyboard's context-menu key.
  std::function<void()> onMenu;
  void mouseDown(const juce::MouseEvent&) override;

  static Face icon(Icon, float size = 14.0f);
  static Face words(const juce::String&);
  // Three- to five-letter labels set as the console's lettering.
  static Face lettering(const juce::String&);
  // The glyph alone, and its word beside it once the key has the room.
  static Face labelled(Face glyph, const juce::String& word, const juce::String& longest);

private:
  Face face_;
};

// Small keys in columns, for a choice too large for the panel itself. Scrolls
// past `rowsShown`.
class KeyGrid : public Popover {
public:
  struct Item {
    juce::String label, detail;
    help::Key help;
    std::function<void()> choose;
    bool lit = false, marked = false, enabled = true;
  };
  // The last `actions` items stand apart, under the others.
  KeyGrid(std::vector<Item> items, int columns, int cellWidth, int rowsShown, std::vector<Item> actions = {});
  ~KeyGrid() override;
  void paint(juce::Graphics&) override;
  void resized() override;

private:
  class Cell;
  static constexpr int kInset = 6, kCell = 28, kActionColumns = 3;
  int actionRows() const { return (static_cast<int>(actions_.size()) + kActionColumns - 1) / kActionColumns; }
  std::vector<std::unique_ptr<Cell>> cells_, actions_;
  std::unique_ptr<juce::Component> content_;
  std::unique_ptr<juce::Viewport> scroller_;
  int columns_, cellWidth_, rowsShown_;
};

class Bay : public a11y::AccessibleGroup {
public:
  // least: open. share: of the room left over, up to `most`.
  struct Room {
    int least;
    float share;
    int most = 1 << 20;
  };

  Bay(Services&, const juce::String& name);
  ~Bay() override;

  virtual Room room() const = 0;
  // Told when room() is another one now.
  std::function<void()> onRoomChange;
  // Folded, its panel is pressed to open it.
  std::function<void()> onOpen;

  bool isFolded() const { return folded_; }
  void setFolded(bool);

  void paint(juce::Graphics&) override;
  void resized() final;

protected:
  // Where the controls go: everything under the heading, inside the margins.
  virtual void layOut(juce::Rectangle<int> area) = 0;
  // Folded: only what keep()s showing, centred in the narrow column.
  virtual void layOutFolded(juce::Rectangle<int> area) = 0;
  // Shows `kept` and nothing else, or everything.
  void showOnly(std::initializer_list<juce::Component*> kept);
  void showAll();

  Services& services_;
  Practice& practice_;

private:
  class Opener;
  juce::String name_;
  bool folded_ = false;
  std::unique_ptr<Opener> opener_;
};

std::unique_ptr<Bay> makeMetronomeBay(Services&);
std::unique_ptr<Bay> makeDrumsBay(Services&);
std::unique_ptr<Bay> makeLooperBay(Services&);
std::unique_ptr<Bay> makeBackingBay(Services&);

}  // namespace t3k::ui::practice
