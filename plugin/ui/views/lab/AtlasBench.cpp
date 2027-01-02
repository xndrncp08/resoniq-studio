// Atlas: the captures and cabinets that are here, each a light on the glass.
// Those that sound alike lie close together, and one square is a difference
// that is clearly heard. Pick one to see what it is like and what goes with
// it, and hear it in the rig.
#include "Benches.h"

#include "core/AsyncScope.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/Tween.h"
#include "services/Atlas.h"
#include "widgets/Accessible.h"

namespace t3k::ui::lab {

namespace {

using Kind = Atlas::Kind;
using InRig = Atlas::InRig;

constexpr int kNear = 4;

juce::String gearName(const Atlas::Held& held) {
  if (held.cabinet) return "Cabinet";
  if (held.gear == "pedal") return "Pedal";
  if (held.gear == "amp") return "Amp";
  if (held.gear == "amp-cab") return "Amp and cabinet";
  return "Capture";
}

class Sky : public Glass {
public:
  std::function<void()> onHear;  // the picked one

  explicit Sky(Atlas& atlas) : atlas_(atlas) {
    setTitle("The map");
    setHelpText(help::text(help::Key::atlasMap));
    setWantsKeyboardFocus(true);
  }

  // Something about it changed: the places, the one picked, the rig.
  void refresh() {
    const auto& map = atlas_.map();
    juce::String key;
    key << static_cast<int>(atlas_.kind()) << ' ' << static_cast<int>(map.places.size()) << ' ' << glass().toString();
    for (const auto& p : map.places) key << ' ' << juce::roundToInt(p.x * 100.0f) << ',' << juce::roundToInt(p.y * 100.0f);
    if (key != key_) {
      key_ = key;
      arrange();
    }
    near_ = atlas_.near(atlas_.picked(), kNear);
    letter();
    if (std::exchange(picked_, atlas_.picked()) != atlas_.picked()) a11y::valueChanged(*this);
    repaintPicture();
  }
  void placed() override { refresh(); }

  void mouseMove(const juce::MouseEvent& e) override { hover(at(e.position)); }
  void mouseExit(const juce::MouseEvent&) override { hover({}); }
  void mouseDown(const juce::MouseEvent& e) override {
    if (const auto id = at(e.position); id.isNotEmpty()) atlas_.pick(id);
  }
  void mouseDoubleClick(const juce::MouseEvent& e) override {
    if (at(e.position).isNotEmpty() && onHear) onHear();
  }
  bool keyPressed(const juce::KeyPress& key) override {
    if (key.isKeyCode(juce::KeyPress::returnKey) && atlas_.picked().isNotEmpty()) {
      if (onHear) onHear();
      return true;
    }
    if (key.isKeyCode(juce::KeyPress::leftKey)) return step({-1.0f, 0.0f});
    if (key.isKeyCode(juce::KeyPress::rightKey)) return step({1.0f, 0.0f});
    if (key.isKeyCode(juce::KeyPress::upKey)) return step({0.0f, -1.0f});
    if (key.isKeyCode(juce::KeyPress::downKey)) return step({0.0f, 1.0f});
    return false;
  }
  void focusGained(FocusChangeType) override { repaintPicture(); }
  void focusLost(FocusChangeType) override { repaintPicture(); }

  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
    a11y::Spec spec;
    spec.role = juce::AccessibilityRole::slider;
    spec.value = [this] {
      const auto id = atlas_.picked();
      if (id.isEmpty()) return juce::String("nothing picked");
      const auto like = atlas_.character(id);
      return atlas_.name(id) + (like.isEmpty() ? "" : ", " + like);
    };
    spec.help = a11y::fixed("The arrow keys go to the next one that way. Return hears it.");
    return a11y::handler(*this, std::move(spec));
  }

private:
  struct Star {
    juce::String id;
    juce::Point<float> from, to;
    juce::Rectangle<float> label;  // empty when there is no room for one
  };

  juce::Point<float> placeOf(const Star& s) const { return s.from + (s.to - s.from) * travel_.value(); }
  juce::Rectangle<float> area() const { return glass().reduced(1).toFloat().withZeroOrigin(); }
  const Star* find(const juce::String& id) const {
    const auto it = std::find_if(stars_.begin(), stars_.end(), [&](const Star& s) { return s.id == id; });
    return it != stars_.end() ? &*it : nullptr;
  }

