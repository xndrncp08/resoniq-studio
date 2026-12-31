// Breed: the rig on the left, four that take after it on the right. Each is
// heard live, and once it was heard the glass shows what is different in it.
#include "Benches.h"

#include "core/AlphaTween.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "services/RigGenes.h"
#include "widgets/Knob.h"

namespace t3k::ui::lab {

namespace {

constexpr int kLitter = 4;

juce::String letter(int snapshot) { return juce::String::charToString(static_cast<juce::juce_wchar>('A' + snapshot)); }

// One descendant: what is known of it.
struct Child {
  bool heard = false;
  std::vector<RigChange> changes;
};
// What the glass shows.
struct Family {
  std::vector<RigGene> genes;  // of the rig as it is
  std::vector<Child> children;
  int heard = -1;
  juce::String parent, parentName, origin;
  bool empty = true;   // nothing in the rig to breed from
};

class BreedGlass : public Glass {
public:
  std::function<void(int)> onHear;  // -1: the rig as it is

  explicit BreedGlass(const Family& family) : family_(family) {
    setTitle("The family");
    addAndMakeVisible(floor_);
    floor_.setInterceptsMouseClicks(false, true);
    floor_.addAndMakeVisible(parent_);
    parent_.onClick = [this] { if (onHear) onHear(-1); };
    for (int i = 0; i < kLitter; ++i) {
      children_.push_back(std::make_unique<Cap>(juce::String(i + 1), "Variation " + juce::String(i + 1), help::Key::breedChild));
      children_.back()->onClick = [this, i] { if (onHear) onHear(i); };
      floor_.addChildComponent(*children_.back());
    }
  }

  void refresh(bool fresh) {
    const bool bred = !family_.children.empty();
    parent_.setVisible(!family_.empty);
    parent_.setFace(family_.parent);
    parent_.setHeard(bred && family_.heard < 0, true);
    for (size_t i = 0; i < children_.size(); ++i) {
      children_[i]->setVisible(i < family_.children.size());
      children_[i]->setHeard(family_.heard == static_cast<int>(i), true);
    }
    if (fresh) {
      grow_.snap(0.0f);
      grow_.animateTo(1.0f, 220);
    }
    placed();
    repaintPicture();
  }

  void placed() override {
    floor_.setBounds(glass().reduced(1));
    auto area = floor_.getLocalBounds();
    area.removeFromTop(head());
    area.removeFromBottom(low() ? 8 : 18);
    const int each = area.getHeight() / kLitter, cap = juce::jlimit(20, 76, each - (low() ? 6 : 18));
    const int parent = juce::jlimit(36, 110, std::min(area.getHeight() - 20, cap * 3 / 2));
    const bool bred = !family_.children.empty();
    parent_.setBounds(juce::Rectangle<int>(parent, parent).withCentre({bred ? 16 + parent / 2 : area.getCentreX(), area.getCentreY() - (bred ? 8 : 0)}));
    const int from = childrenX();
    for (size_t i = 0; i < children_.size(); ++i)
      children_[i]->setBounds(juce::Rectangle<int>(from, area.getY() + static_cast<int>(i) * each, cap, each).withSizeKeepingCentre(cap, cap));
  }

private:
  bool low() const { return glass().getHeight() < 260; }
  int head() const { return low() ? 40 : 66; }
  int childrenX() const { return std::max(parent_.getRight() + 40, juce::roundToInt(static_cast<float>(floor_.getWidth()) * 0.30f)); }

