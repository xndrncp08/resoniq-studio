#include "Bench.h"

#include "core/EqMath.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "widgets/ContextMenu.h"

namespace t3k::ui::lab {

namespace {
constexpr float kSlant = 7.0f;   // the console's cut
constexpr int kLetteredLeft = 34, kLetteredFoot = 21, kThin = 9;
constexpr int kColumnPad = 16;

juce::Path triangle(juce::Rectangle<float> b) {
  juce::Path p;
  p.addTriangle(b.getTopLeft(), b.getBottomLeft(), {b.getRight(), b.getCentreY()});
  return p;
}

// Two lines, one dark and one light: a groove in the panel.
void groove(juce::Graphics& g, juce::Line<float> cut, juce::Point<float> lip) {
  g.setColour(theme::kBlack.withAlpha(0.75f));
  g.drawLine(cut, 1.5f);
  g.setColour(theme::kWhite.withAlpha(0.09f));
  g.drawLine({cut.getStart() + lip, cut.getEnd() + lip}, 1.0f);
}
}  // namespace

// --- Keys --------------------------------------------------------------------

Key::Key(const juce::String& label, help::Key hint, Glyph glyph) : Clickable(label), label_(label), glyph_(glyph) {
  setHelpText(help::text(hint));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setSize(idealWidth(), kHeight);
}

void Key::setLabel(const juce::String& label) {
  if (label == label_) return;
  label_ = label;
  setButtonText(label);
  repaint();
}

void Key::setGlyph(Glyph glyph) {
  if (glyph == glyph_) return;
  glyph_ = glyph;
  repaint();
}

void Key::setLit(bool lit) {
  if (lit == getToggleState()) return;
  setToggleState(lit, juce::dontSendNotification);
  repaint();
}

void Key::setHot(bool hot) {
  if (hot == hot_) return;
  hot_ = hot;
  repaint();
}

int Key::idealWidth() const {
  const int words = label_.isEmpty() ? 0 : juce::roundToInt(Fonts::width(Fonts::sans(12.0f), label_));
  return words + 20 + (glyph_ == Glyph::none ? 0 : words > 0 ? 17 : 10);
}

void Key::paintButton(juce::Graphics& g, bool over, bool down) {
  const float dim = isEnabled() ? 1.0f : theme::kDisabledOpacity;
  const bool lit = getToggleState();
  paint::key(g, getLocalBounds().toFloat(), {over && isEnabled(), down && isEnabled(), lit && isEnabled()});
  const auto ink = (lit ? theme::kAmber : over && isEnabled() ? theme::kWhite : theme::kTitanium).withMultipliedAlpha(dim);
  auto area = getLocalBounds().toFloat().translated(0.0f, down ? 0.5f : -0.5f);
  const bool bare = glyph_ != Glyph::none && getWidth() < idealWidth() - 8;  // no room for the word
  const float words = label_.isEmpty() || bare ? 0.0f : Fonts::width(Fonts::sans(12.0f), label_);
  const float glyph = glyph_ == Glyph::none ? 0.0f : 10.0f, gap = glyph > 0 && words > 0 ? 7.0f : 0.0f;
  float x = std::max(4.0f, area.getCentreX() - (words + glyph + gap) / 2);
  const auto drawGlyph = [&](juce::Rectangle<float> box) {
    g.setColour(ink);
    switch (glyph_) {
      case Glyph::none: break;
      case Glyph::play: g.fillPath(triangle(box.withTrimmedLeft(1.0f))); break;
      case Glyph::stop: g.fillRoundedRectangle(box.reduced(1.0f), 1.0f); break;
      case Glyph::capture:
        if (hot_) {
          g.setColour(theme::kAlert.withAlpha(0.25f));
          g.fillEllipse(box.expanded(3.0f));
        }
        g.setColour(theme::kAlert.withAlpha((hot_ ? 1.0f : over ? 0.95f : 0.7f) * dim));
        g.fillEllipse(box);
        break;
      case Glyph::clear: {
        const auto b = box.reduced(1.5f);
        g.drawLine({b.getTopLeft(), b.getBottomRight()}, 1.4f);
        g.drawLine({b.getBottomLeft(), b.getTopRight()}, 1.4f);
        break;
      }
      case Glyph::menu: {
        juce::Path arrow;
        arrow.startNewSubPath(box.getCentreX() - 3.5f, box.getCentreY() - 1.5f);
        arrow.lineTo(box.getCentreX(), box.getCentreY() + 2.0f);
        arrow.lineTo(box.getCentreX() + 3.5f, box.getCentreY() - 1.5f);
        g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        break;
      }
    }
  };
  const auto place = [&](float at) { return juce::Rectangle<float>(at, area.getCentreY() - 5.0f, 10.0f, 10.0f); };
  // A menu's arrow follows its words; the others lead.
  if (glyph > 0 && glyph_ != Glyph::menu) {
    drawGlyph(place(x));
    x += glyph + gap;
  }
  if (words > 0) {
    const float room = area.getRight() - x - (glyph_ == Glyph::menu ? glyph + gap + 6.0f : 4.0f);
    g.setColour(ink);
    g.setFont(Fonts::sans(12.0f));
    g.drawText(label_, juce::Rectangle<float>(x, area.getY(), std::min(words + 1, room), area.getHeight()), juce::Justification::centredLeft, true);
    x += std::min(words, room) + gap;
  }
  if (glyph_ == Glyph::menu) drawGlyph(place(x));
}

MainKey::MainKey(const juce::String& label, help::Key hint) : Clickable(label), label_(label) {
  setHelpText(help::text(hint));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setSize(120, kHeight);
}

void MainKey::setLabel(const juce::String& label) {
  if (label == label_) return;
  label_ = label;
  setButtonText(label);
  repaint();
}

void MainKey::setProgress(std::optional<float> progress) {
  if (progress == progress_) return;
  progress_ = progress;
  repaint();
}

void MainKey::paintButton(juce::Graphics& g, bool over, bool down) {
  const auto box = getLocalBounds().toFloat();
  if (progress_) {  // a well that fills while it works; a press stops it
    paint::well(g, box);
    juce::Graphics::ScopedSaveState clip(g);
    juce::Path shape;
    shape.addRoundedRectangle(box.reduced(1.5f), theme::kKeyCorner - 1.5f);
    g.reduceClipRegion(shape);
    g.setColour(theme::kAmber.withAlpha(0.28f));
    g.fillRect(box.withWidth(box.getWidth() * juce::jlimit(0.0f, 1.0f, *progress_)));
    paint::text(g, label_, getLocalBounds(), Fonts::sans(13.0f), over ? theme::kWhite : theme::kTitanium, juce::Justification::centred);
    return;
  }
  if (!isEnabled()) {
    paint::key(g, box, {});
    paint::text(g, label_, getLocalBounds(), Fonts::sans(13.0f), theme::kGray, juce::Justification::centred);
    return;
  }
  g.setColour(theme::kBlack.withAlpha(0.6f));
  g.fillRoundedRectangle(box, theme::kKeyCorner + 0.5f);
  const auto cap = box.reduced(0.5f).withTrimmedBottom(1.0f).translated(0, down ? 1.0f : 0.0f);
  const auto tone = theme::kWhite.withMultipliedBrightness(down ? 0.86f : over ? 1.0f : 0.95f);
  g.setGradientFill(juce::ColourGradient::vertical(tone, cap.getY(), tone.withMultipliedBrightness(0.90f), cap.getBottom()));
  g.fillRoundedRectangle(cap, theme::kKeyCorner);
  paint::text(g, label_, getLocalBounds().translated(0, down ? 1 : 0), Fonts::sans(13.0f), theme::kBlack, juce::Justification::centred);
}

// --- Scales ------------------------------------------------------------------

float FrequencyScale::at(double hz) { return static_cast<float>(eq::freqToNorm(hz)); }
double FrequencyScale::hz(float at) { return eq::normToFreq(at); }

std::vector<Mark> FrequencyScale::marks() {
  std::vector<Mark> marks;
  for (const int decade : {10, 100, 1000, 10000})
    for (int n = 1; n < 10; ++n) {
      const int f = decade * n;
      if (f < 20 || f > 20000) continue;
      const bool named = n == 1 || n == 2 || n == 5;
      marks.push_back({at(f), named ? (f >= 1000 ? juce::String(f / 1000) + "k" : juce::String(f)) : juce::String(), n == 1});
    }
  return marks;
}

juce::String FrequencyScale::text(double hz) {
  if (hz < 1000.0) return juce::String(juce::roundToInt(hz)) + " Hz";
  return juce::String(hz / 1000.0, hz < 10000.0 ? 1 : 0) + " kHz";
}

// --- The glass ---------------------------------------------------------------

void paintGlass(juce::Graphics& g, juce::Rectangle<float> box) {
  // The lip of the opening catches the light at its foot, the glass lies in shade.
  g.setColour(theme::kWhite.withAlpha(0.10f));
  g.fillRoundedRectangle(box.translated(0.0f, 1.0f), 6.0f);
  g.setColour(juce::Colour(0xff050504));
  g.fillRoundedRectangle(box, 6.0f);
  const auto glass = box.reduced(1.0f);
  juce::ColourGradient warm(juce::Colour(0xff14110d), glass.getCentreX(), glass.getCentreY(), juce::Colour(0xff0a0908),
                            glass.getX() - glass.getWidth() * 0.12f, glass.getCentreY(), true);
  g.setGradientFill(warm);
  g.fillRoundedRectangle(glass, 5.0f);
  juce::Graphics::ScopedSaveState clip(g);
  juce::Path shape;
  shape.addRoundedRectangle(glass, 5.0f);
  g.reduceClipRegion(shape);
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.55f), glass.getY(), juce::Colours::transparentBlack, glass.getY() + 14.0f));
  g.fillRect(glass.withHeight(14.0f));
}