  // Fits all of them in, with the same measure both ways so that a distance
  // means the same in every direction. They travel to where they belong now.
  void arrange() {
    const auto& map = atlas_.map();
    const auto room = area().reduced(area().getWidth() * 0.10f, area().getHeight() < 260.0f ? 30.0f : 52.0f);
    std::vector<Star> stars;
    float unit = 0.0f;
    juce::Point<float> middle;
    if (!map.places.empty() && room.getWidth() > 10.0f && room.getHeight() > 10.0f) {
      juce::Rectangle<float> all(map.places.front().x, map.places.front().y, 0.0f, 0.0f);
      for (const auto& p : map.places) all = all.getUnion({p.x, p.y, 0.001f, 0.001f});
      unit = std::min({110.0f, room.getWidth() / std::max(0.01f, all.getWidth()), room.getHeight() / std::max(0.01f, all.getHeight())});
      middle = all.getCentre();
      for (const auto& p : map.places) {
        const juce::Point<float> to(room.getCentreX() + (p.x - middle.x) * unit, room.getCentreY() - (p.y - middle.y) * unit);
        const auto* was = find(p.id);
        stars.push_back({p.id, was != nullptr ? placeOf(*was) : to, to, {}});
      }
    }
    stars_ = std::move(stars);
    scale(room, unit, middle);
    travel_.snap(0.0f);
    travel_.animateTo(1.0f, 220);
  }

  // One square is one clear difference; the strong lines cross where the
  // average of them all would lie.
  void scale(juce::Rectangle<float> room, float unit, juce::Point<float> middle) {
    std::vector<Mark> across, up;
    if (unit > 0.0f) {
      const float each = unit >= 12.0f ? unit : unit * 5.0f;
      squares_ = unit >= 12.0f ? 1 : 5;
      const float x0 = room.getCentreX() - middle.x * unit, y0 = room.getCentreY() + middle.y * unit;
      for (float x = x0 - std::floor(x0 / each) * each; x < area().getWidth(); x += each) across.push_back({x / area().getWidth(), {}, std::abs(x - x0) < 0.5f});
      for (float y = y0 - std::floor(y0 / each) * each; y < area().getHeight(); y += each) up.push_back({1.0f - y / area().getHeight(), {}, std::abs(y - y0) < 0.5f});
    }
    if (scales_) return;
    const juce::ScopedValueSetter<bool> once(scales_, true);  // setting them places the glass again
    setScales(std::move(across), std::move(up));
  }

  // The names, the important ones first, where they cover nothing.
  void letter() {
    std::vector<juce::Rectangle<float>> taken;
    for (const auto& s : stars_) taken.push_back(juce::Rectangle<float>(9.0f, 9.0f).withCentre(s.to));
    const auto font = Fonts::sans(11.5f);
    const auto place = [&](Star& s, bool must) {
      if (!s.label.isEmpty()) return;
      const float w = std::min(170.0f, Fonts::width(font, atlas_.name(s.id)) + 3.0f);
      const juce::Rectangle<float> spots[] = {{s.to.x + 12.0f, s.to.y - 8.0f, w, 16.0f}, {s.to.x - 12.0f - w, s.to.y - 8.0f, w, 16.0f}, {s.to.x - w / 2, s.to.y - 27.0f, w, 16.0f}, {s.to.x - w / 2, s.to.y + 11.0f, w, 16.0f}};
      for (const auto& spot : spots) {
        if (!area().reduced(6.0f).contains(spot)) continue;
        if (std::any_of(taken.begin(), taken.end(), [&](const auto& t) { return t.intersects(spot.expanded(3.0f, 0.0f)); })) continue;
        s.label = spot;
        taken.push_back(spot);
        return;
      }
      if (must) taken.push_back(s.label = spots[0].constrainedWithin(area().reduced(6.0f)));
    };
    for (auto& s : stars_) s.label = {};
    for (auto& s : stars_)
      if (s.id == atlas_.picked()) place(s, true);
    for (const auto& w : words()) taken.push_back(w.second);
    if (stars_.size() > 1) taken.push_back(area().reduced(14.0f, 9.0f).removeFromBottom(15.0f).removeFromRight(180.0f));
    for (auto& s : stars_)
      if (atlas_.inRig(s.id) != InRig::no) place(s, false);
    for (const auto& n : near_)
      for (auto& s : stars_)
        if (s.id == n.id) place(s, false);
    for (auto& s : stars_) place(s, false);
  }