  std::pair<juce::String, juce::String> words() const {
    if (family_.empty) return {"Nothing to breed from", "Put an amp, a cabinet or a pedal in the rig first."};
    if (family_.children.empty()) return {"What would take after this?", "Press Breed, then hear each one while you play."};
    if (family_.heard < 0) return {"The rig as it is", "Play, and press a number to hear that one instead."};
    const auto& child = family_.children[static_cast<size_t>(family_.heard)];
    const auto n = child.changes.size();
    return {"Number " + juce::String(family_.heard + 1), n == 0 ? "Nothing in it is different. Turn Change up and breed again."
                                                                 : (n == 1 ? juce::String("One setting is") : juce::String(n) + " settings are") + " different. Keep it, or breed from it."};
  }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    const auto [what, how] = words();
    const auto top = area.reduced(16.0f, 10.0f).toNearestInt();
    paint::text(g, what, top.withHeight(22), Fonts::sans(17.0f), theme::kWhite);
    paint::text(g, how, low() ? top.withTrimmedTop(1).withHeight(22) : top.withTrimmedTop(24).withHeight(16), Fonts::sans(12.5f), theme::kMuted,
                low() ? juce::Justification::centredRight : juce::Justification::centredLeft);
    if (family_.empty) return;
    const auto parent = parent_.getBounds().toFloat();
    paint::text(g, family_.parentName, juce::Rectangle<float>(parent.getX() - 14.0f, parent.getBottom() + 4.0f, parent.getWidth() + 28.0f, 16.0f).toNearestInt(), Fonts::sans(12.0f), theme::kTitanium, juce::Justification::centred);
    if (!low() && family_.origin.isNotEmpty())
      paint::text(g, family_.origin, juce::Rectangle<float>(4.0f, parent.getBottom() + 21.0f, static_cast<float>(childrenX()) - 8.0f, 14.0f).toNearestInt(), Fonts::sans(11.0f), theme::kSubtle, juce::Justification::centredLeft);
    const float grown = grow_.value();
    for (size_t i = 0; i < family_.children.size(); ++i) {
      const auto cap = children_[i]->getBounds().toFloat();
      const bool heard = family_.heard == static_cast<int>(i);
      // The line of descent.
      const juce::Point<float> from(parent.getRight() + 2.0f, parent.getCentreY()), to(cap.getX() - 2.0f, cap.getCentreY());
      juce::Path line;
      line.startNewSubPath(from);
      line.cubicTo({from.x + 0.55f * (to.x - from.x), from.y}, {to.x - 0.55f * (to.x - from.x), to.y}, to);
      if (grown < 1.0f) {
        const float whole = line.getLength(), dashes[] = {std::max(0.01f, whole * grown), whole + 1.0f};
        juce::Path part;
        juce::PathStrokeType(1.0f).createDashedStroke(part, line, dashes, 2);
        g.setColour(theme::kTitanium.withAlpha(0.6f));
        g.fillPath(part);
        children_[i]->setAlpha(grown);
      } else {
        trace(g, line, heard ? theme::kAmber : theme::kTitanium.withAlpha(0.42f), heard ? 1.8f : 1.2f, heard ? 0.16f : 0.0f);
      }
      const auto row = juce::Rectangle<float>(cap.getRight() + 16.0f, cap.getY(), area.getRight() - cap.getRight() - 32.0f, cap.getHeight());
      if (row.getWidth() > 40.0f) paintGenes(g, row, family_.children[i], heard);
    }
  }

