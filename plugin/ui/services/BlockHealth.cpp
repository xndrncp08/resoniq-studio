#include "BlockHealth.h"

namespace t3k::ui {

juce::String troubleWord(BlockTrouble trouble) {
  switch (trouble) {
    case BlockTrouble::hotIn: return "Too hot";
    case BlockTrouble::hotOut: return "Clipping";
    case BlockTrouble::fault: return "Fault";
    case BlockTrouble::off: return "Switched off";
    case BlockTrouble::none: break;
  }
  return {};
}

const juce::String& troubleReason(BlockTrouble trouble) {
  static const juce::String nothing;
  switch (trouble) {
    case BlockTrouble::hotIn: return help::text(help::Key::troubleHotIn);
    case BlockTrouble::hotOut: return help::text(help::Key::troubleHotOut);
    case BlockTrouble::fault: return help::text(help::Key::troubleFault);
    case BlockTrouble::off: return help::text(help::Key::troubleOff);
    case BlockTrouble::none: break;
  }
  return nothing;
}

BlockHealth::BlockHealth(Backend& backend, UiClock& clock, ChainStore& chain, MeterStore& meters)
    : backend_(backend), clock_(clock), chain_(chain), meters_(meters) {}

BlockTrouble BlockHealth::of(const std::string& blockId) const {
  const auto* item = chain_.state().findBlock(blockId);
  if (item == nullptr || !item->isTone()) return BlockTrouble::none;
  if (item->switchedOff()) return BlockTrouble::off;
  if (const auto at = faults_.find(blockId); at != faults_.end() && at->second.count > at->second.seen) return BlockTrouble::fault;
  if (meters_.clipped(MeterStore::blockOutId(blockId))) return BlockTrouble::hotOut;
  // Hot from its own trim. Hot from what comes before is said there, once.
  if (item->params.inputGain > 0.5 && meters_.clipped(MeterStore::blockInId(blockId))) return BlockTrouble::hotIn;
  return BlockTrouble::none;
}

void BlockHealth::clear(const std::string& blockId) {
  meters_.clearClip(MeterStore::blockOutId(blockId));
  meters_.clearClip(MeterStore::blockInId(blockId));
  if (const auto at = faults_.find(blockId); at != faults_.end()) at->second.seen = at->second.count;
  notify();
}

void BlockHealth::addListener(Listener* l) {
  listeners_.add(l);
  clock_.addListener(this);
}

void BlockHealth::removeListener(Listener* l) {
  listeners_.remove(l);
  if (listeners_.isEmpty()) clock_.removeListener(this);
}

void BlockHealth::tick() {
  const auto now = juce::Time::getMillisecondCounter();
  if (read_ && now - lastPoll_ < kPollMs) return;
  lastPoll_ = now;
  readFaults();
  notify();
}

void BlockHealth::readFaults() {
  const auto metrics = backend_.getPerformanceMetrics();
  const auto* blocks = metrics["blocks"].getArray();
  if (blocks == nullptr) return;
  std::map<std::string, Faults> now;
  for (const auto& row : *blocks) {
    const auto id = row["blockId"].toString().toStdString();
    const auto count = static_cast<juce::int64>(row["faults"]);
    const auto old = faults_.find(id);
    // What happened before the editor opened is not news.
    auto seen = old != faults_.end() ? old->second.seen : read_ ? 0 : count;
    if (count < seen) seen = 0;  // the counts were reset
    now[id] = {count, seen};
  }
  faults_ = std::move(now);
  read_ = true;
}

void BlockHealth::notify() {
  std::map<std::string, BlockTrouble> now;
  std::vector<std::string> changed;
  const auto& state = chain_.state();
  for (const auto side : kChainSides)
    for (const auto& item : state.lane(side)) {
      if (!item.isTone()) continue;
      const auto trouble = of(item.blockId);
      now[item.blockId] = trouble;
      const auto old = shown_.find(item.blockId);
      if ((old != shown_.end() ? old->second : BlockTrouble::none) != trouble) changed.push_back(item.blockId);
    }
  shown_ = std::move(now);
  for (const auto& id : changed) listeners_.call([&](Listener& l) { l.blockHealthChanged(id); });
}

}  // namespace t3k::ui
