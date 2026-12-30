#include "Rigs.h"

#include "core/Equipment.h"
#include "widgets/Hardware.h"

namespace t3k::ui::track {

namespace {
// The first node of that name at any depth: ValueTrees as JSON.
const juce::var* findNode(const juce::var& tree, const char* name) {
  if (tree["node"].toString() == name) return &tree;
  if (const auto* parts = tree["parts"].getArray())
    for (const auto& p : *parts)
      if (const auto* hit = findNode(p, name)) return hit;
  return nullptr;
}
}  // namespace

juce::String rigName(const juce::var& rig) { return rig["activePresetName"].toString(); }

std::vector<Gear> gearOf(const juce::var& rig) {
  std::vector<Gear> all;
  const auto* chain = findNode(rig, "ChainSnapshot");
  if (chain == nullptr) return all;
  for (const char* lane : {"HeadChainBlocks", "ChainBlocks", "RightChainBlocks", "TailChainBlocks"}) {
    const auto* blocks = findNode(*chain, lane);
    if (blocks == nullptr) continue;
    if (const auto* parts = (*blocks)["parts"].getArray())
      for (const auto& b : *parts) {
        const auto type = b["type"].toString();
        if (type.isEmpty() || type == "insert") continue;
        Gear g;
        g.type = type;
        g.fx = b["fx"].toString();
        const auto tone = juce::JSON::parse(b["toneJson"].toString());
        g.name = tone["title"].toString();
        g.gear = tone["gear"].toString();
        g.on = b.getProperty("enabled", true);
        all.push_back(std::move(g));
      }
  }
  return all;
}

void drawRig(juce::Graphics& g, const std::vector<Gear>& gear, juce::Rectangle<float> area, float opacity) {
  // What a rig has several of is stood once: this is a likeness, not a list.
  juce::String amp, cab;
  std::vector<juce::String> pedals;
  for (const auto& piece : gear) {
    if (!piece.on) continue;
    ChainItem item;
    item.isInsert = false;
    item.tone.title = piece.name;
    item.tone.gear = piece.gear;
    item.tone.format = piece.type;
    const auto shot = piece.type == "fx" ? piece.fx : hardware::shotFor(item);
    if (!equipment::exists(shot)) continue;
    if (shot.startsWith("cab")) cab = shot;
    else if (shot.startsWith("amp")) amp = shot;
    else if (pedals.size() < 5) pedals.push_back(shot);
  }
  const auto cm = [](const juce::String& name) { return equipment::shot(name)->sizeCm; };
  float high = 0.0f, wide = 0.0f;
  for (const auto* name : {&amp, &cab})
    if (name->isNotEmpty()) {
      high += cm(*name).y;
      wide = std::max(wide, cm(*name).x);
    }
  constexpr float kFeet = 5.0f;   // of the amplifier, and the air in its picture
  constexpr float kPedal = 1.7f;  // nearer than the rest, and still to be recognised
  float row = 0.0f;
  for (const auto& p : pedals) row += (cm(p).x + 1.5f) * kPedal;
  const bool only = high == 0.0f;
  if (only && pedals.empty()) return;
  const float front = pedals.empty() ? 0.0f : only ? 16.0f * kPedal : 9.0f;  // how far the pedals stand before the cabinet
  const float scale = std::min({area.getHeight() / ((only ? 0.0f : high) + front), area.getWidth() / std::max(wide, row), only ? 3.2f : 3.0f});

  float y = area.getBottom() - front * scale;
  if (!only) {
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.75f * opacity), area.getCentreX(), y, juce::Colours::black.withAlpha(0.0f),
                                           area.getCentreX() + wide * scale * 0.62f, y, true));
    g.fillEllipse(juce::Rectangle<float>(wide * scale * 1.24f, 14.0f).withCentre({area.getCentreX(), y}));
    for (const auto* name : {&cab, &amp}) {
      if (name->isEmpty()) continue;
      const auto size = cm(*name) * scale;
      equipment::draw(g, *name, {area.getCentreX() - size.x / 2.0f, y - size.y, size.x, size.y}, opacity);
      y -= size.y - kFeet * scale;
    }
  }
  float x = area.getCentreX() - row * scale / 2.0f;
  for (const auto& p : pedals) {
    const auto size = cm(p) * scale * kPedal;
    equipment::draw(g, p, {x + 0.75f * kPedal * scale, area.getBottom() - size.y, size.x, size.y}, opacity);
    x += (cm(p).x + 1.5f) * kPedal * scale;
  }
}

}  // namespace t3k::ui::track