  // Every setting of the rig has its place in the row. A bar up is more than
  // the parent has, a bar down is less, as far as it moved along its travel.
  void paintGenes(juce::Graphics& g, juce::Rectangle<float> row, const Child& child, bool heard) const {
    const float middle = row.getCentreY() + (row.getHeight() > 44.0f ? 9.0f : 0.0f);
    if (!child.heard) {
      g.setColour(theme::kWhite.withAlpha(0.16f));
      for (float x = row.getX(); x < row.getRight(); x += 6.0f) g.fillRect(juce::Rectangle<float>(x, middle, 2.0f, 1.0f));
      if (row.getHeight() > 44.0f) paint::text(g, "Not heard yet", row.withHeight(18.0f).toNearestInt(), Fonts::sans(12.0f), theme::kSubtle);
      return;
    }
    const float reach = row.getBottom() - middle - 2.0f, step = std::min(18.0f, row.getWidth() / static_cast<float>(std::max<size_t>(1, family_.genes.size())));
    g.setColour(theme::kWhite.withAlpha(0.22f));
    g.fillRect(juce::Rectangle<float>(row.getX(), middle, step * static_cast<float>(family_.genes.size()), 1.0f));
    for (size_t i = 0; i < family_.genes.size(); ++i) {
      if (i > 0 && family_.genes[i].block == family_.genes[i - 1].block) continue;
      g.fillRect(juce::Rectangle<float>(row.getX() + static_cast<float>(i) * step, middle - 3.0f, 1.0f, 7.0f));  // a block begins
    }
    g.setColour(heard ? theme::kAmber : theme::kTitanium);
    for (const auto& c : child.changes) {
      // A third of the travel fills the row, and the square root keeps a small
      // move in sight.
      const float h = std::max(2.0f, reach * std::sqrt(static_cast<float>(std::min(1.0, 3.0 * std::abs(c.by)))));
      const float x = row.getX() + static_cast<float>(c.gene) * step + step * 0.5f;
      g.fillRoundedRectangle(x - std::max(1.0f, step * 0.22f), c.by > 0 ? middle - h : middle + 1.0f, std::max(2.0f, step * 0.44f), h, 1.0f);
    }
    if (row.getHeight() <= 44.0f) return;
    auto most = child.changes;
    std::sort(most.begin(), most.end(), [](const RigChange& a, const RigChange& b) { return std::abs(a.by) > std::abs(b.by); });
    juce::String line;
    for (size_t i = 0; i < std::min<size_t>(3, most.size()); ++i) line << (i > 0 ? ",  " : "") << most[i].owner << " " << most[i].name.toLowerCase() << " " << most[i].to;
    paint::text(g, line.isEmpty() ? juce::String("The same as the rig") : line, row.withHeight(16.0f).withTrimmedTop(-4.0f).toNearestInt(), Fonts::sans(12.0f), heard ? theme::kWhite : theme::kMuted);
  }

  const Family& family_;
  juce::Component floor_;
  Cap parent_{"A", "The rig as it is", help::Key::breedParent};
  std::vector<std::unique_ptr<Cap>> children_;
  Tween grow_{*this, [this](float v) {
                for (auto& c : children_) c->setAlpha(v);
                repaintPicture();
              }, 1.0f};
};

// How far, and what.
class MayModule : public Module {
public:
  static constexpr int kKnob = 56;
  Knob amount;
  LampRow gains{"Gains", {}, help::Key::breedMay}, eq{"EQ", {}, help::Key::breedMay}, effects{"Effects", {}, help::Key::breedMay};

  MayModule() : Module("May change"), amount(options()) {
    addAndMakeVisible(amount);
    for (auto* r : {&gains, &eq, &effects}) addAndMakeVisible(r);
  }
  int bodyHeight(int) override { return std::max(Knob::heightFor(kKnob), 3 * LampRow::kHeight); }
  void resized() override {
    auto area = body();
    amount.setBounds(area.removeFromLeft(88).withHeight(Knob::heightFor(kKnob)));
    area.removeFromLeft(12);
    for (auto* r : {&gains, &eq, &effects}) r->setBounds(area.removeFromTop(LampRow::kHeight));
  }

private:
  static Knob::Options options() {
    Knob::Options o;
    o.label = "Change";
    o.size = kKnob;
    o.defaultValue = 0.3f;
    o.min = 0.02f;
    o.help = help::Key::breedAmount;
    return o;
  }
};

class MateModule : public Module {
public:
  Key mate{"Nobody", help::Key::breedMate, Key::Glyph::menu};
  MateModule() : Module("Cross with") { addAndMakeVisible(mate); }
  int bodyHeight(int) override { return Key::kHeight; }
  void resized() override { mate.setBounds(body().withWidth(std::min(body().getWidth(), mate.idealWidth()))); }
};

// The heard one, setting by setting.
class DifferentModule : public Module {
public:
  static constexpr int kRow = 21;
  DifferentModule() : Module("Different") {}
  void show(const std::vector<RigChange>& changes) {
    changes_ = changes;
    setNote(juce::String(changes.size()));
    heightChanged();
    repaint();
  }
  int bodyHeight(int) override {
    int rows = 0;
    juce::String owner;
    for (const auto& c : changes_) {
      rows += c.owner != owner ? 2 : 1;
      owner = c.owner;
    }
    return rows * kRow;
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    juce::String owner;
    for (const auto& c : changes_) {
      if (c.owner != owner) paint::text(g, owner = c.owner, area.removeFromTop(kRow), Fonts::sans(12.5f), theme::kWhite);
      auto row = area.removeFromTop(kRow);
      row.removeFromLeft(10);
      const auto figures = c.from + juce::String::fromUTF8(" \xe2\x86\x92 ") + c.to;
      const auto font = Fonts::mono(10.0f);
      const int wide = std::min(row.getWidth() - 40, juce::roundToInt(Fonts::width(font, figures)) + 2);
      paint::text(g, figures, row.removeFromRight(wide), font, theme::kTitanium, juce::Justification::centredRight);
      paint::text(g, c.name, row, Fonts::sans(12.0f), theme::kMuted);
    }
  }

private:
  std::vector<RigChange> changes_;
};

class BreedFoot : public juce::Component {
public:
  MainKey main{"Breed", help::Key::breedGo};
  Key keep{"Keep", help::Key::breedKeep, Key::Glyph::menu};
  BreedFoot() {
    addAndMakeVisible(main);
    addAndMakeVisible(keep);
  }
  void resized() override {
    auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), MainKey::kHeight);
    keep.setBounds(row.removeFromRight(86));
    row.removeFromRight(6);
    main.setBounds(row);
  }
};

