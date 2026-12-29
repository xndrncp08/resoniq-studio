#include "BlockControls.h"

#include <cmath>

#include "ChainBlock.h"

using Kind = BlockControl::Kind;

namespace {

constexpr const char* kEqSuffixes[] = {".type", ".freq", ".gain", ".q"};

const char* eqProperty(Kind kind) {
  switch (kind) {
    case Kind::EqType: return "type";
    case Kind::EqFreq: return "freqHz";
    case Kind::EqGain: return "gainDb";
    default: return "q";
  }
}

const char* blockProperty(Kind kind) {
  switch (kind) {
    case Kind::Enabled: return "enabled";
    case Kind::Normalize: return "normalize";
    case Kind::InputGain: return "inputGain";
    case Kind::OutputGain: return "outputGain";
    case Kind::Mix: return "mix";
    case Kind::EqEnabled: return "eqEnabled";
    case Kind::EqPre: return "eqPre";
    default: return "";
  }
}

bool isEqBand(Kind kind) { return kind >= Kind::EqType && kind <= Kind::EqQ; }

float eqValue(const BlockEq::Band& band, Kind kind) {
  switch (kind) {
    case Kind::EqType: return static_cast<float>(band.type);
    case Kind::EqFreq: return band.freqHz;
    case Kind::EqGain: return band.gainDb;
    default: return band.q;
  }
}

const FxParamSpec& fxParam(const ChainBlock& block, BlockControl control) {
  return fxSpec(block.fxKind).params[static_cast<size_t>(control.index)];
}

}  // namespace

float ControlSpec::between(float a, float b, float position) const noexcept {
  if (position <= 0.0f || a == b)
    return a;
  if (position >= 1.0f)
    return b;
  if (isSwitch)
    return position < 0.5f ? a : b;
  return isLog ? a * std::pow(b / a, position) : a + (b - a) * position;
}