  juce::String at(juce::Point<float> where) const {
    where -= glass().reduced(1).getPosition().toFloat();
    const Star* best = nullptr;
    float least = 16.0f;
    for (const auto& s : stars_)
      if (const float d = s.label.contains(where) ? 0.0f : s.to.getDistanceFrom(where); d < least) {
        least = d;
        best = &s;
      }
    return best != nullptr ? best->id : juce::String();
  }
  void hover(const juce::String& id) {
    if (std::exchange(hovered_, id) == id) return;
    setMouseCursor(id.isEmpty() ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    repaintPicture();
  }

  // The closest one that lies more that way than aside.
  bool step(juce::Point<float> way) {
    if (stars_.empty()) return false;
    const auto* here = find(atlas_.picked());
    const Star* best = here == nullptr ? &stars_.front() : nullptr;
    float least = 1.0e9f;
    if (here != nullptr)
      for (const auto& s : stars_) {
        const auto d = s.to - here->to;
        const float along = d.x * way.x + d.y * way.y, aside = std::abs(d.x * way.y) + std::abs(d.y * way.x);
        if (&s == here || along <= 0.5f || aside > 1.5f * along) continue;
        if (const float far = along + 2.0f * aside; far < least) {
          least = far;
          best = &s;
        }
      }
    if (best != nullptr) atlas_.pick(juce::String(best->id));
    return true;
  }

  // What lies which way, in the corners and along the foot.
  std::vector<std::pair<juce::String, juce::Rectangle<float>>> words() const {
    if (stars_.size() < 3) return {};
    const auto font = Fonts::sans(11.0f);
    const auto& map = atlas_.map();
    const auto box = area().reduced(14.0f, 9.0f);
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> all;
    const auto add = [&](const juce::String& text, juce::Point<float> at, juce::Justification where) {
      if (text.isEmpty()) return;
      const float w = std::min(box.getWidth() * 0.45f, Fonts::width(font, text) + 3.0f);
      auto spot = where.appliedToRectangle(juce::Rectangle<float>(w, 15.0f), juce::Rectangle<float>(at, at)).constrainedWithin(box);
      // Beside the line across when a light is in the way.
      if (at.y == box.getCentreY())
        for (const float aside : {0.0f, -18.0f, 18.0f, -36.0f, 36.0f, -54.0f, 54.0f}) {
          const auto tried = spot.translated(0.0f, aside);
          if (!box.contains(tried)) continue;
          if (std::any_of(stars_.begin(), stars_.end(), [&](const Star& s) { return tried.expanded(8.0f).contains(s.to) || (s.id == atlas_.picked() && tried.intersects(s.label)); })) continue;
          spot = tried;
          break;
        }
      all.push_back({text, spot});
    };
    const auto left = juce::String::fromUTF8("\xe2\x86\x90 "), right = juce::String::fromUTF8(" \xe2\x86\x92");
    const auto up = juce::String::fromUTF8("\xe2\x86\x91 "), down = juce::String::fromUTF8("\xe2\x86\x93 ");
    if (map.x.low.isNotEmpty()) add(left + map.x.low, {box.getX(), box.getCentreY()}, juce::Justification::centredLeft);
    if (map.x.high.isNotEmpty()) add(map.x.high + right, {box.getRight(), box.getCentreY()}, juce::Justification::centredRight);
    if (map.y.high.isNotEmpty()) add(up + map.y.high, {box.getCentreX(), box.getY()}, juce::Justification::centredTop);
    if (map.y.low.isNotEmpty()) add(down + map.y.low, {box.getCentreX(), box.getBottom()}, juce::Justification::centredBottom);
    return all;
  }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> box) override {
    const bool cabinets = atlas_.kind() == Kind::cabinets;
    if (stars_.empty()) {
      if (atlas_.looking()) return atRest(g, box, "Looking", "Through your rig, your presets and your folders");
      if (atlas_.measuring()) return atRest(g, box, "Listening to them", "The first one appears in a moment");
      return atRest(g, box, cabinets ? "No cabinets yet" : "No captures yet", "Put one in the rig, save it in a preset, or add a folder of your own");
    }
    for (const auto& [text, where] : words()) paint::text(g, text, where.toNearestInt(), Fonts::sans(11.0f), theme::kMuted);
    if (stars_.size() > 1)
      paint::text(g, squares_ == 1 ? "1 difference per square" : "5 differences per square", box.reduced(14.0f, 9.0f).removeFromBottom(15.0f).toNearestInt(), Fonts::sans(11.0f), theme::kSubtle,
                  juce::Justification::centredRight);
    if (const auto* picked = find(atlas_.picked()))
      for (const auto& n : near_)
        if (const auto* s = find(n.id)) {
          g.setColour(theme::kTitanium.withAlpha(juce::jlimit(0.14f, 0.55f, 0.6f - 0.06f * n.distance)));
          const juce::Line<float> way(placeOf(*picked), placeOf(*s));
          if (way.getLength() > 24.0f) g.drawLine(way.withShortenedStart(11.0f).withShortenedEnd(6.0f), 1.0f);
        }
    for (const auto& s : stars_) {
      const auto p = placeOf(s);
      const bool picked = s.id == atlas_.picked(), hovered = s.id == hovered_, playing = atlas_.inRig(s.id) != InRig::no;
      const float r = playing ? 4.5f : 3.5f;
      if (playing) {
        g.setGradientFill(juce::ColourGradient(theme::kAmber.withAlpha(0.45f), p, theme::kAmber.withAlpha(0.0f), p.translated(0.0f, 17.0f), true));
        g.fillEllipse(juce::Rectangle<float>(34.0f, 34.0f).withCentre(p));
      }
      g.setColour(playing ? theme::kAmber : picked || hovered ? theme::kWhite : theme::kTitanium);
      g.fillEllipse(juce::Rectangle<float>(2 * r, 2 * r).withCentre(p));
      if (picked) {
        g.setColour(theme::kWhite);
        g.drawEllipse(juce::Rectangle<float>(20.0f, 20.0f).withCentre(p), 1.3f);
      }
      if (s.label.isEmpty() || travel_.value() < 1.0f) continue;
      g.setColour(juce::Colour(0xff0c0b0a).withAlpha(0.8f));  // a line may pass behind it
      g.fillRoundedRectangle(s.label, 3.0f);
      paint::text(g, atlas_.name(s.id), s.label.toNearestInt(), Fonts::sans(11.5f), picked || hovered ? theme::kWhite : playing ? theme::kAmber : theme::kMuted);
    }
    // A name there was no room for, while it is pointed at.
    if (const auto* s = find(hovered_); s != nullptr && s->label.isEmpty()) {
      const auto font = Fonts::sans(11.5f);
      const auto patch = juce::Rectangle<float>(s->to.x + 12.0f, s->to.y - 11.0f, std::min(240.0f, Fonts::width(font, atlas_.name(s->id)) + 15.0f), 22.0f).constrainedWithin(box.reduced(4.0f));
      g.setColour(juce::Colour(0xff050505));
      g.fillRoundedRectangle(patch, 4.0f);
      paint::text(g, atlas_.name(s->id), patch.reduced(6.0f, 0.0f).toNearestInt(), font, theme::kWhite);
    }
    if (hasKeyboardFocus(false)) paint::border(g, box, 5.0f, theme::kAmber.withAlpha(0.5f));
  }