class BreedBench : public Bench, private ChainStore::Listener {
public:
  explicit BreedBench(Services& services) : Bench(services), settings_(services.lab.breed), glass_(family_) {
    setGlass(glass_);
    addModule(may_);
    addModule(mate_);
    addModule(different_);
    setFooter(foot_, 50);
    may_.amount.setValue(settings_.amount);
    may_.amount.onChange = [this](float v) { settings_.amount = v; };
    for (auto [row, on] : {std::pair{&may_.gains, &settings_.gains}, {&may_.eq, &settings_.eq}, {&may_.effects, &settings_.effects}})
      row->onClick = [this, on = on] {
        *on = !*on;
        refresh();
      };
    mate_.mate.onClick = [this] { chooseMate(); };
    glass_.onHear = [this](int child) { hear(child); };
    foot_.main.onClick = [this] { breed(); };
    foot_.keep.onClick = [this] { chooseSnapshot(); };
    services_.chain.addListener(this);
    hear(-1);
    follow();
  }
  ~BreedBench() override {
    services_.chain.removeListener(this);
    // The rig is the rig again; the litter stays on the table.
    services_.backend.auditionVariation(-1);
    services_.chain.refresh(true);
  }

  bool keyPressed(const juce::KeyPress& key) override {
    const int n = static_cast<int>(key.getTextCharacter()) - '1';
    if (key.getModifiers().isAnyModifierKeyDown() || n < -1 || n >= static_cast<int>(family_.children.size())) return false;
    hear(n);
    return true;
  }

private:
  void chainChanged(const ChainState&) override { follow(); }

  // The engine holds the litter; this follows it.
  void follow() {
    const auto& state = services_.chain.state();
    juce::String litter;
    for (const auto& v : state.variations) litter << v.seed << '.' << v.index << ' ';
    const bool fresh = litter != litter_;
    if (fresh) {
      litter_ = litter;
      family_.children.assign(state.variations.size(), {});
    }
    family_.heard = state.variationHeard;
    const auto genes = genesOf(state);
    if (family_.heard < 0) {
      family_.genes = genes;
    } else if (family_.heard < static_cast<int>(family_.children.size())) {
      auto& child = family_.children[static_cast<size_t>(family_.heard)];
      child.heard = true;
      child.changes = changesBetween(family_.genes, genes);
    }
    const auto snapshot = static_cast<size_t>(state.activeSnapshot);
    family_.empty = state.toneBlocks().empty();
    family_.parent = letter(state.activeSnapshot);
    family_.parentName = state.snapshotNames[snapshot];
    family_.origin = juce::String();
    if (const auto& bred = state.snapshotLineage[snapshot]) family_.origin = "Bred, " + juce::String(juce::roundToInt(100.0 * bred->amount)) + " % change";
    refresh(fresh && !family_.children.empty());
  }

