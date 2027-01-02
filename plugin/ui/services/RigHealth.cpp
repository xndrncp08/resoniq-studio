#include "RigHealth.h"

#include "Services.h"
#include "core/KnobScale.h"

namespace t3k::ui {

namespace {

using Act = RigFinding::Act;
using Severity = RigFinding::Severity;
using Kind = resoniq::Finding::Kind;

juce::String db(double v) { return juce::String(v, 1) + " dB"; }

resoniq::BlockFacts::Kind kindOf(const ChainItem& block) {
  using K = resoniq::BlockFacts::Kind;
  if (block.fx || block.tone.format == "fx") return K::other;
  // An impulse response of a room or a reverb is no cabinet.
  if (!block.tone.isNam()) return block.tone.gear.isEmpty() || block.tone.gear.containsIgnoreCase("cab") ? K::cabinet : K::other;
  return block.tone.gear.containsIgnoreCase("pedal") ? K::other : K::amp;
}

juce::String nameOf(const ChainItem& block) { return block.tone.title.isNotEmpty() ? block.tone.title : juce::String("Block"); }

}  // namespace

RigLoad RigLoad::parse(const juce::var& v, const ChainState& chain) {
  RigLoad load;
  load.sampleRate = v["sampleRate"];
  load.bufferSize = v["bufferSize"];
  load.budgetUs = v["budgetUs"];
  const auto callback = v["callback"], output = v["output"], latency = v["latency"];
  load.percent = callback["smoothedPercent"];
  load.peakPercent = callback["peakPercent"];
  load.callbacks = callback["callbacks"];
  load.overBudget = callback["overBudget"];
  load.latencySamples = latency["samples"];
  load.latencyMs = latency["ms"];
  load.runaway = output["runaway"];
  load.runawayEvents = output["runawayEvents"];
  load.nonFiniteEvents = output["nonFiniteEvents"];
  for (const auto* block : chain.toneBlocks()) {
    Block row{block->blockId, nameOf(*block), chain.sideOf(block->blockId).value_or(ChainSide::left), block->params.enabled};
    if (const auto* rows = v["blocks"].getArray())
      for (const auto& r : *rows)
        if (r["blockId"].toString() == juce::String(block->blockId)) {
          row.us = r["smoothedUs"];
          row.peakUs = r["peakUs"];
          row.faults = r["faults"];
        }
    load.blocks.push_back(std::move(row));
  }
  return load;
}

std::vector<RigFinding> findingsFor(const RigLoad& load, const ChainState& chain, const RigPeaks& peaks) {
  std::vector<RigFinding> out;
  const auto add = [&](Severity severity, juce::String title, juce::String evidence, juce::String fix) -> RigFinding& {
    RigFinding f;
    f.severity = severity;
    f.title = std::move(title);
    f.evidence = std::move(evidence);
    f.fix = std::move(fix);
    out.push_back(std::move(f));
    return out.back();
  };

  // What only the chain and the guards know.
  if (load.runaway) {
    auto& f = add(Severity::problem, "The output was cut", "The sound ran away and Studio silenced it to protect your ears",
                  "Lower the gains, then let the sound through again");
    f.act = Act::letThrough;
    f.label = "Let through";
  }
  const auto blocks = chain.toneBlocks();
  for (const auto* block : blocks)
    if (block->loadFailed) {
      auto& f = add(Severity::problem, nameOf(*block) + " did not load", "The signal passes it unchanged", "Load it again");
      f.act = Act::loadAgain;
      f.label = "Load again";
      f.block = block->blockId;
    }
  for (const auto& row : load.blocks)
    if (row.faults > 0)
      add(Severity::warning, row.name + " made invalid sound", juce::String(row.faults) + (row.faults == 1 ? " buffer was" : " buffers were") + " silenced",
          "Try another model of it. This one may be damaged");

  // What the levels, the order and the clock say.
  resoniq::RigFacts facts;
  facts.sampleRate = load.sampleRate;
  facts.blockSize = load.bufferSize;
  facts.inputPeakDb = peaks.input;
  facts.outputPeakDb = peaks.output;
  // Full scale at the converter is as far as it goes: a peak there is a clip.
  facts.inputClips = peaks.input && *peaks.input > -0.05f ? 1 : 0;
  facts.dropouts = load.overBudget;
  facts.chainMicros = load.percent * load.budgetUs / 100.0;
  // The two buffers every sound waits for. What the converters add on top is
  // the interface's own, and it is not told here.
  facts.deviceLatencySamples = 2 * load.bufferSize;
  const bool played = peaks.input && *peaks.input > -45.0f;
  std::map<ChainSide, int> places;
  std::vector<const ChainItem*> measured;
  for (const auto* block : blocks) {
    const auto side = chain.sideOf(block->blockId).value_or(ChainSide::left);
    resoniq::BlockFacts b;
    b.name = nameOf(*block);
    b.kind = kindOf(*block);
    b.lane = static_cast<int>(side);
    b.position = places[side]++;
    b.bypassed = !block->params.enabled;
    if (const auto it = peaks.into.find(block->blockId); it != peaks.into.end() && played) b.peakInDb = it->second;
    for (const auto& row : load.blocks)
      if (row.id == block->blockId && row.us > 0) b.cpuMicros = row.us;
    // The engine converts every capture and cabinet to the rig's own rate.
    b.resampled = true;
    facts.blocks.push_back(std::move(b));
    measured.push_back(block);
  }

  for (const auto& found : resoniq::diagnoseRig(facts)) {
    auto& f = add(found.severity, found.title, found.evidence, found.fix);
    const ChainItem* block = found.block >= 0 ? measured[static_cast<size_t>(found.block)] : nullptr;
    if (block != nullptr) f.block = block->blockId;
    const auto gain = [&](Act act, double by) {
      f.act = act;
      f.db = by;
      f.label = (act == Act::turnBlockUp ? "Raise " : "Lower ") + db(by);
    };
    const auto settings = [&] {
      f.act = Act::settings;
      f.label = "Audio settings";
    };
    switch (found.kind) {
      case Kind::inputClipping:
        f.evidence = "Your loudest notes reach full scale at the interface";
        break;
      case Kind::outputClipping: gain(Act::turnOutputDown, std::max(0.0, static_cast<double>(peaks.output.value_or(0.0f))) + 1.0); break;
      case Kind::blockClipping:
      case Kind::tooHot:
        if (const auto& into = facts.blocks[static_cast<size_t>(found.block)].peakInDb) gain(Act::turnBlockDown, *into + 1.0);
        break;
      case Kind::tooQuiet: {
        // Only when something in the rig turns it down, not a quiet guitar.
        const auto& into = facts.blocks[static_cast<size_t>(found.block)].peakInDb;
        if (into && peaks.input && *peaks.input - *into > 6.0f) gain(Act::turnBlockUp, std::min(12.0, static_cast<double>(*peaks.input - *into)));
        break;
      }
      case Kind::cabinetBeforeAmp:
        for (size_t i = static_cast<size_t>(found.block) + 1; i < facts.blocks.size(); ++i)
          if (facts.blocks[i].lane == facts.blocks[static_cast<size_t>(found.block)].lane && facts.blocks[i].kind == resoniq::BlockFacts::Kind::amp && !facts.blocks[i].bypassed)
            f.other = measured[i]->blockId;
        if (!f.other.empty()) {
          f.act = Act::moveAfter;
          f.label = "Move it";
        }
        break;
      case Kind::cpu:
        if (block != nullptr && block->tone.isNam() && isSlimSizeFull(block->params.slimSize)) {
          f.act = Act::lighter;
          f.label = "Use the lite model";
        } else if (chain.stereoEnabled && !chain.multiCore) {
          f.act = Act::multiCore;
          f.label = "Use more cores";
          f.fix = "Let the two chains run side by side";
        } else {
          settings();
        }
        break;
      case Kind::latency:
        f.evidence = "At least " + juce::String(1000.0 * facts.deviceLatencySamples / load.sampleRate + load.latencyMs, 1) + " ms from string to speaker, " +
                     juce::String(1000.0 * facts.deviceLatencySamples / load.sampleRate, 1) + " ms of it in two buffers of " + juce::String(load.bufferSize) + " samples";
        settings();
        break;
      case Kind::sampleRateMismatch: settings(); break;
      case Kind::phaseCancellation:
      case Kind::dcOffset: break;  // not measured here, so not found
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.severity < b.severity; });
  return out;
}

bool remedy(const RigFinding& f, Services& services) {
  auto& chain = services.chain;
  const auto& state = chain.state();
  const auto* block = state.findBlock(f.block);
  const auto gain = [&](const char* which, double now, double by) {
    const auto& scale = scales::gainDb();
    chain.setBlockParam(f.block, which, scale.fromDisplay(juce::jlimit(-24.0, 24.0, scale.toDisplay(now) + by)));
    chain.refresh(true);
    return true;
  };
  switch (f.act) {
    case Act::none: return false;
    case Act::turnBlockDown: return block != nullptr && gain("inputGain", block->params.inputGain, -f.db);
    case Act::turnBlockUp: return block != nullptr && gain("inputGain", block->params.inputGain, f.db);
    case Act::turnOutputDown: {
      auto* level = services.backend.parameter("outputLevel");
      if (level == nullptr) return false;
      const auto& scale = scales::gainDb();
      level->beginChangeGesture();
      level->setValueNotifyingHost(static_cast<float>(scale.fromDisplay(std::max(-24.0, scale.toDisplay(level->getValue()) - f.db))));
      level->endChangeGesture();
      return true;
    }
    case Act::moveAfter: {
      const auto side = state.sideOf(f.block);
      if (!side || block == nullptr) return false;
      std::vector<std::string> order;
      for (const auto& item : state.lane(*side)) {
        if (item.blockId == f.block) continue;
        order.push_back(item.blockId);
        if (item.blockId == f.other) order.push_back(f.block);
      }
      return chain.reorderBlocks(order);
    }
    case Act::lighter: return chain.setBlockSlimSize(f.block, kSlimSizeLite);
    case Act::multiCore: chain.setMultiCore(true); return true;
    case Act::bypass:
      chain.setBlockParam(f.block, "enabled", false);
      chain.refresh(true);
      return true;
    case Act::settings:
      if (services.openSettings == nullptr) return false;
      services.openSettings();
      return true;
    case Act::letThrough: services.backend.clearOutputRunaway(); return true;
    case Act::loadAgain: return chain.retryModelLoad(f.block);
  }
  return false;
}

}  // namespace t3k::ui