  Atlas& atlas_;
  std::vector<Star> stars_;
  std::vector<resoniq::ToneAtlas::Neighbour> near_;
  juce::String key_, picked_, hovered_;
  int squares_ = 1;
  bool scales_ = false;
  Tween travel_{*this, [this](float) { repaintPicture(); }, 1.0f};
};

// Which map, how far it has got, and whose folders it covers.
class MapModule : public Module {
public:
  Key captures{"Captures", help::Key::atlasCaptures}, cabinets{"Cabinets", help::Key::atlasCabinets};
  Key stop{"Stop", help::Key::atlasStop}, folders{"Folders", help::Key::atlasFolders, Key::Glyph::menu};

  MapModule() : Module("Map") {
    for (auto* k : {&captures, &cabinets, &stop, &folders}) addAndMakeVisible(k);
    captures.setToggleable(true);
    cabinets.setToggleable(true);
  }
  void show(const juce::String& text, std::optional<float> progress) {
    if (std::exchange(text_, text) == text && progress_ == progress) return;
    progress_ = progress;
    repaint();
  }
  int bodyHeight(int) override { return 2 * Key::kHeight + 12; }
  void resized() override {
    auto area = body();
    auto row = area.removeFromTop(Key::kHeight);
    captures.setBounds(row.removeFromLeft((row.getWidth() - 4) / 2));
    row.removeFromLeft(4);
    cabinets.setBounds(row);
    area.removeFromTop(12);
    folders.setBounds(area.removeFromRight(folders.idealWidth()));
    area.removeFromRight(6);
    if (stop.isVisible()) stop.setBounds(area.removeFromRight(stop.idealWidth()));
    area.removeFromRight(8);
    line_ = area;
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    paint::text(g, text_, progress_ ? line_.withTrimmedBottom(6) : line_, Fonts::sans(12.0f), theme::kMuted);
    if (!progress_) return;
    const auto bar = line_.toFloat().removeFromBottom(3.0f);
    g.setColour(theme::kWhite.withAlpha(0.12f));
    g.fillRoundedRectangle(bar, 1.5f);
    g.setColour(theme::kWhite.withAlpha(0.75f));
    g.fillRoundedRectangle(bar.withWidth(std::max(3.0f, bar.getWidth() * *progress_)), 1.5f);
  }

private:
  juce::Rectangle<int> line_;
  juce::String text_;
  std::optional<float> progress_;
};

// The picked one: its names, what it is like, and its curve.
class ToneModule : public Module {
public:
  static constexpr int kCurve = 78;
  explicit ToneModule(Atlas& atlas) : Module("Tone"), atlas_(atlas) {}