  void refresh(bool fresh = false) {
    may_.gains.setLit(settings_.gains);
    may_.eq.setLit(settings_.eq);
    may_.effects.setLit(settings_.effects);
    const auto& names = services_.chain.state().snapshotNames;
    if (settings_.mate == services_.chain.state().activeSnapshot) settings_.mate = -1;
    const auto mate = static_cast<size_t>(std::max(0, settings_.mate));
    mate_.mate.setLabel(settings_.mate < 0 ? "Nobody" : names[mate].isEmpty() ? letter(settings_.mate) : letter(settings_.mate) + "  " + names[mate]);
    mate_.resized();
    const bool hearing = family_.heard >= 0;
    const auto* child = hearing ? &family_.children[static_cast<size_t>(family_.heard)] : nullptr;
    showModule(different_, child != nullptr && !child->changes.empty());
    if (child != nullptr) different_.show(child->changes);
    foot_.main.setLabel(hearing ? "Breed from this" : family_.children.empty() ? "Breed" : "Breed again");
    foot_.main.setEnabled(!family_.empty && (settings_.gains || settings_.eq || settings_.effects));
    foot_.keep.setEnabled(hearing);
    glass_.refresh(fresh);
  }

  void breed() {
    Backend::VariationRequest request;
    request.seed = juce::Random::getSystemRandom().nextInt(1 << 30) + 1;
    request.amount = settings_.amount;
    request.count = kLitter;
    if (settings_.mate >= 0) request.parentB = settings_.mate;
    request.lockGains = !settings_.gains;
    request.lockEq = !settings_.eq;
    request.lockEffects = !settings_.effects;
    if (!services_.backend.generateVariations(request)) services_.toast.show("Nothing could be bred. Stop the morph first.");
    services_.chain.refresh(true);
  }

  void hear(int child) {
    if (!services_.backend.auditionVariation(child) && child >= 0) services_.toast.show("That one cannot be heard now.");
    services_.chain.refresh(true);
  }

  void chooseMate() {
    std::vector<MenuHolder::Item> items{{"Nobody", [this] {
                                           settings_.mate = -1;
                                           refresh();
                                         }}};
    const auto& state = services_.chain.state();
    for (int i = 0; i < kNumSnapshots; ++i) {
      if (i == state.activeSnapshot) continue;
      const auto& name = state.snapshotNames[static_cast<size_t>(i)];
      items.push_back({name.isEmpty() ? letter(i) : letter(i) + "  " + name, [this, i] {
                         settings_.mate = i;
                         refresh();
                       }});
    }
    menu_.open(mate_.mate, items, help::Key::breedMate);
  }

  void chooseSnapshot() {
    std::vector<MenuHolder::Item> items;
    const auto& state = services_.chain.state();
    for (int i = 0; i < kNumSnapshots; ++i) {
      const auto& name = state.snapshotNames[static_cast<size_t>(i)];
      items.push_back({"In place of " + (name.isEmpty() ? letter(i) : letter(i) + "  " + name), [this, i] { keep(i); }});
    }
    menu_.open(foot_.keep, items, help::Key::breedKeep);
  }

  void keep(int snapshot) {
    const int child = family_.heard;
    if (child < 0 || !services_.backend.keepVariation(child, snapshot)) return;
    services_.chain.refresh(true);
    services_.toast.show("Kept as " + letter(snapshot));
  }

  BreedSettings& settings_;
  Family family_;
  juce::String litter_;
  BreedGlass glass_;
  MayModule may_;
  MateModule mate_;
  DifferentModule different_;
  BreedFoot foot_;
  MenuHolder menu_;
};

}  // namespace

std::unique_ptr<Bench> makeBreedBench(Services& services) { return std::make_unique<BreedBench>(services); }

}  // namespace t3k::ui::lab
