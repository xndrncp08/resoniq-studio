// What the Lab's instruments are made of: a glass to look into on the left,
// let into the panel with its scales engraved round it, and a column of
// controls on the right, set off by the console's slanted seam.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "core/Help.h"
#include "core/Theme.h"
#include "services/Services.h"
#include "widgets/Clickable.h"
#include "widgets/DragScroller.h"

namespace t3k::ui::lab {

// A key of the column or the header: lettering, a glyph, or both. Lit while
// what it stands for is on.
class Key : public Clickable {
public:
  enum class Glyph { none, play, stop, capture, clear, menu };
  static constexpr int kHeight = 26;

  Key(const juce::String& label, help::Key hint, Glyph glyph = Glyph::none);

  void setLabel(const juce::String& label);
  void setGlyph(Glyph glyph);
  void setLit(bool lit);
  bool isLit() const { return getToggleState(); }
  // Recording: the glyph glows, the cap stays dark.
  void setHot(bool hot);
  int idealWidth() const;

  void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
  juce::String label_;
  Glyph glyph_;
  bool hot_ = false;
};

// The one main action of an instrument: an ivory cap.
class MainKey : public Clickable {
public:
  static constexpr int kHeight = 32;
  MainKey(const juce::String& label, help::Key hint);
  void setLabel(const juce::String& label);
  // How far the work it started has got, 0 to 1; empty when none is under way.
  void setProgress(std::optional<float> progress);
  void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
  juce::String label_;
  std::optional<float> progress_;
};

// A mark on one of the glass's scales, 0 to 1 along it.
struct Mark {
  float at = 0;
  juce::String text;   // empty: a line only
  bool strong = false;
};

// 20 Hz to 20 kHz, evenly by octave.
struct FrequencyScale {
  static float at(double hz);
  static double hz(float at);
  static std::vector<Mark> marks();
  static juce::String text(double hz);  // "820 Hz", "3.2 kHz"
};

// The glass. The bezel and the lines behind the picture are drawn once; only
// the picture is drawn again when something moves.
class Glass : public juce::Component {
public:
  Glass();

  // `across` runs along the foot, `up` along the left side, from the bottom.
  // With no lettering on a side its bezel is thin.
  void setScales(std::vector<Mark> across, std::vector<Mark> up);
  // Where the picture is.
  juce::Rectangle<int> glass() const { return glass_; }
  void repaintPicture() { picture_.repaint(); }

  void resized() override;

protected:
  virtual void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) = 0;
  // Also drawn once, over the lines: anything that does not move.
  virtual void paintGround(juce::Graphics&, juce::Rectangle<float>) {}
  void repaintGround() { ground_.repaint(); }
  virtual void placed() {}  // the glass has a new size

private:
  struct Ground : juce::Component {
    explicit Ground(Glass& o) : owner(o) { setInterceptsMouseClicks(false, false); setBufferedToImage(true); }
    void paint(juce::Graphics& g) override;
    Glass& owner;
  };
  struct Picture : juce::Component {
    explicit Picture(Glass& o) : owner(o) { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics& g) override;
    Glass& owner;
  };
  Ground ground_{*this};
  Picture picture_{*this};
  std::vector<Mark> across_, up_;
  juce::Rectangle<int> glass_;
};

// The well a glass sits in, for smaller ones too.
void paintGlass(juce::Graphics& g, juce::Rectangle<float> box);
// A bright line on the glass, with the light it throws.
void trace(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width = 1.4f, float glow = 0.16f);
// Words in the middle of a glass with nothing on it.
void atRest(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& what, const juce::String& how);
// Which line is which: a short stroke and its name each, in the top right corner.
struct Legend {
  juce::Colour colour;
  juce::String name;
  bool dashed = false;
};
void legends(juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Legend>& names);

// One reading on its own ruled scale: name, pointer, figure. Heights are
// Reading::kHeight each.
struct Reading {
  static constexpr int kHeight = 34;
  juce::String name;
  std::optional<float> value;
  float low = 0, high = 1;
  juce::String figure;               // shown when there is a value
  std::optional<float> hold, frozen;  // a tick, and an ivory one
  bool alert = false;
  bool still = false;                 // measured once, not moving: an ivory pointer
};
void paintReading(juce::Graphics& g, juce::Rectangle<int> row, const Reading& r);

// The lamp in front of something that can be on.
void paintLamp(juce::Graphics& g, juce::Rectangle<int> box, bool on);

// One line of a list to choose from: its lamp, its name, a figure at the end.
class LampRow : public Clickable {
public:
  static constexpr int kHeight = 27;
  LampRow(const juce::String& name, const juce::String& figure, help::Key hint);
  void setLit(bool lit);
  void setName(const juce::String& name) override;
  void setFigure(const juce::String& figure);
  void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
  juce::String name_, figure_;
};

// A big square cap on the glass, to press while listening.
class Cap : public Clickable {
public:
  Cap(const juce::String& face, const juce::String& name, help::Key hint);
  // Down and lit while it is the one that is heard; it glows while it sounds.
  void setHeard(bool heard, bool sounding);
  void setFace(const juce::String& face);
  void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
  juce::String face_;
  bool sounding_ = false;
};

// A part of the column under its engraved name.
class Module : public juce::Component {
public:
  static constexpr int kHead = 32, kFoot = 14;
  explicit Module(const juce::String& name) : name_(name) {}

  virtual int bodyHeight(int width) = 0;
  // Takes the room the others leave.
  virtual bool grows() const { return false; }
  juce::Rectangle<int> body() const { return getLocalBounds().withTrimmedTop(kHead).withTrimmedBottom(kFoot); }
  juce::Rectangle<int> head() const { return getLocalBounds().withHeight(kHead); }
  // A word at the end of the heading.
  void setNote(const juce::String& note);
  // Its height changed.
  std::function<void()> onHeight;

  void paint(juce::Graphics& g) override;

protected:
  void heightChanged() { if (onHeight) onHeight(); }

private:
  juce::String name_, note_;
};

// An instrument: its glass, its column, and what goes in the header with it.
class Bench : public juce::Component {
public:
  explicit Bench(Services& services);
  ~Bench() override;

  // The least height all of it is legible at; the page scrolls below that.
  static constexpr int kLeastHeight = 190;
  virtual juce::Component* accessory() { return nullptr; }
  DragScroller* scroller() { return &scroller_; }

  void paint(juce::Graphics& g) override;
  void resized() override;

protected:
  void setGlass(juce::Component& glass);
  void addModule(Module& module);
  void showModule(Module& module, bool visible);
  // Stays in place under the scrolling column.
  void setFooter(juce::Component& footer, int height);
  void layOutColumn();
  virtual int columnWidth(int width) const;

  Services& services_;

private:
  struct Column : juce::Component {
    void paint(juce::Graphics& g) override;
    std::vector<Module*> modules;
  };
  juce::Component* glass_ = nullptr;
  juce::Component* footer_ = nullptr;
  int footerHeight_ = 0, seam_ = 0;
  Column column_;
  DragScroller scroller_{DragScroller::Axis::vertical};
};

// Opens a menu under `at` and keeps it while it is open.
class MenuHolder {
public:
  ~MenuHolder();
  struct Item {
    juce::String label;
    std::function<void()> onSelect;
    bool disabled = false;
  };
  void open(juce::Component& at, const std::vector<Item>& items, help::Key hint);

private:
  std::unique_ptr<juce::Component> menu_;
};

}  // namespace t3k::ui::lab