namespace block_controls {

std::vector<BlockControl> of(const ChainBlock& block) {
  std::vector<BlockControl> out;
  if (block.type == ChainBlockType::INSERT)
    return out;
  for (int kind = 0; kind <= static_cast<int>(Kind::EqPre); ++kind)
    out.push_back({static_cast<Kind>(kind)});
  for (int band = 0; band < BlockEq::kNumBands; ++band)
    for (const Kind kind : {Kind::EqType, Kind::EqFreq, Kind::EqGain, Kind::EqQ})
      out.push_back({kind, band});
  if (block.type == ChainBlockType::FX)
    for (int i = 0; i < fxSpec(block.fxKind).numParams; ++i)
      out.push_back({Kind::Fx, i});
  return out;
}

ControlSpec spec(const ChainBlock& block, BlockControl control) noexcept {
  switch (control.kind) {
    case Kind::InputGain:
    case Kind::OutputGain:
    case Kind::Mix: return {};
    case Kind::Enabled:
    case Kind::Normalize:
    case Kind::EqEnabled:
    case Kind::EqPre: return {0.0f, 1.0f, false, true};
    case Kind::EqType:
      return {0.0f, static_cast<float>(BlockEq::BandType::HighCut), false, true};
    case Kind::EqFreq: return {BlockEq::kMinFreqHz, BlockEq::kMaxFreqHz, true};
    case Kind::EqGain: return {-BlockEq::kMaxAbsGainDb, BlockEq::kMaxAbsGainDb};
    case Kind::EqQ: return {BlockEq::kMinQ, BlockEq::kMaxQ, true};
    case Kind::Fx: break;
  }
  const FxParamSpec& p = fxParam(block, control);
  const auto unitIs = [&p](const char* unit) { return std::strcmp(p.unit, unit) == 0; };
  // A range that touches zero has no octaves to travel in.
  const bool isLog = p.min > 0.0f && (unitIs("Hz") || unitIs("ms") || unitIs("s") || unitIs(":1"));
  return {p.min, p.max, isLog, p.isSwitch};
}

float get(const ChainBlock& block, BlockControl control) noexcept {
  switch (control.kind) {
    case Kind::Enabled: return block.enabled ? 1.0f : 0.0f;
    case Kind::Normalize: return block.normalizeEnabled ? 1.0f : 0.0f;
    case Kind::InputGain: return block.inputGainNormalized;
    case Kind::OutputGain: return block.outputGainNormalized;
    case Kind::Mix: return block.mixNormalized;
    case Kind::EqEnabled: return block.eq.isEnabled() ? 1.0f : 0.0f;
    case Kind::EqPre: return block.eq.isPre() ? 1.0f : 0.0f;
    case Kind::Fx: return block.fxValues[static_cast<size_t>(control.index)];
    default: return eqValue(block.eq.getBand(control.index), control.kind);
  }
}

void set(ChainBlock& block, BlockControl control, float value) noexcept {
  if (control.kind == Kind::Fx) {
    if (block.fxEngine != nullptr && control.index < fxSpec(block.fxKind).numParams)
      block.fxValues[static_cast<size_t>(control.index)] =
          fxSpec(block.fxKind).sanitize(control.index, value);
    return;
  }
  if (!std::isfinite(value))
    return;
  const auto range = spec(block, control);
  value = juce::jlimit(range.min, range.max, value);
  if (value == get(block, control))
    return;  // an EQ design is not free, and a filter that isn't moved keeps its state
  switch (control.kind) {
    case Kind::Enabled: block.enabled = value >= 0.5f; return;
    case Kind::Normalize: block.normalizeEnabled = value >= 0.5f; return;
    case Kind::InputGain: block.inputGainNormalized = value; return;
    case Kind::OutputGain: block.outputGainNormalized = value; return;
    case Kind::Mix: block.mixNormalized = value; return;
    case Kind::EqEnabled: block.eq.setEnabled(value >= 0.5f); return;
    case Kind::EqPre: block.eq.setPre(value >= 0.5f); return;
    default: break;
  }
  BlockEq::Band band = block.eq.getBand(control.index);
  switch (control.kind) {
    case Kind::EqType: band.type = static_cast<BlockEq::BandType>(juce::roundToInt(value)); break;
    case Kind::EqFreq: band.freqHz = value; break;
    case Kind::EqGain: band.gainDb = value; break;
    default: band.q = value; break;
  }
  block.eq.setBand(control.index, band);
}

float get(const juce::ValueTree& settings, const ChainBlock& block, BlockControl control) {
  const auto number = [](const juce::ValueTree& tree, const char* name, float fallback) {
    const auto value = static_cast<float>(static_cast<double>(tree.getProperty(name, fallback)));
    return std::isfinite(value) ? value : fallback;
  };
  const auto range = spec(block, control);
  float value = 0.0f;
  switch (control.kind) {
    case Kind::Enabled:
    case Kind::Normalize:
    case Kind::Mix: value = number(settings, blockProperty(control.kind), 1.0f); break;
    case Kind::InputGain:
    case Kind::OutputGain: value = number(settings, blockProperty(control.kind), 0.5f); break;
    case Kind::EqEnabled: value = number(settings.getChildWithName("Eq"), "enabled", 1.0f); break;
    case Kind::EqPre: value = number(settings.getChildWithName("Eq"), "pre", 0.0f); break;
    case Kind::Fx: {
      const auto& p = fxParam(block, control);
      value = number(settings.getChildWithName("Fx"), p.id, p.def);
      break;
    }
    default: {
      const auto band = settings.getChildWithName("Eq").getChild(control.index);
      const auto fallback = BlockEq::defaultBands()[static_cast<size_t>(control.index)];
      if (control.kind == Kind::EqType)
        return static_cast<float>(
            band.isValid() ? BlockEq::coerceTypeForBand(
                                 control.index,
                                 BlockEq::bandTypeFromString(band.getProperty("type").toString()))
                           : fallback.type);
      value = number(band, eqProperty(control.kind), eqValue(fallback, control.kind));
      break;
    }
  }
  return juce::jlimit(range.min, range.max, value);
}

void set(juce::ValueTree& settings, const ChainBlock& block, BlockControl control, float value) {
  switch (control.kind) {
    case Kind::Enabled:
    case Kind::Normalize:
      settings.setProperty(blockProperty(control.kind), value >= 0.5f, nullptr);
      return;
    case Kind::InputGain:
    case Kind::OutputGain:
    case Kind::Mix: settings.setProperty(blockProperty(control.kind), value, nullptr); return;
    case Kind::EqEnabled:
      settings.getChildWithName("Eq").setProperty("enabled", value >= 0.5f, nullptr);
      return;
    case Kind::EqPre:
      settings.getChildWithName("Eq").setProperty("pre", value >= 0.5f, nullptr);
      return;
    case Kind::Fx:
      settings.getChildWithName("Fx").setProperty(fxParam(block, control).id, value, nullptr);
      return;
    default: break;
  }
  auto band = settings.getChildWithName("Eq").getChild(control.index);
  if (control.kind == Kind::EqType)
    band.setProperty("type",
                     BlockEq::bandTypeToString(
                         static_cast<BlockEq::BandType>(juce::roundToInt(value))),
                     nullptr);
  else
    band.setProperty(eqProperty(control.kind), static_cast<double>(value), nullptr);
}

juce::String id(const ChainBlock& block, BlockControl control) {
  if (control.kind == Kind::Fx)
    return juce::String("fx.") + fxParam(block, control).id;
  if (isEqBand(control.kind))
    return "eq" + juce::String(control.index) +
           kEqSuffixes[static_cast<int>(control.kind) - static_cast<int>(Kind::EqType)];
  return blockProperty(control.kind);
}

std::optional<BlockControl> fromId(const ChainBlock& block, const juce::String& name) {
  for (const auto control : of(block))
    if (id(block, control) == name)
      return control;
  return std::nullopt;
}

}  // namespace block_controls
