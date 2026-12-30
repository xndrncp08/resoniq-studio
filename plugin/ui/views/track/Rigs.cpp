#include "Rigs.h"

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

}  // namespace t3k::ui::track