  void refresh() {
    const auto* held = atlas_.find(atlas_.picked());
    if (held == nullptr) return;
    setNote(gearName(*held));
    title_ = held->title;
    juce::StringArray more;
    if (held->capture.isNotEmpty() && held->capture != held->title) more.add(held->capture);
    if (held->place.isNotEmpty()) more.add("in " + held->place);
    more_ = more.joinIntoString(", ");
    like_ = atlas_.character(held->id);
    if (like_.isNotEmpty()) like_ = like_.substring(0, 1).toUpperCase() + like_.substring(1);
    heightChanged();
    repaint();
  }
  int bodyHeight(int) override { return 19 + (more_.isEmpty() ? 0 : 17) + (like_.isEmpty() ? 0 : 19) + 6 + kCurve; }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    paint::text(g, title_, area.removeFromTop(19), Fonts::sans(14.0f), theme::kWhite);
    if (more_.isNotEmpty()) paint::text(g, more_, area.removeFromTop(17), Fonts::sans(12.0f), theme::kMuted);
    if (like_.isNotEmpty()) paint::text(g, like_, area.removeFromTop(19), Fonts::sans(12.5f), theme::kTitanium);
    area.removeFromTop(6);
    const auto box = area.removeFromTop(kCurve).toFloat();
    paintGlass(g, box);
    const auto* f = atlas_.features(atlas_.picked());
    if (f == nullptr) return;
    const auto glass = box.reduced(3.0f, 4.0f);
    // 50 Hz to 16 kHz, 24 dB down from the top of it.
    const auto x = [&](double hz) { return glass.getX() + static_cast<float>(std::log2(hz / 50.0) / std::log2(320.0)) * glass.getWidth(); };
    const auto y = [&](float db) { return glass.getBottom() - 12.0f - juce::jlimit(0.0f, 1.0f, (db + 24.0f) / 36.0f) * (glass.getHeight() - 14.0f); };
    const auto font = Fonts::mono(8.0f);
    for (const auto& [hz, name] : {std::pair{100.0, "100"}, {1000.0, "1k"}, {10000.0, "10k"}}) {
      g.setColour(theme::kWhite.withAlpha(0.08f));
      g.fillRect(juce::Rectangle<float>(x(hz) - 0.5f, glass.getY(), 1.0f, glass.getHeight() - 11.0f));
      paint::text(g, name, juce::Rectangle<float>(x(hz) - 14.0f, glass.getBottom() - 10.0f, 28.0f, 10.0f).toNearestInt(), font, theme::kSubtle, juce::Justification::centred);
    }
    g.setColour(theme::kWhite.withAlpha(0.08f));
    g.fillRect(juce::Rectangle<float>(glass.getX(), y(0.0f), glass.getWidth(), 1.0f));
    juce::Path curve;
    bool started = false;
    for (int i = 0; i < resoniq::kNumThirds; ++i) {
      const double hz = resoniq::thirdHz(i);
      if (hz < 48.0 || hz > 16500.0) continue;
      const juce::Point<float> p(x(hz), y(f->responseDb[static_cast<size_t>(i)]));
      if (std::exchange(started, true)) curve.lineTo(p);
      else curve.startNewSubPath(p);
    }
    trace(g, curve, theme::kWhite, 1.3f, 0.10f);
  }

private:
  Atlas& atlas_;
  juce::String title_, more_, like_;
};

