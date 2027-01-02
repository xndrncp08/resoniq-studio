#include "CabLab.h"

#include <algorithm>
#include <cmath>

#include "core/Equipment.h"
#include "core/Fonts.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "core/Tween.h"
#include "widgets/Accessible.h"
#include "widgets/Slide.h"

namespace t3k::ui {

namespace {
constexpr const char* kOpen = "studio.micsOpen";
constexpr int kPad = 16, kGap = 10, kRow = 34, kField = 32, kKnobs = 104, kCurve = 104;
constexpr int kThrottleMs = 90;  // about what the engine takes to build a blend
const juce::Colour kSum{0xffffb45c};  // the EQ's curve

int pictureHeight(int inner) { return juce::jlimit(168, 300, juce::roundToInt(inner * 0.56f)); }

Knob::Options micKnob(const char* label, const KnobScale& scale, float defaultValue, help::Key help,
                      Knob::Variant variant = Knob::Variant::full) {
  Knob::Options o;
  o.label = label;
  o.size = theme::kKnobSizeSecondary;
  o.thumb = Knob::Thumb::secondary;
  o.variant = variant;
  o.scale = &scale;
  o.defaultValue = defaultValue;
  o.help = help;
  o.labelOnTop = true;
  return o;
}

// The number of a mic is its lamp; S and the polarity sign light the same way.
class Lamp : public Clickable {
public:
  Lamp(const juce::String& face, help::Key help) : Clickable(face) {
    setToggleable(true);
    setHelpText(help::text(help));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat();
    paint::key(g, box, {over, down, getToggleState()}, 4.0f);
    paint::text(g, getButtonText(), getLocalBounds(), Fonts::mono(11.0f), getToggleState() ? theme::kAmber : theme::kMuted,
                juce::Justification::centred);
    if (hasKeyboardFocus(false)) paint::border(g, box, 4.0f, theme::kWhite);
  }
};

// A name to press, with nothing around it.
class NameKey : public Clickable {
public:
  NameKey() {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }
  void show(const juce::String& name, juce::Colour colour) {
    if (name == getButtonText() && colour == colour_) return;
    setButtonText(name);
    colour_ = colour;
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    paint::text(g, getButtonText(), getLocalBounds(), Fonts::sans(12.5f), over ? theme::kWhite : colour_);
    if (hasKeyboardFocus(false)) paint::border(g, getLocalBounds().toFloat(), 3.0f, theme::kWhite);
  }

private:
  juce::Colour colour_ = theme::kWhite;
};
}  // namespace

// The speaker from the side, cut through its cabinet, to scale.
class CabLab::Picture : public juce::Component {
public:
  explicit Picture(CabLab& lab) : lab_(lab), slide_(*this, [this](float) { repaint(); }, 1.0f) {
    // The rows and the recording picker do all of this from the keyboard.
    setAccessible(false);
    setViewportIgnoreDragFlag(true);
  }

  juce::Point<float> centreOf(int mic) const { return bodyOf(mic).getCentre(); }

  // The mics or what they play changed: each one's place, worked out once.
  void sync() {
    places_.clear();
    const auto& mics = lab_.mics();
    for (int i = 0; i < static_cast<int>(mics.size()); ++i) {
      Spot spot;
      spot.place = cab::placeOf(mics[static_cast<size_t>(i)], lab_.modelOf(i));
      spot.shot = cab::shotFor(mics[static_cast<size_t>(i)], lab_.modelOf(i));
      places_.push_back(spot);
    }
    arrange();
    repaint();
  }

  void resized() override { arrange(); }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    juce::Graphics::ScopedSaveState clip(g);
    juce::Path shape;
    shape.addRoundedRectangle(box, theme::kKeyCorner);
    g.reduceClipRegion(shape);
    // A dark room with one light on the cone.
    g.fillAll(juce::Colour(0xff0c0b0a));
    juce::ColourGradient light(juce::Colour(0xff3a332a), rim_ + 40.0f, box.getCentreY(), juce::Colour(0xff0c0b0a),
                               rim_ + 40.0f + box.getWidth() * 0.62f, box.getCentreY(), true);
    g.setGradientFill(light);
    g.fillRect(box);
    paintCabinet(g, box);

    if (dragging_ >= 0) paintGhosts(g);
    for (size_t i = 0; i < places_.size(); ++i) paintMic(g, static_cast<int>(i));
    paintRuler(g, box);
    paint::border(g, box, theme::kKeyCorner, theme::kWhite.withAlpha(0.10f));
  }