void trace(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float glow) {
  if (glow > 0.0f) {
    g.setColour(colour.withMultipliedAlpha(glow));
    g.strokePath(path, juce::PathStrokeType(width + 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  }
  g.setColour(colour);
  g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void atRest(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& what, const juce::String& how) {
  const auto middle = area.toNearestInt().withSizeKeepingCentre(static_cast<int>(area.getWidth()) - 24, 48);
  paint::text(g, what, middle.withHeight(24), Fonts::sans(17.0f), theme::kWhite, juce::Justification::centred);
  paint::text(g, how, middle.withTrimmedTop(26), Fonts::sans(12.5f), theme::kMuted, juce::Justification::centred);
}

void legends(juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Legend>& names) {
  const auto font = Fonts::panel(8.5f);
  // From the right: a guitar has little up there for the names to cover.
  float x = area.getRight() - 12.0f;
  const float y = area.getY() + 15.0f;
  for (auto it = names.rbegin(); it != names.rend(); ++it) {
    const auto text = it->name.toUpperCase();
    const float width = Fonts::width(font, text);
    x -= width;
    paint::text(g, text, juce::Rectangle<float>(x, y - 7.0f, width + 2.0f, 14.0f).toNearestInt(), font, theme::kMuted);
    x -= 19.0f;
    g.setColour(it->colour);
    if (it->dashed)
      for (int i = 0; i < 3; ++i) g.fillRect(juce::Rectangle<float>(x + static_cast<float>(i) * 5.0f, y - 0.75f, 3.0f, 1.5f));
    else
      g.fillRoundedRectangle(x, y - 1.0f, 13.0f, 2.0f, 1.0f);
    x -= 16.0f;
  }
}

Glass::Glass() {
  addAndMakeVisible(ground_);
  addAndMakeVisible(picture_);
}

void Glass::setScales(std::vector<Mark> across, std::vector<Mark> up) {
  across_ = std::move(across);
  up_ = std::move(up);
  resized();
  ground_.repaint();
}

void Glass::resized() {
  const auto lettered = [](const std::vector<Mark>& marks) {
    return std::any_of(marks.begin(), marks.end(), [](const Mark& m) { return m.text.isNotEmpty(); });
  };
  ground_.setBounds(getLocalBounds());
  glass_ = getLocalBounds().withTrimmedLeft(lettered(up_) ? kLetteredLeft : kThin).withTrimmedRight(kThin).withTrimmedTop(kThin)
               .withTrimmedBottom(lettered(across_) ? kLetteredFoot : kThin);
  picture_.setBounds(glass_.reduced(1));
  placed();
}

void Glass::Picture::paint(juce::Graphics& g) { owner.paintPicture(g, getLocalBounds().toFloat()); }

void Glass::Ground::paint(juce::Graphics& g) {
  const auto glass = owner.glass_.toFloat();
  if (glass.isEmpty()) return;
  paintGlass(g, glass);
  const auto area = glass.reduced(1.0f);
  const auto font = Fonts::mono(8.5f);
  const auto line = [&](juce::Rectangle<float> r, bool strong) {
    g.setColour(theme::kWhite.withAlpha(strong ? 0.10f : 0.045f));
    g.fillRect(r);
  };
  const auto tick = [&](juce::Rectangle<float> r, bool strong) {
    g.setColour(theme::kTitanium.withAlpha(strong ? 0.75f : 0.40f));
    g.fillRect(r);
  };
  // The scale is engraved in the panel round the glass. Where the lettering
  // would run together, the tens keep theirs.
  std::vector<juce::Range<float>> taken;
  const auto letter = [&](const Mark& m, bool strongOnes) {
    if (m.text.isEmpty() || m.strong != strongOnes) return;
    const float x = area.getX() + m.at * area.getWidth(), w = Fonts::width(font, m.text);
    const float from = juce::jlimit(glass.getX(), glass.getRight() - w, x - w / 2);
    const juce::Range<float> span(from - 6.0f, from + w + 6.0f);
    for (const auto& t : taken)
      if (t.intersects(span)) return;
    taken.push_back(span);
    paint::text(g, m.text, juce::Rectangle<float>(from - 1.0f, glass.getBottom() + 6.0f, w + 3.0f, 12.0f).toNearestInt(), font, theme::kMuted);
  };
  for (const auto& m : owner.across_) {
    const float x = area.getX() + m.at * area.getWidth();
    if (m.at > 0.001f && m.at < 0.999f) line({x - 0.5f, area.getY(), 1.0f, area.getHeight()}, m.strong);
    tick({x - 0.5f, glass.getBottom() + 2.0f, 1.0f, m.text.isNotEmpty() ? 4.0f : 2.5f}, m.strong);
  }
  for (const bool strong : {true, false})
    for (const auto& m : owner.across_) letter(m, strong);
  float above = 1.0e6f;
  for (const auto& m : owner.up_) {
    const float y = area.getBottom() - m.at * area.getHeight();
    if (m.at > 0.001f && m.at < 0.999f) line({area.getX(), y - 0.5f, area.getWidth(), 1.0f}, m.strong);
    if (m.text.isEmpty()) continue;
    tick({glass.getX() - 5.0f, y - 0.5f, 4.0f, 1.0f}, m.strong);
    if (above - y < 13.0f) continue;
    above = y;
    paint::text(g, m.text, juce::Rectangle<float>(0.0f, juce::jlimit(glass.getY(), glass.getBottom() - 12.0f, y - 6.0f), glass.getX() - 8.0f, 12.0f).toNearestInt(),
                font, theme::kMuted, juce::Justification::centredRight);
  }
  owner.paintGround(g, area);
}

// --- Readings ----------------------------------------------------------------

void paintReading(juce::Graphics& g, juce::Rectangle<int> row, const Reading& r) {
  const auto ink = r.alert ? theme::kAlert : theme::kWhite;
  const auto words = row.removeFromTop(18);
  paint::text(g, r.name, words, Fonts::sans(12.0f), theme::kTitanium);
  paint::text(g, r.value ? r.figure : juce::String::fromUTF8("\xe2\x80\x93"), words, Fonts::mono(11.5f), r.value ? ink : theme::kGray,
              juce::Justification::centredRight);
  const auto scale = row.removeFromTop(10).toFloat().withTrimmedTop(1.0f);
  const auto at = [&](float v) { return scale.getX() + juce::jlimit(0.0f, 1.0f, (v - r.low) / (r.high - r.low)) * (scale.getWidth() - 1.0f); };
  constexpr int kDivisions = 24;
  for (int i = 0; i <= kDivisions; ++i) {
    const float x = scale.getX() + static_cast<float>(i) / kDivisions * (scale.getWidth() - 1.0f);
    g.setColour(theme::kTitanium.withAlpha(i % 6 == 0 ? 0.55f : 0.22f));
    g.fillRect(juce::Rectangle<float>(x, scale.getBottom() - (i % 6 == 0 ? 6.0f : 3.5f), 1.0f, i % 6 == 0 ? 6.0f : 3.5f));
  }
  if (r.frozen) {
    g.setColour(theme::kWhite.withAlpha(0.75f));
    juce::Path flag;
    const float x = at(*r.frozen);
    flag.addTriangle(x - 3.0f, scale.getY() - 1.0f, x + 3.5f, scale.getY() - 1.0f, x + 0.25f, scale.getY() + 4.0f);
    g.fillPath(flag);
  }
  if (r.hold) {
    g.setColour(theme::kTitanium);
    g.fillRect(juce::Rectangle<float>(at(*r.hold), scale.getY() + 1.0f, 1.0f, scale.getHeight() - 1.0f));
  }
  if (!r.value) return;
  const float x = at(*r.value);
  const auto light = r.alert ? theme::kAlert : r.still ? theme::kWhite : theme::kAmber;
  g.setColour(light.withAlpha(r.still ? 0.10f : 0.22f));
  g.fillRoundedRectangle(x - 2.5f, scale.getY() - 1.0f, 6.0f, scale.getHeight() + 2.0f, 3.0f);
  g.setColour(light);
  g.fillRect(juce::Rectangle<float>(x - 0.5f, scale.getY(), 2.0f, scale.getHeight()));
}

void paintLamp(juce::Graphics& g, juce::Rectangle<int> box, bool on) {
  const auto lamp = box.toFloat().withSizeKeepingCentre(9.0f, 9.0f);
  if (on) {
    g.setColour(theme::kAmber.withAlpha(0.22f));
    g.fillRoundedRectangle(lamp.expanded(3.0f), 4.0f);
    g.setColour(theme::kAmber);
    g.fillRoundedRectangle(lamp, 2.0f);
  } else {
    g.setColour(theme::kSubtle);
    g.drawRoundedRectangle(lamp.reduced(0.5f), 2.0f, 1.2f);
  }
}

LampRow::LampRow(const juce::String& name, const juce::String& figure, help::Key hint) : Clickable(name), name_(name), figure_(figure) {
  setHelpText(help::text(hint));
  setToggleable(true);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LampRow::setLit(bool lit) {
  if (lit == getToggleState()) return;
  setToggleState(lit, juce::dontSendNotification);
  repaint();
}

void LampRow::setName(const juce::String& name) {
  if (name == name_) return;
  name_ = name;
  juce::Component::setName(name);
  setTitle(name);
  repaint();
}

void LampRow::setFigure(const juce::String& figure) {
  if (figure == figure_) return;
  figure_ = figure;
  repaint();
}

void LampRow::paintButton(juce::Graphics& g, bool over, bool) {
  auto area = getLocalBounds();
  if (over && isEnabled()) paint::fill(g, area.toFloat(), 4.0f, theme::kWhite.withAlpha(0.05f));
  paintLamp(g, area.removeFromLeft(24), getToggleState());
  const auto ink = getToggleState() ? theme::kWhite : theme::kMuted;
  area.removeFromRight(4);
  if (figure_.isNotEmpty()) {
    const auto font = Fonts::mono(10.5f);
    paint::text(g, figure_, area.removeFromRight(juce::roundToInt(Fonts::width(font, figure_)) + 8), font, theme::kSubtle, juce::Justification::centredRight);
  }
  paint::text(g, name_, area, Fonts::sans(12.5f), ink);
}

Cap::Cap(const juce::String& face, const juce::String& name, help::Key hint) : Clickable(name), face_(face) {
  setHelpText(help::text(hint));
  setToggleable(true);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void Cap::setHeard(bool heard, bool sounding) {
  if (heard == getToggleState() && sounding == sounding_) return;
  sounding_ = sounding;
  setToggleState(heard, juce::dontSendNotification);
  repaint();
}

void Cap::setFace(const juce::String& face) {
  if (std::exchange(face_, face) != face) repaint();
}

void Cap::paintButton(juce::Graphics& g, bool over, bool down) {
  const auto box = getLocalBounds().toFloat().reduced(1.0f);
  const float size = std::min(box.getWidth(), box.getHeight()), round = size * 0.10f;
  const bool lit = getToggleState(), pressed = down || lit;
  // It stands in a hole of its own and goes in when it is the one heard.
  g.setColour(theme::kWhite.withAlpha(0.07f));
  g.fillRoundedRectangle(box.translated(0.0f, 1.0f), round + 2.0f);
  g.setColour(juce::Colour(0xff030303));
  g.fillRoundedRectangle(box, round + 2.0f);
  const float lift = pressed ? 0.0f : size * 0.035f;
  const auto cap = box.reduced(std::min(3.0f, size * 0.05f)).withTrimmedBottom(lift);
  if (!pressed) {
    g.setColour(juce::Colour(0xff0e0d0c));
    g.fillRoundedRectangle(cap.translated(0.0f, lift), round);
  }
  const float light = (over && isEnabled() ? 0.03f : 0.0f) - (pressed ? 0.035f : 0.0f);
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff383531).brighter(light), cap.getY(), juce::Colour(0xff1f1d1b).brighter(light), cap.getBottom()));
  g.fillRoundedRectangle(cap, round);
  g.setGradientFill(juce::ColourGradient::vertical(theme::kWhite.withAlpha(pressed ? 0.06f : 0.20f), cap.getY(), theme::kWhite.withAlpha(0.0f), cap.getY() + size * 0.12f));
  g.drawRoundedRectangle(cap.reduced(0.5f), std::max(1.0f, round - 0.5f), 1.0f);
  if (lit && sounding_) {
    g.setGradientFill(juce::ColourGradient(theme::kAmber.withAlpha(0.20f), cap.getCentreX(), cap.getCentreY(), theme::kAmber.withAlpha(0.0f), cap.getCentreX(), cap.getY(), true));
    g.fillRoundedRectangle(cap, round);
  }
  if (lit) paint::border(g, cap, round, theme::kAmber.withAlpha(sounding_ ? 0.9f : 0.45f), size < 60.0f ? 1.0f : 1.4f);
  paint::text(g, face_, cap.toNearestInt(), Fonts::mono(juce::jlimit(11.0f, 48.0f, size * 0.32f)), !isEnabled() ? theme::kGray : lit ? theme::kAmber : theme::kTitanium, juce::Justification::centred);
}

// --- The column --------------------------------------------------------------

void Module::setNote(const juce::String& note) {
  if (note == note_) return;
  note_ = note;
  repaint(head());
}

void Module::paint(juce::Graphics& g) {
  const auto row = head().withTrimmedTop(6);
  paint::panelHeading(g, row, name_);
  if (note_.isNotEmpty()) paint::text(g, note_, row, Fonts::mono(9.5f), theme::kSubtle, juce::Justification::centredRight);
}

Bench::Bench(Services& services) : services_(services) {
  setFocusContainerType(FocusContainerType::none);
  scroller_.setViewedComponent(&column_, false);
  scroller_.setFocusMargin(12);
  scroller_.onScroll = [this] { repaint(); };
  addAndMakeVisible(scroller_);
}

Bench::~Bench() = default;

void Bench::setGlass(juce::Component& glass) {
  glass_ = &glass;
  addAndMakeVisible(glass);
}

void Bench::addModule(Module& module) {
  column_.modules.push_back(&module);
  module.onHeight = [this] { layOutColumn(); };
  column_.addAndMakeVisible(module);
}

void Bench::showModule(Module& module, bool visible) {
  if (module.isVisible() == visible) return;
  module.setVisible(visible);
  layOutColumn();
}

void Bench::setFooter(juce::Component& footer, int height) {
  if (footer_ != &footer) addAndMakeVisible(footer);
  footer_ = &footer;
  footerHeight_ = height;
  resized();
}

int Bench::columnWidth(int width) const { return juce::jlimit(236, 372, juce::roundToInt(static_cast<float>(width) * 0.29f)); }

void Bench::resized() {
  auto area = getLocalBounds();
  auto column = area.removeFromRight(columnWidth(getWidth()));
  seam_ = column.getX();
  if (glass_ != nullptr) glass_->setBounds(area.withTrimmedLeft(3).withTrimmedRight(static_cast<int>(kSlant)));
  if (footer_ != nullptr) footer_->setBounds(column.removeFromBottom(footerHeight_).withTrimmedLeft(kColumnPad).withTrimmedRight(kColumnPad));
  scroller_.setBounds(column.withTrimmedLeft(kColumnPad).withTrimmedRight(kColumnPad));
  layOutColumn();
}

void Bench::layOutColumn() {
  const int width = scroller_.getWidth();
  if (width <= 0) return;
  std::vector<std::pair<Module*, int>> placed;
  int total = 0, growing = 0;
  for (auto* m : column_.modules)
    if (m->isVisible()) {
      placed.emplace_back(m, Module::kHead + m->bodyHeight(width) + Module::kFoot);
      total += placed.back().second;
      growing += m->grows() ? 1 : 0;
    }
  const int spare = std::max(0, scroller_.getHeight() - total);
  column_.setSize(width, total + (growing > 0 ? spare : 0));
  int y = 0;
  for (auto& [m, height] : placed) {
    if (m->grows()) height += spare / growing;
    m->setBounds(0, y, width, height);
    y += height;
  }
  column_.repaint();
}

void Bench::Column::paint(juce::Graphics& g) {
  bool first = true;
  for (const auto* m : modules) {
    if (!m->isVisible()) continue;
    if (!first) {
      const auto y = static_cast<float>(m->getY());
      groove(g, {0.0f, y, static_cast<float>(getWidth()), y}, {0.0f, 1.5f});
    }
    first = false;
  }
}

void Bench::paint(juce::Graphics& g) {
  const auto h = static_cast<float>(getHeight()), x = static_cast<float>(seam_);
  g.setGradientFill(juce::ColourGradient::vertical(theme::kPanelBg.brighter(0.02f), 0.0f, theme::kPanelBg.darker(0.12f), h));
  g.fillAll();
  juce::Path plate;  // the column stands a shade lighter, as the console's modules do
  plate.addQuadrilateral(x + kSlant, 0, static_cast<float>(getWidth()), 0, static_cast<float>(getWidth()), h, x - kSlant, h);
  g.setColour(theme::kWhite.withAlpha(0.018f));
  g.fillPath(plate);
  groove(g, {x + kSlant, 0, x - kSlant, h}, {1.5f, 0.0f});
  if (footer_ != nullptr && footer_->isVisible() && scroller_.getViewPositionY() + scroller_.getViewHeight() < column_.getHeight())
    paint::hairlineH(g, static_cast<float>(scroller_.getX()), static_cast<float>(scroller_.getRight()), static_cast<float>(scroller_.getBottom()), theme::kBorder);
}

// --- Menus -------------------------------------------------------------------

MenuHolder::~MenuHolder() = default;

void MenuHolder::open(juce::Component& at, const std::vector<Item>& items, help::Key hint) {
  std::vector<ContextMenu::Item> rows;
  for (const auto& item : items) rows.push_back({item.label, std::nullopt, hint, item.onSelect, item.disabled});
  // The old one may still be running the click that opens this one.
  if (auto* old = menu_.release()) juce::MessageManager::callAsync([old] { delete old; });
  auto menu = std::make_unique<ContextMenu>(std::move(rows));
  menu->setSize(std::max(ContextMenu::kWidth, 208), menu->getHeight());
  auto* shown = menu.get();
  menu_ = std::move(menu);
  shown->open(at, Popover::Align::left, 4);
}

}  // namespace t3k::ui::lab