// Lines to press, each with a lamp that says whether the rig plays it.
class RowsModule : public Module {
public:
  std::function<void(const juce::String&)> onPress;
  struct Line {
    juce::String id, name, figure, why;
    bool lit = false, enabled = true;
  };
  RowsModule(const juce::String& name, help::Key hint) : Module(name), hint_(hint) {}

  void show(const std::vector<Line>& lines) {
    // The rows stay and take new words: one of them may be what was pressed.
    while (rows_.size() < lines.size()) {
      auto row = std::make_unique<LampRow>("", "", hint_);
      row->onClick = [this, i = rows_.size()] {
        const auto id = ids_[static_cast<int>(i)];
        if (onPress) onPress(id);
      };
      addAndMakeVisible(*row);
      rows_.push_back(std::move(row));
    }
    ids_.clear();
    for (size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->setVisible(i < lines.size());
      if (i >= lines.size()) continue;
      const auto& l = lines[i];
      ids_.add(l.id);
      rows_[i]->setName(l.name);
      rows_[i]->setFigure(l.figure);
      rows_[i]->setLit(l.lit);
      rows_[i]->setEnabled(l.enabled);
      // Why, for whoever points at it.
      rows_[i]->setHelpText(help::text(hint_) + " " + l.why);
    }
    heightChanged();
    resized();
  }
  int bodyHeight(int) override { return ids_.size() * LampRow::kHeight; }
  void resized() override {
    auto area = body();
    for (auto& r : rows_) r->setBounds(area.removeFromTop(LampRow::kHeight));
  }

private:
  const help::Key hint_;
  juce::StringArray ids_;
  std::vector<std::unique_ptr<LampRow>> rows_;
};

class AtlasFoot : public juce::Component {
public:
  MainKey main{"Hear", help::Key::atlasHear};
  Key back{"Back", help::Key::atlasBack};
  AtlasFoot() {
    addAndMakeVisible(main);
    addAndMakeVisible(back);
  }
  void resized() override {
    auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), MainKey::kHeight);
    back.setBounds(row.removeFromRight(70));
    row.removeFromRight(6);
    main.setBounds(row);
  }
};

class AtlasBench : public Bench, private ChainStore::Listener {
public:
  explicit AtlasBench(Services& services) : Bench(services), atlas_(model(services)), sky_(atlas_), tone_(atlas_) {
    setGlass(sky_);
    for (Module* m : std::initializer_list<Module*>{&map_, &tone_, &near_, &with_}) addModule(*m);
    setFooter(foot_, 50);
    map_.captures.onClick = [this] { atlas_.setKind(Kind::captures); };
    map_.cabinets.onClick = [this] { atlas_.setKind(Kind::cabinets); };
    map_.stop.onClick = [this] { atlas_.measuring() || atlas_.looking() ? atlas_.stop() : atlas_.goOn(); };
    map_.folders.onClick = [this] { openFolders(); };
    near_.onPress = [this](const juce::String& id) { atlas_.pick(id); };
    with_.onPress = [this](const juce::String& id) { atlas_.hear(id); };
    sky_.onHear = foot_.main.onClick = [this] { act(); };
    foot_.back.onClick = [this] { atlas_.back(); };
    services_.chain.addListener(this);
    atlas_.attend([this] { refresh(); });
    refresh();
  }
  ~AtlasBench() override {
    services_.chain.removeListener(this);
    atlas_.leave();
  }

  bool keyPressed(const juce::KeyPress& key) override {
    if (!key.isKeyCode(juce::KeyPress::escapeKey) || !foot_.back.isEnabled()) return false;
    atlas_.back();
    return true;
  }

private:
  static Atlas& model(Services& services) {
    if (services.lab.atlas == nullptr) services.lab.atlas = std::make_unique<Atlas>(services);
    return *services.lab.atlas;
  }
  void chainChanged(const ChainState&) override { refresh(); }

  void act() {
    const auto id = atlas_.picked();
    const auto now = atlas_.inRig(id);
    if (now == InRig::no) atlas_.hear(id);
    else if (now == InRig::trying && atlas_.keep()) services_.toast.show("Kept in the rig");
  }