  void mouseMove(const juce::MouseEvent& e) override {
    const bool on = micAt(e.position) >= 0;
    setMouseCursor(on ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
  }

  void mouseDown(const juce::MouseEvent& e) override {
    if (e.mods.isPopupMenu()) return;
    pressed_ = micAt(e.position);
    if (pressed_ >= 0) lab_.select(pressed_);
  }

  // Carrying a mic: only to where its tone has a recording from.
  void mouseDrag(const juce::MouseEvent& e) override {
    if (pressed_ < 0 || pressed_ >= static_cast<int>(places_.size())) return;
    if (dragging_ < 0) {
      if (e.getDistanceFromDragStart() < 5) return;
      dragging_ = pressed_;
      ghosts_.clear();
      for (const auto& model : lab_.recordings(dragging_))
        if (const auto place = cab::placeFrom(model.name)) ghosts_.push_back({*place, model});
    }
    // It gives a little past the outermost recording, and no further.
    const auto& own = places_[static_cast<size_t>(dragging_)];
    auto range = juce::Range<float>::emptyRange(own.y);
    for (const auto& ghost : ghosts_) range = range.getUnionWith(across(ghost.place.across, own.up));
    range = range.expanded(2.0f * scale_);
    const float y = range.clipValue(own.y + e.position.y - static_cast<float>(e.getMouseDownY()));
    carried_ = y - own.y;
    aim_ = nearest(y);
    repaint();
  }

  void mouseUp(const juce::MouseEvent&) override {
    if (dragging_ < 0) return;
    const int mic = std::exchange(dragging_, -1);
    const int aim = std::exchange(aim_, -1);
    if (aim >= 0) {
      lab_.chooseRecording(mic, ghosts_[static_cast<size_t>(aim)].model);
    } else if (ghosts_.size() < 2) {
      // Say why it went back: there is nowhere else it was ever recorded.
      lab_.services_.toast.show("This tone has no recording from another place.");
    }
    home_ = mic;
    slide_.snap(0.0f);
    slide_.animateTo(1.0f, 160);
    repaint();
  }

private:
  struct Spot {
    std::optional<cab::Place> place;
    juce::String shot;
    float x = 0, y = 0;  // its head
    bool up = false;     // above the middle of the cone
  };
  struct Ghost {
    cab::Place place;
    Model model;
  };

  float across(float place, bool up) const { return centre_ + (up ? -1.0f : 1.0f) * place * 13.2f * scale_; }

  void arrange() {
    const float h = static_cast<float>(getHeight());
    if (h <= 0 || !equipment::exists("speaker-side")) return;
    const auto* speaker = equipment::shot("speaker-side");
    scale_ = (h - 34.0f) / speaker->sizeCm.y;
    centre_ = (h - 14.0f) / 2.0f;
    const float width = speaker->sizeCm.x * scale_;
    const float cap = static_cast<float>(static_cast<double>(speaker->raw.getProperty("capX", 0.6)));
    const float rim = static_cast<float>(static_cast<double>(speaker->raw.getProperty("rimX", 0.84)));
    speaker_ = {14.0f, centre_ - speaker->sizeCm.y * scale_ / 2.0f, width, speaker->sizeCm.y * scale_};
    cap_ = speaker_.getX() + cap * width;
    rim_ = speaker_.getX() + rim * width;

    // Two of them cannot stand in one spot: the second goes to the other side
    // of the cone, which sounds the same, or shuffles along beside the first.
    const float thick = 5.6f * scale_;
    for (size_t i = 0; i < places_.size(); ++i) {
      auto& spot = places_[i];
      spot.x = rim_ + (spot.place && spot.place->cm ? std::min(*spot.place->cm, 26.0f) : 3.0f) * scale_ + 2.0f;
      const auto free = [&](float y) {
        for (size_t j = 0; j < i; ++j)
          if (std::abs(places_[j].y - y) < thick && std::abs(places_[j].x - spot.x) < 19.0f * scale_) return false;
        return true;
      };
      if (!spot.place) continue;
      const float up = across(spot.place->across, true), down = across(spot.place->across, false);
      const bool even = i % 2 == 0;
      spot.y = even ? up : down;
      for (const float tryAt : {even ? up : down, even ? down : up, up - thick, down + thick, up - 2 * thick, down + 2 * thick})
        if (free(tryAt)) {
          spot.y = tryAt;
          break;
        }
      spot.up = spot.y < centre_;
    }
  }

  // Which mic is under a point, the picked one first.
  int micAt(juce::Point<float> p) const {
    const auto hit = [&](int i) { return bodyOf(i).expanded(2.0f).contains(p); };
    if (lab_.selected() < static_cast<int>(places_.size()) && hit(lab_.selected())) return lab_.selected();
    for (int i = static_cast<int>(places_.size()); --i >= 0;)
      if (hit(i)) return i;
    return -1;
  }

  juce::Rectangle<float> bodyOf(int i) const {
    const auto& spot = places_[static_cast<size_t>(i)];
    const auto* shot = equipment::shot(spot.shot);
    if (shot == nullptr) return {};
    const float along = shot->sizeCm.y * scale_, thick = shot->sizeCm.x * scale_;
    if (!spot.place) {  // standing at the back until it is known where it was
      const int before = static_cast<int>(std::count_if(places_.begin(), places_.begin() + i, [](const Spot& s) { return !s.place; }));
      const float x = static_cast<float>(getWidth()) - 12.0f - thick * static_cast<float>(before + 1) - 6.0f * static_cast<float>(before);
      return {x, static_cast<float>(getHeight()) - 22.0f - along, thick, along};
    }
    float y = spot.y;
    if (i == dragging_) y += carried_;
    return juce::Rectangle<float>(along, thick).withPosition(spot.x, y - thick / 2.0f);
  }

  void paintCabinet(juce::Graphics& g, juce::Rectangle<float> box) const {
    // The inside, then the baffle it is screwed to and the walls.
    const float baffle = 1.9f * scale_;
    const auto inside = juce::Rectangle<float>(box.getX(), box.getY(), rim_ - baffle * 0.2f, box.getHeight());
    g.setGradientFill(juce::ColourGradient::horizontal(juce::Colour(0xff17130f), inside.getX(), juce::Colour(0xff4a3d2f), inside.getRight()));
    g.fillRect(inside);
    equipment::draw(g, "speaker-side", speaker_);
    const float hole = speaker_.getHeight() * 0.455f;
    for (const float side : {-1.0f, 1.0f}) {
      const float from = centre_ + side * hole, to = side < 0 ? box.getY() - 2.0f : box.getBottom() + 2.0f;
      const auto plank = juce::Rectangle<float>::leftTopRightBottom(rim_ - baffle * 0.55f, std::min(from, to), rim_ + baffle * 0.45f, std::max(from, to));
      g.setGradientFill(juce::ColourGradient::horizontal(juce::Colour(0xff4b3a28), plank.getX(), juce::Colour(0xff7a5f41), plank.getRight()));
      g.fillRect(plank);
      g.setColour(juce::Colours::black.withAlpha(0.35f));  // its plies
      for (int ply = 1; ply < 4; ++ply)
        g.fillRect(plank.getX() + plank.getWidth() * static_cast<float>(ply) / 4.0f, plank.getY(), 0.5f, plank.getHeight());
    }
  }

  void paintMic(juce::Graphics& g, int i) const {
    const auto& spot = places_[static_cast<size_t>(i)];
    const auto& mics = lab_.mics();
    if (i >= static_cast<int>(mics.size())) return;
    const auto& mic = mics[static_cast<size_t>(i)];
    const auto* shot = equipment::shot(spot.shot);
    if (shot == nullptr) return;
    const bool soloed = std::any_of(mics.begin(), mics.end(), [](const auto& m) { return m.solo; });
    const bool heard = mic.on && (!soloed || mic.solo) && !mic.failed;
    const bool picked = i == lab_.selected() && mics.size() > 1;
    auto body = bodyOf(i);
    if (i == home_ && dragging_ < 0) body.translate((1.0f - slide_.value()) * 6.0f, 0);
    const float opacity = (heard ? 1.0f : 0.32f) * (mic.loading ? 0.6f : 1.0f);

    if (picked) {  // a little more light on the one being worked on
      const auto pool = body.expanded(26.0f, 22.0f);
      juce::FillType glow(juce::ColourGradient(theme::kWhite.withAlpha(0.15f), 0, 0, theme::kWhite.withAlpha(0.0f), 1, 0, true));
      glow.transform = juce::AffineTransform::scale(pool.getWidth() / 2, pool.getHeight() / 2).translated(pool.getCentre());
      g.setFillType(glow);
      g.fillRect(pool);
    }
    {
      juce::Graphics::ScopedSaveState turn(g);
      const auto upright = juce::Rectangle<float>(shot->sizeCm.x * scale_, shot->sizeCm.y * scale_).withCentre(body.getCentre());
      // Drawn hanging: a quarter turn points it at the speaker, half a turn stands it up.
      g.addTransform(juce::AffineTransform::rotation(spot.place ? juce::MathConstants<float>::halfPi : juce::MathConstants<float>::pi,
                                                     body.getCentreX(), body.getCentreY()));
      equipment::draw(g, spot.shot, upright, opacity);
    }

    // Its number and place, at the end the cable leaves by.
    const auto ink = picked || mics.size() == 1 ? theme::kWhite : theme::kMuted;
    const auto number = juce::String(i + 1);
    if (!spot.place) {
      paint::text(g, number, body.withTop(body.getBottom() + 2.0f).withHeight(14.0f).toNearestInt(), Fonts::mono(10.5f),
                  heard ? ink : theme::kGray, juce::Justification::centred);
      return;
    }
    const auto label = i == dragging_ && aim_ >= 0 ? cab::wordsFor(ghosts_[static_cast<size_t>(aim_)].place)
                       : mic.position.isNotEmpty() ? mic.position
                                                   : cab::wordsFor(*spot.place);
    const auto words = mics.size() > 1 ? number + "  " + label : label;
    const auto font = Fonts::sans(11.0f);
    const float width = juce::GlyphArrangement::getStringWidth(font, words) + 4.0f;
    auto area = juce::Rectangle<float>(body.getRight() + 5.0f, body.getCentreY() - 8.0f, width, 16.0f);
    // No room behind it: on the side away from the cone.
    if (area.getRight() > static_cast<float>(getWidth()) - 6.0f)
      area = area.withX(static_cast<float>(getWidth()) - 6.0f - width).withY(spot.up ? body.getY() - 15.0f : body.getBottom() - 1.0f);
    paint::text(g, words, area.toNearestInt(), font, heard ? ink : theme::kGray);
  }

  // Where this tone has other recordings from.
  void paintGhosts(juce::Graphics& g) const {
    const bool up = places_[static_cast<size_t>(dragging_)].up;
    for (size_t i = 0; i < ghosts_.size(); ++i) {
      const float x = rim_ + 3.0f, y = across(ghosts_[i].place.across, up);
      const bool aimed = static_cast<int>(i) == aim_;
      g.setColour(aimed ? theme::kAmber : theme::kWhite.withAlpha(0.4f));
      const float r = aimed ? 4.0f : 2.5f;
      g.fillEllipse(juce::Rectangle<float>(2 * r, 2 * r).withCentre({x, y}));
    }
  }

  int nearest(float y) const {
    int best = -1;
    float gap = 4.0f * scale_;
    const bool up = places_[static_cast<size_t>(dragging_)].up;
    for (size_t i = 0; i < ghosts_.size(); ++i) {
      const float d = std::abs(across(ghosts_[i].place.across, up) - y);
      if (d < gap) {
        gap = d;
        best = static_cast<int>(i);
      }
    }
    return best;
  }

  void paintRuler(juce::Graphics& g, juce::Rectangle<float> box) const {
    if (std::none_of(places_.begin(), places_.end(), [](const Spot& s) { return s.place && s.place->cm; })) return;
    const float y = box.getBottom() - 13.0f;
    g.setFont(Fonts::mono(8.5f));
    for (int cm = 0; cm <= 20; cm += 10) {
      const float x = rim_ + 2.0f + static_cast<float>(cm) * scale_;
      if (x > box.getRight() - 26.0f) break;
      g.setColour(theme::kWhite.withAlpha(0.28f));
      g.fillRect(x, y, 1.0f, 4.0f);
      g.drawText(cm == 0 ? "0" : juce::String(cm) + " cm", juce::Rectangle<float>(x + 3.0f, y - 1.0f, 40.0f, 10.0f), juce::Justification::centredLeft);
    }
  }

  CabLab& lab_;
  std::vector<Spot> places_;
  std::vector<Ghost> ghosts_;
  juce::Rectangle<float> speaker_;
  float scale_ = 5, centre_ = 0, cap_ = 0, rim_ = 0, carried_ = 0;
  int pressed_ = -1, dragging_ = -1, aim_ = -1, home_ = -1;
  Tween slide_;
};

// What they add up to, over the ghost of each.
class CabLab::Curve : public juce::Component {
public:
  Curve() {
    setInterceptsMouseClicks(false, false);
    setTitle("Frequency response");
  }

