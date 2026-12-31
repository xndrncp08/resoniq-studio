#include "MacroTargets.h"

#include <cmath>
#include <map>

#include "core/MidiCatalog.h"
#include "widgets/Hardware.h"
#include "widgets/ParamControls.h"

namespace t3k::ui::macro {

namespace {
const KnobScale& onOff() {
  static const KnobScale s{[](double n) { return n >= 0.5 ? 1.0 : 0.0; }, [](double d) { return d; },
                           [](double n) { return juce::String(n >= 0.5 ? "On" : "Off"); }, [](double n) { return juce::String(n >= 0.5 ? 1 : 0); }};
  return s;
}

const KnobScale& eqHz() {
  static const auto hz = [](double n) { return kEqMinFreqHz * std::pow(kEqMaxFreqHz / kEqMinFreqHz, n); };
  static const KnobScale s{hz, [](double d) { return std::log(d / kEqMinFreqHz) / std::log(kEqMaxFreqHz / kEqMinFreqHz); },
                           [](double n) {
                             const double f = hz(n);
                             return f < 1000.0 ? juce::String(juce::roundToInt(f)) + " Hz" : labels::toFixed(f / 1000.0, 1) + " kHz";
                           },
                           [](double n) { return juce::String(juce::roundToInt(hz(n))); }};
  return s;
}

// The console's knobs, as they read there.
const KnobScale& consoleScale(const juce::String& id) {
  static const std::map<juce::String, const KnobScale*> table{
      {"inputLevel", &scales::gainDb()},        {"outputLevel", &scales::gainDb()},       {"outputBalance", &scales::balanceDb()},
      {"toneBass", &scales::tone()},            {"toneMid", &scales::tone()},             {"toneTreble", &scales::tone()},
      {"gateThreshold", &scales::gateDb()},     {"gateRelease", &scales::gateReleaseMs()}, {"gateHold", &scales::gateHoldMs()},
      {"gateRange", &scales::gateRangeDb()},    {"pitchSemitones", &scales::semitones()}, {"pitchTonality", &scales::tonalityHz()},
      {"pitchWindow", &scales::bufferMs()},     {"spreadOffset", &scales::offsetMs()},    {"alignOffset", &scales::offsetMs()},
      {"spreadCrossover", &scales::crossoverHz()}, {"alignCrossover", &scales::crossoverHz()},
      {"chainPanLeft", &scales::pan(true)},     {"chainPanRight", &scales::pan(false)}};
  const auto found = table.find(id);
  return found == table.end() ? scales::percent() : *found->second;
}

const FxParamSpec* fxParam(const ChainItem* block, const juce::String& id) {
  if (block == nullptr || !block->fx || !id.startsWith("fx.")) return nullptr;
  const auto name = id.substring(3);
  for (int i = 0; i < block->fx->spec->numParams; ++i)
    if (name == block->fx->spec->params[static_cast<size_t>(i)].id) return &block->fx->spec->params[static_cast<size_t>(i)];
  return nullptr;
}
}  // namespace

juce::String nameOf(const ChainState& state, const std::string& blockId, const juce::String& id) {
  if (blockId.empty()) {
    const auto* known = midi::targetById(id);
    return known != nullptr ? known->name : id;
  }
  if (const auto* param = fxParam(state.findBlock(blockId), id)) return param->name;
  if (id == "enabled") return "Power";
  if (id == "inputGain") return "In";
  if (id == "outputGain") return "Out";
  if (id == "mix") return "Mix";
  // The rest a macro cannot hold, but a morph may switch.
  if (id == "normalize") return "Normalize";
  if (id == "eqEnabled") return "EQ power";
  if (id == "eqPre") return "EQ position";
  if (id.startsWith("eq"))
    return "EQ " + juce::String(id.substring(2).getIntValue() + 1) +
           (id.endsWith(".gain") ? " gain" : id.endsWith(".type") ? " shape" : id.endsWith(".q") ? " width" : " frequency");
  return id;
}

std::vector<Target> targets(Services& services) {
  std::vector<Target> all;
  const auto& state = services.chain.state();
  const auto list = services.backend.getMacroTargets();
  const auto* items = list.getArray();
  if (items == nullptr) return all;
  for (const auto& item : *items) {
    Target t;
    t.raw = item;
    t.blockId = item["blockId"].toString().toStdString();
    t.id = item["target"].toString();
    t.name = nameOf(state, t.blockId, t.id);
    t.isSwitch = item["isSwitch"];
    const double lo = item["min"], hi = item["max"];
    t.toTravel = [lo, hi](double v) { return hi > lo ? juce::jlimit(0.0, 1.0, (v - lo) / (hi - lo)) : 0.0; };
    t.toValue = [lo, hi](double n) { return lo + (hi - lo) * n; };
    if (t.blockId.empty()) {
      t.owner = "Console";
      auto* param = services.backend.parameter(t.id);
      if (param == nullptr) continue;
      t.toTravel = [param](double v) { return static_cast<double>(param->convertTo0to1(static_cast<float>(v))); };
      t.toValue = [param](double n) { return static_cast<double>(param->convertFrom0to1(static_cast<float>(n))); };
      t.scale = t.isSwitch ? onOff() : consoleScale(t.id);
    } else {
      const auto* block = state.findBlock(t.blockId);
      if (block == nullptr) continue;
      t.owner = services.identity.shown(*block).tone.title;
      if (const auto* param = fxParam(block, t.id)) {
        t.toTravel = [param](double v) { return static_cast<double>(hardware::travel(*param, static_cast<float>(v))); };
        t.toValue = [param](double n) { return static_cast<double>(hardware::valueAt(*param, static_cast<float>(n))); };
        t.scale = t.isSwitch ? onOff() : hardware::scaleFor(*param);
      } else if (t.id.endsWith(".freq")) {
        t.toTravel = eqHz().fromDisplay;
        t.toValue = eqHz().toDisplay;
        t.scale = eqHz();
      } else if (t.id.endsWith(".gain")) {
        t.scale = scales::linear(lo, hi, "dB", 1);
      } else {
        t.scale = t.isSwitch ? onOff() : t.id == "mix" ? scales::percent() : scales::gainDb();
      }
    }
    all.push_back(std::move(t));
  }
  return all;
}

juce::String label(const ChainState& state, int index) {
  const auto& macro = state.macros[static_cast<size_t>(index)];
  if (macro.name.isNotEmpty()) return macro.name;
  if (macro.assignments.size() == 1) return nameOf(state, macro.assignments.front().blockId, macro.assignments.front().target);
  return "Macro " + juce::String(index + 1);
}

juce::String marks(const ChainState& state, const std::string& blockId, const juce::String& id) {
  juce::StringArray held;
  for (size_t i = 0; i < state.macros.size(); ++i)
    for (const auto& a : state.macros[i].assignments)
      if (a.blockId == blockId && a.target == id) held.add(juce::String(static_cast<int>(i) + 1));
  return held.joinIntoString("+");
}

void markKnobs(juce::Component& part, const ChainState& state, bool wanted) {
  for (auto* child : part.getChildren()) {
    if (auto* knob = dynamic_cast<ParamKnob*>(child)) knob->setMacroMark(marks(state, {}, knob->binding().id()), wanted);
    else markKnobs(*child, state, wanted);
  }
}

}  // namespace t3k::ui::macro
