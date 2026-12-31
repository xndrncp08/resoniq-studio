#include "RigGenes.h"

#include "core/EqMath.h"
#include "core/KnobScale.h"
#include "widgets/Hardware.h"

namespace t3k::ui {

std::vector<RigGene> genesOf(const ChainState& state) {
  std::vector<RigGene> genes;
  for (const auto* b : state.toneBlocks()) {
    const auto& p = b->params;
    const auto add = [&](const juce::String& name, double value, const juce::String& figure) { genes.push_back({b->blockId, b->tone.title, name, juce::jlimit(0.0, 1.0, value), figure}); };
    add("On", p.enabled ? 1.0 : 0.0, p.enabled ? "on" : "off");
    const auto gain = [](double at) { return (at > 0.5 ? "+" : "") + scales::gainDb().format(at); };
    add("Input", p.inputGain, gain(p.inputGain));
    add("Output", p.outputGain, gain(p.outputGain));
    add("Mix", p.mix, scales::percent().format(p.mix));
    if (b->fx && b->fx->spec != nullptr)
      for (int i = 0; i < b->fx->spec->numParams; ++i) {
        const auto& spec = b->fx->spec->params[static_cast<size_t>(i)];
        const auto scale = hardware::scaleFor(spec);
        const double at = scale.fromDisplay(b->fx->values[static_cast<size_t>(i)]);
        add(spec.name, at, scale.format(at));
      }
    if (!p.eq.enabled) continue;
    for (const auto& band : p.eq.bands) {
      const auto hz = band.freqHz < 1000.0 ? juce::String(juce::roundToInt(band.freqHz)) + " Hz" : juce::String(band.freqHz / 1000.0, 1) + " kHz";
      const bool cut = band.type == EqBandType::lowcut || band.type == EqBandType::highcut;
      if (cut) add("EQ cut", eq::freqToNorm(band.freqHz), hz);
      else add("EQ " + juce::String(static_cast<int>(&band - p.eq.bands.data()) + 1), 0.5 + 0.5 * band.gainDb / kEqMaxAbsGainDb, (band.gainDb > 0 ? "+" : "") + juce::String(band.gainDb, 1) + " dB at " + hz);
    }
  }
  return genes;
}

std::vector<RigChange> changesBetween(const std::vector<RigGene>& before, const std::vector<RigGene>& after) {
  std::vector<RigChange> changes;
  for (size_t i = 0; i < before.size(); ++i) {
    const auto& a = before[i];
    for (const auto& b : after)
      if (b.block == a.block && b.name == a.name) {
        if (b.figure != a.figure) changes.push_back({i, a.owner, a.name, a.figure, b.figure, b.value - a.value});
        break;
      }
  }
  return changes;
}

}  // namespace t3k::ui