  void show(cab::Response response) {
    response_ = std::move(response);
    repaint();
  }
  const cab::Response& response() const { return response_; }
  void setSelected(int mic) {
    if (std::exchange(selected_, mic) != mic) repaint();
  }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::well(g, box);
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(getLocalBounds().reduced(1));
    const auto x = [&](double hz) {
      return box.getX() + static_cast<float>(std::log(hz / cab::Response::kLow) / std::log(cab::Response::kHigh / cab::Response::kLow)) * box.getWidth();
    };
    g.setFont(Fonts::sans(9.0f));
    for (const auto& [hz, name] : std::initializer_list<std::pair<double, const char*>>{
             {100, "100"}, {200, "200"}, {500, "500"}, {1000, "1k"}, {2000, "2k"}, {5000, "5k"}, {10000, "10k"}}) {
      g.setColour(theme::kWhite.withAlpha(0.07f));
      g.fillRect(x(hz) - 0.5f, box.getY(), 1.0f, box.getHeight());
      g.setColour(theme::kWhite.withAlpha(0.35f));
      const bool last = x(hz) + 26.0f > box.getRight();
      g.drawText(name, juce::Rectangle<float>(x(hz) + (last ? -34.0f : 4.0f), box.getBottom() - 15.0f, 30.0f, 11.0f),
                 last ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
    if (response_.sum.empty()) return;
    const auto line = [&](const std::vector<float>& db) {
      juce::Path path;
      for (size_t i = 0; i < db.size(); ++i) {
        const float px = box.getX() + box.getWidth() * static_cast<float>(i) / static_cast<float>(db.size() - 1);
        const float py = juce::jmap(juce::jlimit(-60.0f, 20.0f, db[i]), 9.0f, -33.0f, box.getY(), box.getBottom());
        if (i == 0) path.startNewSubPath(px, py);
        else path.lineTo(px, py);
      }
      return path;
    };
    if (std::count_if(response_.mics.begin(), response_.mics.end(), [](const auto& m) { return !m.empty(); }) > 1)
      for (size_t i = 0; i < response_.mics.size(); ++i) {
        if (response_.mics[i].empty()) continue;
        g.setColour(theme::kTitanium.withAlpha(static_cast<int>(i) == selected_ ? 0.75f : 0.32f));
        g.strokePath(line(response_.mics[i]), juce::PathStrokeType(1.0f));
      }
    auto sum = line(response_.sum);
    g.setColour(kSum);
    g.strokePath(sum, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
    sum.lineTo(box.getRight(), box.getBottom());
    sum.lineTo(box.getX(), box.getBottom());
    sum.closeSubPath();
    g.setGradientFill(juce::ColourGradient::vertical(kSum.withAlpha(0.16f), box.getY(), kSum.withAlpha(0.0f), box.getBottom()));
    g.fillPath(sum);
  }

private:
  cab::Response response_;
  int selected_ = 0;
};

class CabLab::Row : public a11y::AccessibleGroup {
public:
  Row(CabLab& lab, int index)
      : AccessibleGroup("Microphone " + juce::String(index + 1)),
        lab_(lab),
        index_(index),
        on_(juce::String(index + 1), help::Key::cabMicOn),
        solo_("S", help::Key::cabMicSolo),
        invert_(juce::String::fromUTF8("\u00d8"), help::Key::cabMicInvert),
        level_({"Level", &cab::levelDb(), 0.75f, help::Key::cabMicLevel, 0.0f}) {
    const auto n = " " + juce::String(index + 1);
    on_.setTitle("Mic" + n);
    solo_.setTitle("Solo mic" + n);
    invert_.setTitle("Invert mic" + n);
    level_.setName("Level of mic" + n);
    // Each acts on what the row shows, then hears back from the engine.
    on_.onClick = [this] { lab_.set(index_, "on", !on_.getToggleState()); };
    solo_.onClick = [this] { lab_.set(index_, "solo", !solo_.getToggleState()); };
    invert_.onClick = [this] { lab_.set(index_, "invert", !invert_.getToggleState()); };
    name_.onClick = [this] { lab_.select(index_); };
    level_.onChange = [this](float v) {
      lab_.set(index_, "level", cab::levelDb().toDisplay(static_cast<double>(v)));
      repaint(readout_);
    };
    level_.onDragStateChange = [this](bool held) {
      if (held) lab_.select(index_);
      else lab_.flush();
    };
    for (auto* c : std::initializer_list<juce::Component*>{&on_, &name_, &level_, &solo_, &invert_}) addAndMakeVisible(*c);
  }

  void show(const CabMicState& mic, const juce::String& name, bool picked) {
    on_.setToggleState(mic.on, juce::dontSendNotification);
    solo_.setToggleState(mic.solo, juce::dontSendNotification);
    invert_.setToggleState(mic.invert, juce::dontSendNotification);
    level_.setValue(static_cast<float>(cab::levelDb().fromDisplay(mic.level)));
    level_.setDim(!mic.on);
    name_.show(mic.failed ? "Could not load" : name, mic.failed ? theme::kAlert : picked ? theme::kWhite : theme::kMuted);
    name_.setTitle(name);
    if (std::exchange(picked_, picked) != picked) repaint();
    repaint(readout_);
  }

  void resized() override {
    auto row = getLocalBounds().reduced(0, 5);
    on_.setBounds(row.removeFromLeft(24));
    row.removeFromLeft(9);
    invert_.setBounds(row.removeFromRight(24));
    row.removeFromRight(4);
    solo_.setBounds(row.removeFromRight(24));
    row.removeFromRight(6);
    readout_ = row.removeFromRight(38);
    row.removeFromRight(4);
    name_.setBounds(row.removeFromLeft(juce::jlimit(56, 220, row.getWidth() * 42 / 100)));
    row.removeFromLeft(6);
    level_.setBounds(row);
  }

  void paint(juce::Graphics& g) override {
    // The picked one reads as the head of what is under the rows.
    if (picked_) paint::fill(g, getLocalBounds().toFloat().reduced(0, 1).expanded(6, 0), 4.0f, theme::kWhite.withAlpha(0.045f));
    paint::hairlineH(g, 0, static_cast<float>(getWidth()), static_cast<float>(getHeight()) - 1.0f, theme::kWhite.withAlpha(0.06f));
    paint::text(g, labels::toFixed(cab::levelDb().toDisplay(static_cast<double>(level_.value())), 1), readout_, Fonts::mono(11.0f),
                theme::kMuted, juce::Justification::centredRight);
  }

private:
  CabLab& lab_;
  int index_;
  bool picked_ = false;
  Lamp on_, solo_, invert_;
  NameKey name_;
  Slide level_;
  juce::Rectangle<int> readout_;
};

// Where the recording was made: named places, or the player's own words.
class CabLab::PlaceButton : public Clickable {
public:
  PlaceButton() {
    setTitle("Place");
    setHelpText(help::text(help::Key::cabMicPlace));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds();
    paint::key(g, box.toFloat(), {over, down, false});
    auto inner = box.reduced(10, 0);
    Icons::draw(g, Icon::ChevronDown, inner.removeFromRight(14).toFloat().withSizeKeepingCentre(12, 12), theme::kMuted);
    paint::text(g, getButtonText().isEmpty() ? "Place" : getButtonText(), inner, Fonts::sans(12.5f),
                getButtonText().isEmpty() ? theme::kMuted : theme::kWhite);
    if (hasKeyboardFocus(false)) paint::border(g, box.toFloat(), theme::kKeyCorner, theme::kWhite);
  }
};

bool CabLab::fits(const ChainItem& block) {
  if (block.isInsert || block.fx || block.tone.isNam()) return false;
  // A room's or a rack unit's response has no speaker to stand in front of.
  return block.mics.size() > 1 || (!block.irLong && block.tone.gear != "space" && block.tone.gear != "outboard");
}

CabLab::CabLab(Services& services, const ChainItem& block)
    : AccessibleGroup("Microphones"),
      services_(services),
      block_(block),
      open_(services.prefs.getBool(kOpen, true)),
      add_(Icon::Plus, ChromeIconButton::Tone::plain, help::Key::cabAdd),
      picture_(std::make_unique<Picture>(*this)),
      curve_(std::make_unique<Curve>()),
      place_(std::make_unique<PlaceButton>()),
      swap_(Icon::ArrowLeftRight, ChromeIconButton::Tone::plain, help::Key::cabMicSwap),
      remove_(Icon::Trash2, ChromeIconButton::Tone::plain, help::Key::cabMicRemove),
      pan_(micKnob("Pan", cab::pan(), 0.5f, help::Key::cabMicPan, Knob::Variant::bipolar)),
      delay_(micKnob("Delay", cab::delayMs(), 0.0f, help::Key::cabMicDelay)),
      lowCut_(micKnob("Low cut", cab::lowCutHz(), 0.0f, help::Key::cabMicLowCut)),
      highCut_(micKnob("High cut", cab::highCutHz(), 1.0f, help::Key::cabMicHighCut)) {
  title_.onClick = [this] { setOpen(!open_); };
  align_.onClick = [this] { autoAlign(); };
  add_.setTitle("Add microphone");
  add_.onClick = [this] { showAddMenu(); };
  for (auto* c : std::initializer_list<juce::Component*>{&title_, &align_, &add_, picture_.get(), curve_.get()}) addChildComponent(*c);
  title_.setVisible(true);
  add_.setVisible(true);
  for (int i = 0; i < kMaxCabMics; ++i) {
    rows_[static_cast<size_t>(i)] = std::make_unique<Row>(*this, i);
    addChildComponent(*rows_[static_cast<size_t>(i)]);
  }

  detail_.setInterceptsMouseClicks(false, true);
  addChildComponent(detail_);
  name_.setPlaceholder("Name");
  name_.setAccessibleLabel("Microphone name");
  name_.setFontSize(12.5f);
  name_.setPadding(6, 10, 10);
  name_.setCornerRadius(theme::kKeyCorner);
  const auto rename = [this] {
    if (selected_ < static_cast<int>(mics_.size()) && name_.text().trim() != mics_[static_cast<size_t>(selected_)].name)
      set(selected_, "name", name_.text().trim());
  };
  name_.onEnter = rename;
  name_.onBlur = rename;
  detail_.addAndMakeVisible(name_);
  place_->onClick = [this] { showPlaceMenu(); };
  detail_.addAndMakeVisible(*place_);
  select_.onChange = [this](const juce::String& id) {
    for (const auto& model : recordings(selected_))
      if (juce::String(model.id) == id) return chooseRecording(selected_, model);
  };
  detail_.addChildComponent(select_);
  swap_.setTitle("Replace microphone");
  swap_.onClick = [this] { showSwapMenu(); };
  remove_.setTitle("Remove microphone");
  remove_.onClick = [this] { later([](CabLab& lab) { lab.services_.chain.removeCabMic(lab.block_.blockId, lab.selected_); }); };
  detail_.addChildComponent(swap_);
  detail_.addChildComponent(remove_);

  const auto wire = [this](Knob& knob, const char* param, const KnobScale& scale) {
    knob.onChange = [this, param, &scale](float v) {
      set(selected_, param, scale.toDisplay(static_cast<double>(v)));
      repaint(0, bandBottom_ - 34, getWidth(), 34);
    };
    knob.onDragStateChange = [this](bool held) {
      if (!held) flush();
    };
    detail_.addAndMakeVisible(knob);
  };
  wire(delay_, "delay", cab::delayMs());
  wire(lowCut_, "lowCut", cab::lowCutHz());
  wire(highCut_, "highCut", cab::highCutHz());
  wire(pan_, "pan", cab::pan());
  // Pan is stored the way a knob holds it.
  pan_.onChange = [this](float v) {
    set(selected_, "pan", static_cast<double>(v));
    repaint(0, bandBottom_ - 34, getWidth(), 34);
  };

  setBlock(block);
}

CabLab::~CabLab() {
  if (throttle_.pending()) flush();
}

void CabLab::later(std::function<void(CabLab&)> action) {
  juce::MessageManager::callAsync([self = juce::Component::SafePointer<CabLab>(this), action = std::move(action)] {
    if (self != nullptr) action(*self);
  });
}

void CabLab::setBlock(const ChainItem& block) {
  const bool other = block.blockId != block_.blockId;
  block_ = block;
  mics_ = block.mics;
  if (mics_.empty()) {  // an engine that knows no mics yet: the block is the one there is
    CabMicState only;
    only.tone = block.tone;
    only.loaded = block.loaded;
    only.loading = block.modelLoading;
    only.failed = block.loadFailed;
    mics_.push_back(only);
  }
  if (other) selected_ = 0;
  // What is being dragged is ahead of what the engine has.
  if (held_.mic >= 0 && held_.mic < static_cast<int>(mics_.size()) && held_.param == "level")
    mics_[static_cast<size_t>(held_.mic)].level = held_.value;
  selected_ = juce::jlimit(0, static_cast<int>(mics_.size()) - 1, selected_);
  sync();

  // Read the files again only when which ones play has changed.
  juce::String files;
  bool ready = true;
  for (int i = 0; i < static_cast<int>(mics_.size()); ++i) {
    const auto& mic = mics_[static_cast<size_t>(i)];
    const auto* recording = cab::recordingOf(mic, modelOf(i));
    files << mic.tone.id << ":" << (recording != nullptr ? recording->id : 0) << (mic.loaded ? "+" : "-") << " ";
    ready = ready && !mic.loading;
  }
  if (!open_ || !ready) return;
  const bool changed = std::exchange(files_, files) != files;
  analyse(changed);
}

void CabLab::setModels(const std::vector<Model>& models) {
  if (models.empty()) return;
  catalog_[block_.tone.id] = models;
}

void CabLab::sync() {
  const bool several = mics_.size() > 1;
  const auto& first = mics_.front();
  // One mic is the cabinet as it is: no balance to show, unless it was left
  // off or turned down, when the way back must be here.
  const bool rows = several || !first.on || std::abs(first.level) > 0.05 || first.invert || first.solo;
  title_.setOpen(open_);
  title_.setArmed(several);
  align_.setVisible(open_ && several);
  add_.setEnabled(static_cast<int>(mics_.size()) < kMaxCabMics);
  add_.setAlpha(add_.isEnabled() ? 1.0f : theme::kDisabledOpacity);
  picture_->setVisible(open_);
  curve_->setVisible(open_);
  curve_->setSelected(selected_);
  detail_.setVisible(open_);
  for (int i = 0; i < kMaxCabMics; ++i) {
    auto& row = *rows_[static_cast<size_t>(i)];
    const bool shown = open_ && rows && i < static_cast<int>(mics_.size());
    row.setVisible(shown);
    if (shown) row.show(mics_[static_cast<size_t>(i)], cab::nameOf(mics_[static_cast<size_t>(i)], modelOf(i)), several && i == selected_);
  }

  const auto& mic = mics_[static_cast<size_t>(selected_)];
  if (!name_.hasFocus()) name_.setText(mic.name);
  const auto place = cab::placeOf(mic, modelOf(selected_));
  const auto words = mic.position.isNotEmpty() ? mic.position : place ? cab::wordsFor(*place) : juce::String();
  place_->setButtonText(words);
  pan_.setValue(static_cast<float>(mic.pan));
  delay_.setValue(static_cast<float>(cab::delayMs().fromDisplay(mic.delay)));
  lowCut_.setValue(static_cast<float>(cab::lowCutHz().fromDisplay(mic.lowCut)));
  highCut_.setValue(static_cast<float>(cab::highCutHz().fromDisplay(mic.highCut)));
  pan_.setVisible(several);
  delay_.setVisible(several);

  // The block's own recording is picked above, on the card.
  select_.setVisible(several && selected_ > 0);
  swap_.setVisible(several && selected_ > 0);
  remove_.setVisible(several);
  if (select_.isVisible()) {
    std::vector<ModelSelect::Option> options;
    const auto& known = recordings(selected_);
    if (known.empty())
      for (const auto& m : mic.tone.models) options.push_back({juce::String(m.id), m.name});
    else
      for (const auto& m : known) options.push_back({juce::String(m.id), m.name});
    const auto* recording = cab::recordingOf(mic, 0);
    select_.setTotalCount(std::max(static_cast<int>(options.size()), mic.tone.local ? 0 : mic.tone.catalogModelCount()));
    select_.setOptions(std::move(options));
    select_.setValue(recording != nullptr ? juce::String(recording->id) : juce::String());
    // Fetching one takes an account, as on the card's own picker.
    const bool shut = !mic.tone.local && !services_.session.authenticated();
    select_.setDisabledLook(shut);
    select_.setInterceptsMouseClicks(!shut, !shut);
  }
  picture_->sync();
  if (getWidth() > 0) layOut(getWidth(), true);
  repaint();
}

void CabLab::setOpen(bool open) {
  open_ = open;
  services_.prefs.setBool(kOpen, open);
  sync();
  if (open) setBlock(ChainItem(block_));
  if (onHeightChanged) onHeightChanged();
}

void CabLab::select(int mic) {
  if (mic == selected_ || mic < 0 || mic >= static_cast<int>(mics_.size())) return;
  flush();
  const int before = heightFor(getWidth());
  selected_ = mic;
  sync();
  if (heightFor(getWidth()) != before && onHeightChanged) onHeightChanged();
}

// Settings
void CabLab::set(int index, const char* param, const juce::var& value) {
  if (index < 0 || index >= static_cast<int>(mics_.size())) return;
  auto& mic = mics_[static_cast<size_t>(index)];
  const juce::String name(param);
  const bool dragged = name == "level" || name == "pan" || name == "delay" || name == "lowCut" || name == "highCut";
  if (name == "level") mic.level = value;
  else if (name == "pan") mic.pan = value;
  else if (name == "delay") mic.delay = value;
  else if (name == "lowCut") mic.lowCut = value;
  else if (name == "highCut") mic.highCut = value;
  else if (name == "invert") mic.invert = value;
  else if (name == "on") mic.on = value;
  else if (name == "solo") mic.solo = value;
  else if (name == "name") mic.name = value.toString();
  else if (name == "position") mic.position = value.toString();

  if (held_.mic >= 0 && (held_.mic != index || held_.param != name)) flush();
  if (dragged && throttle_.pending()) {
    held_ = {index, name, value};
  } else {
    held_ = {};
    services_.chain.setCabMicParam(block_.blockId, index, name, value);
    if (dragged) throttle_.start(kThrottleMs, [this] { flush(); });
  }
  if (!dragged) sync();
  else picture_->repaint();
  analyse(false);
}

void CabLab::flush() {
  throttle_.cancel();
  if (held_.mic < 0) return;
  const auto write = std::exchange(held_, {});
  services_.chain.setCabMicParam(block_.blockId, write.mic, write.param, write.value);
}

// What they add up to
void CabLab::analyse(bool files) {
  if (!open_) return;
  if (analysing_) {
    analyseAgain_ = true;
    filesAgain_ = filesAgain_ || files;
    return;
  }
  if (measured_ == nullptr) files = true;
  analysing_ = true;
  // Decoded here, where the engine may be asked; everything after it is
  // counted elsewhere.
  auto irs = files ? services_.backend.getCabMicIrs(block_.blockId) : std::vector<juce::AudioBuffer<float>>();
  worker_.addJob([self = juce::Component::SafePointer<CabLab>(this), irs = std::move(irs), known = measured_, files, mics = mics_]() mutable {
    auto recordings = files ? cab::measure(std::move(irs)) : known;
    auto response = cab::respond(*recordings, mics);
    juce::MessageManager::callAsync([self, recordings = std::move(recordings), response = std::move(response)]() mutable {
      if (self == nullptr) return;
      self->measured_ = std::move(recordings);
      self->curve_->show(std::move(response));
      self->analysing_ = false;
      if (std::exchange(self->analyseAgain_, false)) self->analyse(std::exchange(self->filesAgain_, false));
    });
  });
}

void CabLab::autoAlign() {
  if (measured_ == nullptr || mics_.size() < 2) return;
  align_.setEnabled(false);
  worker_.addJob([self = juce::Component::SafePointer<CabLab>(this), recordings = measured_, mics = mics_, block = block_.blockId] {
    auto found = cab::align(*recordings, mics);
    juce::MessageManager::callAsync([self, found = std::move(found), block] {
      if (self == nullptr) return;
      self->align_.setEnabled(true);
      if (self->block_.blockId != block || found.moves.size() != self->mics_.size()) {
        if (found.problem.isNotEmpty()) self->services_.toast.show(found.problem);
        return;
      }
      bool moved = false;
      std::vector<std::pair<double, bool>> timings;
      for (size_t i = 0; i < found.moves.size(); ++i) {
        const auto& mic = self->mics_[i];
        timings.emplace_back(found.moves[i].delay, found.moves[i].invert);
        moved = moved || std::abs(found.moves[i].delay - mic.delay) > 0.0005 || found.moves[i].invert != mic.invert;
      }
      self->flush();
      if (moved) self->services_.chain.setCabMicTimings(block, timings);
      self->services_.toast.show(found.problem.isNotEmpty() ? found.problem : moved ? "Microphones aligned" : "Already in step");
    });
  });
}

// Recordings
const std::vector<Model>& CabLab::recordings(int index) {
  static const std::vector<Model> none;
  if (index < 0 || index >= static_cast<int>(mics_.size())) return none;
  const auto& tone = mics_[static_cast<size_t>(index)].tone;
  if (tone.local) {  // it brings them along, the one that plays first
    auto& own = local_[static_cast<size_t>(index)];
    own.clear();
    for (const auto& m : tone.models) own.push_back({m.id, m.name, m.modelUrl, {}});
    std::sort(own.begin(), own.end(), [](const Model& a, const Model& b) { return a.name.compareNatural(b.name) < 0; });
    return own;
  }
  auto& known = catalog_[tone.id];
  if (known.empty() && services_.session.authenticated() && !std::exchange(asked_[tone.id], true)) {
    services_.session.listToneModels(tone.id, tone.format, scope_.wrap([this, id = tone.id](Result<std::vector<Model>> result) {
      if (!result) {
        asked_[id] = false;  // asked again the next time it is wanted
        return;
      }
      catalog_[id] = *result;
      sync();
    }));
  }
  return known;
}

void CabLab::chooseRecording(int mic, const Model& model) {
  if (mic < 0 || mic >= static_cast<int>(mics_.size())) return;
  const auto& own = mics_[static_cast<size_t>(mic)];
  const auto* playing = cab::recordingOf(own, modelOf(mic));
  if (playing != nullptr && playing->id == model.id) return;
  // A place written for the last recording says nothing about this one.
  if (own.position.isNotEmpty()) set(mic, "position", "");
  if (mic == 0) {
    if (onSwitchModel) onSwitchModel(juce::String(model.id));
  } else {
    loadRecording(mic, own.tone, model);
  }
}

void CabLab::loadRecording(int slot, const ToneSummary& summary, const Model& model) {
  const auto load = [this, slot, model](const Tone& tone) {
    services_.session.ensureNativeAuth(scope_.wrap([this, slot, json = tone.withModels({model}).toJson()](const juce::String& error) {
      if (error.isNotEmpty()) return report("Sign in to load another recording.");
      report(services_.chain.loadCabMic(block_.blockId, slot, json));
    }));
  };
  if (summary.local) {
    // The one that plays goes first; the others stay to pick from.
    juce::Array<juce::var> models;
    const auto add = [&](int id, const juce::String& name, const juce::String& url) {
      auto* object = new juce::DynamicObject();
      object->setProperty("id", id);
      object->setProperty("name", name);
      object->setProperty("model_url", url);
      models.add(juce::var(object));
    };
    add(model.id, model.name, model.modelUrl);
    for (const auto& m : summary.models)
      if (m.id != model.id) add(m.id, m.name, m.modelUrl);
    auto* raw = new juce::DynamicObject();
    raw->setProperty("id", summary.id);
    raw->setProperty("title", summary.title);
    raw->setProperty("gear", summary.gear);
    raw->setProperty("format", "ir");
    raw->setProperty("local", true);
    raw->setProperty("models", models);
    report(services_.chain.loadCabMic(block_.blockId, slot, juce::JSON::toString(juce::var(raw), true)));
    return;
  }
  services_.session.getTone(summary.id, scope_.wrap([this, load](Result<Tone> tone) {
    if (!tone) return report("Could not load the recording: " + tone.error);
    load(*tone);
  }));
}

void CabLab::report(const juce::String& error) {
  if (error.isNotEmpty()) services_.toast.show(error);
}

// Adding
void CabLab::addFromTone() { services_.loadFlow.selectMic(block_.blockId, -1); }

// The next one none of the mics plays.
void CabLab::addAnotherRecording() {
  const auto& known = recordings(0);
  const auto& tone = mics_.front().tone;
  for (const auto& model : known) {
    const bool taken = std::any_of(mics_.begin(), mics_.end(), [&, i = 0](const CabMicState& mic) mutable {
      const auto* playing = cab::recordingOf(mic, modelOf(i++));
      return mic.tone.id == tone.id && playing != nullptr && playing->id == model.id;
    });
    if (!taken) return loadRecording(-1, tone, model);
  }
  report(known.empty() ? "The recordings of this tone are not here yet." : "Every recording of this tone is in use.");
}

void CabLab::addFile(const juce::File& file) { report(services_.chain.loadCabMicFile(block_.blockId, -1, file)); }

void CabLab::pickFile(int slot) {
  if (chooser_ != nullptr) return;
  chooser_ = std::make_unique<juce::FileChooser>("Load an impulse response", juce::File{}, "*.wav");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [self = juce::Component::SafePointer<CabLab>(this), slot](const juce::FileChooser& chooser) {
                          if (self == nullptr) return;
                          // It is the caller: gone once this has unwound.
                          self->later([](CabLab& lab) { lab.chooser_.reset(); });
                          const auto file = chooser.getResult();
                          if (file != juce::File{}) self->report(self->services_.chain.loadCabMicFile(self->block_.blockId, slot, file));
                        });
}

void CabLab::showAddMenu() {
  std::vector<ContextMenu::Item> items;
  if (recordings(0).size() > 1 || mics_.front().tone.catalogModelCount() > 1)
    items.push_back({"Same cabinet", Icon::Copy, help::Key::cabFromSame, [this] { later([](CabLab& lab) { lab.addAnotherRecording(); }); }});
  items.push_back({"From a tone", Icon::Search, help::Key::cabFromTone, [this] { later([](CabLab& lab) { lab.addFromTone(); }); }});
  items.push_back({"From a file", Icon::File, help::Key::cabFromFile, [this] { later([](CabLab& lab) { lab.pickFile(-1); }); }});
  menu_ = std::make_unique<ContextMenu>(std::move(items));
  menu_->open(add_, Popover::Align::right, 6);
}

void CabLab::showSwapMenu() {
  std::vector<ContextMenu::Item> items;
  items.push_back({"From a tone", Icon::Search, help::Key::cabFromTone, [this] {
                     later([](CabLab& lab) { lab.services_.loadFlow.selectMic(lab.block_.blockId, lab.selected_); });
                   }});
  items.push_back({"From a file", Icon::File, help::Key::cabFromFile, [this] { later([](CabLab& lab) { lab.pickFile(lab.selected_); }); }});
  menu_ = std::make_unique<ContextMenu>(std::move(items));
  menu_->open(swap_, Popover::Align::right, 6);
}

void CabLab::showPlaceMenu() {
  std::vector<ContextMenu::Item> items;
  for (const auto& place : cab::namedPlaces())
    items.push_back({place.name, std::nullopt, help::Key::cabMicPlace, [this, name = juce::String(place.name)] { set(selected_, "position", name); }});
  if (mics_[static_cast<size_t>(selected_)].position.isNotEmpty())
    items.push_back({"As recorded", std::nullopt, help::Key::cabMicPlace, [this] { set(selected_, "position", ""); }});
  menu_ = std::make_unique<ContextMenu>(std::move(items));
  menu_->open(*place_, Popover::Align::left, 6);
}

juce::Component* CabLab::pictureForTests() const { return picture_.get(); }
juce::Point<float> CabLab::micCentreForTests(int mic) const { return picture_->centreOf(mic); }

bool CabLab::isInterestedInFileDrag(const juce::StringArray& files) {
  return files.size() == 1 && files[0].endsWithIgnoreCase(".wav") && static_cast<int>(mics_.size()) < kMaxCabMics;
}

void CabLab::filesDropped(const juce::StringArray& files, int, int) {
  if (!files.isEmpty()) addFile(juce::File(files[0]));
}

// Layout
int CabLab::heightFor(int width) { return layOut(width, false); }

void CabLab::resized() {
  if (getWidth() > 0) layOut(getWidth(), true);
}

int CabLab::layOut(int width, bool place) {
  const int inner = juce::jmax(1, width - 2 * kPad);
  if (place) {
    const auto bar = juce::Rectangle<int>(kPad, 0, inner, kBar);
    title_.setTopLeftPosition(bar.getX() - 4, bar.getCentreY() - title_.getHeight() / 2);
    add_.setTopLeftPosition(bar.getRight() - add_.getWidth(), bar.getCentreY() - add_.getHeight() / 2);
    align_.setTopLeftPosition(add_.getX() - 6 - align_.getWidth(), bar.getCentreY() - align_.getHeight() / 2);
  }
  if (!open_) return kBar;

  int y = kBar;
  const auto row = [&](juce::Component& c, int height, int gap) {
    if (place) c.setBounds(kPad, y, inner, height);
    y += height + gap;
  };
  row(*picture_, pictureHeight(inner), kGap);
  row(*curve_, kCurve, kGap - 4);
  bool rows = false;
  for (size_t i = 0; i < mics_.size() && i < rows_.size(); ++i)
    if (rows_[i]->isVisible()) {
      row(*rows_[i], kRow, 0);
      rows = true;
    }
  if (rows) y += kGap;

  bandTop_ = y;
  if (place) detail_.setBounds(kPad, y, inner, juce::jmax(0, getHeight() - y));
  int dy = 0;
  {
    auto top = juce::Rectangle<int>(0, dy, inner, kField);
    if (remove_.isVisible()) {
      const auto spot = top.removeFromRight(remove_.getWidth());
      if (place) remove_.setCentrePosition(spot.getCentre());
      top.removeFromRight(6);
    }
    const int half = (top.getWidth() - 8) / 2;
    if (place) {
      place_->setBounds(top.removeFromRight(half));
      top.removeFromRight(8);
      name_.setBounds(top);
    }
    dy += kField + kGap;
  }
  if (select_.isVisible()) {
    auto line = juce::Rectangle<int>(0, dy, inner, ModelSelect::kHeight);
    if (place) {
      swap_.setCentrePosition(line.removeFromRight(swap_.getWidth()).getCentre());
      line.removeFromRight(6);
      select_.setBounds(line);
    }
    dy += ModelSelect::kHeight + kGap;
  }
  if (place) {
    std::vector<Knob*> knobs;
    for (auto* knob : {&pan_, &delay_, &lowCut_, &highCut_})
      if (knob->isVisible()) knobs.push_back(knob);
    for (size_t i = 0; i < knobs.size(); ++i)
      knobs[i]->setTopLeftPosition(juce::roundToInt(static_cast<float>(inner) * (static_cast<float>(i) + 0.5f) / static_cast<float>(knobs.size())) - knobs[i]->getWidth() / 2, dy);
  }
  y += dy + kKnobs;
  bandBottom_ = y;
  return y;
}

void CabLab::paint(juce::Graphics& g) {
  paint::hairlineH(g, 0, static_cast<float>(getWidth()), 0, theme::kWhite.withAlpha(0.08f));
  if (!open_) return;
  // What the knobs stand at, always: numbers are how a mic setup is written down.
  const auto& mic = mics_[static_cast<size_t>(selected_)];
  const auto value = [&](const Knob& knob, const juce::String& text) {
    if (!knob.isVisible()) return;
    const int x = detail_.getX() + knob.getX() + knob.getWidth() / 2;
    paint::text(g, text, {x - 40, bandBottom_ - 32, 80, 14}, Fonts::mono(11.0f), theme::kMuted, juce::Justification::centred);
  };
  value(pan_, cab::pan().format(mic.pan));
  value(delay_, mic.delay <= 0.0 ? juce::String("0 ms") : labels::toFixed(mic.delay, 2) + " ms");
  if (delay_.isVisible() && mic.delay > 0.0)  // and as a distance, which is how a mic is moved
    paint::text(g, cab::distance(mic.delay), {detail_.getX() + delay_.getX() + delay_.getWidth() / 2 - 40, bandBottom_ - 18, 80, 14},
                Fonts::mono(11.0f), theme::kGray, juce::Justification::centred);
  value(lowCut_, cab::lowCutHz().format(cab::lowCutHz().fromDisplay(mic.lowCut)));
  value(highCut_, cab::highCutHz().format(cab::highCutHz().fromDisplay(mic.highCut)));
}

}  // namespace t3k::ui