  void refresh() {
    const auto id = atlas_.picked();
    const auto* held = atlas_.find(id);
    const bool cabinets = atlas_.kind() == Kind::cabinets;
    map_.captures.setLit(!cabinets);
    map_.cabinets.setLit(cabinets);
    const int left = atlas_.toMeasure() - atlas_.measured(), here = static_cast<int>(atlas_.map().places.size());
    const bool busy = atlas_.measuring() || atlas_.looking();
    map_.stop.setVisible(busy || left > 0);
    map_.stop.setLabel(busy ? "Stop" : "Go on");
    map_.resized();
    if (atlas_.looking()) map_.show("Looking", {});
    else if (left > 0) map_.show((busy ? "Measuring " : "") + juce::String(atlas_.measured() + (busy ? 1 : 0)) + " of " + juce::String(atlas_.toMeasure()), static_cast<float>(atlas_.measured()) / static_cast<float>(atlas_.toMeasure()));
    else if (here == 0 && atlas_.unreadable() == 0) map_.show({}, {});
    else map_.show(juce::String(here) + (cabinets ? (here == 1 ? " cabinet" : " cabinets") : (here == 1 ? " capture" : " captures")) + (atlas_.unreadable() > 0 ? ", " + juce::String(atlas_.unreadable()) + " unreadable" : ""), {});

    showModule(tone_, held != nullptr);
    tone_.refresh();
    std::vector<RowsModule::Line> lines;
    for (const auto& n : atlas_.near(id, kNear)) lines.push_back({n.id, atlas_.name(n.id), juce::String(n.distance, 1), n.reason + ".", atlas_.inRig(n.id) != InRig::no, true});
    showModule(near_, !lines.empty());
    near_.show(lines);
    lines.clear();
    // A cabinet is heard behind the amp of the rig, so this has to be that one.
    const bool ready = atlas_.inRig(id) == InRig::part;
    for (const auto& c : atlas_.cabinetsFor(id, kNear))
      lines.push_back({c.id, atlas_.name(c.id), c.missDb < 0.05f ? juce::String("fits") : juce::String(c.missDb, 1) + " dB off", c.reason + ".", atlas_.inRig(c.id) != InRig::no, ready});
    showModule(with_, !lines.empty());
    with_.setNote(ready ? "" : "once it is in the rig");
    with_.show(lines);

    const auto now = atlas_.inRig(id);
    const bool trying = services_.chain.state().auditionBlock() != nullptr || now == InRig::coming;
    foot_.main.setLabel(now == InRig::part ? "In the rig" : now == InRig::trying ? "Keep" : now == InRig::coming ? "Loading" : "Hear");
    foot_.main.setEnabled(held != nullptr && (now == InRig::no || now == InRig::trying));
    foot_.back.setEnabled(trying);
    if (const auto& problem = atlas_.problem(); problem != told_) {
      told_ = problem;
      if (problem.isNotEmpty()) services_.toast.show(problem);
    }
    sky_.refresh();
  }

  void openFolders() {
    std::vector<MenuHolder::Item> items{{"Add a folder", [this] { chooseFolder(); }}};
    for (const auto& path : atlas_.folders()) items.push_back({"Leave out " + juce::File(path).getFileName(), [this, path] { atlas_.removeFolder(path); }});
    menu_.open(map_.folders, items, help::Key::atlasFolders);
  }
  void chooseFolder() {
    chooser_ = std::make_unique<juce::FileChooser>("Choose a folder of captures or cabinets");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, scope_.wrap([this](const juce::FileChooser& chosen) {
      if (const auto folder = chosen.getResult(); folder != juce::File()) atlas_.addFolder(folder);
    }));
  }

  Atlas& atlas_;
  Sky sky_;
  MapModule map_;
  ToneModule tone_;
  RowsModule near_{"Near", help::Key::atlasNear}, with_{"Goes with", help::Key::atlasWith};
  AtlasFoot foot_;
  MenuHolder menu_;
  AsyncScope scope_;
  std::unique_ptr<juce::FileChooser> chooser_;
  juce::String told_;
};

}  // namespace

std::unique_ptr<Bench> makeAtlasBench(Services& services) { return std::make_unique<AtlasBench>(services); }

}  // namespace t3k::ui::lab
