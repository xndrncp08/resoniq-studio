#include "RigGenetics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "BlockEq.h"

namespace {

using Kind = BlockControl::Kind;

// splitmix64. A gene's draw depends on the seed and on which gene it is,
// not on how many were drawn before, so a lock changes nothing else.
juce::uint64 scramble(juce::uint64 x) noexcept {
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}
float draw(juce::uint64 seed, juce::uint64 key) noexcept {  // 0..1
  return static_cast<float>(scramble(seed ^ scramble(key)) >> 40) / static_cast<float>(1 << 24);
}

// How much louder a control's whole travel makes a rig, in dB. Measured on
// plucked notes through the pedals and an amp capture where it isn't the
// unit's own meaning, and rather too high than too low. `eitherWay`: which
// way it goes depends on the rest of the rig.
struct Loudness {
  float db;
  bool eitherWay = false;
};

Loudness loudnessOf(const Gene& gene) noexcept {
  const auto is = [](const char* a, const char* b) { return std::strcmp(a, b) == 0; };
  switch (gene.control.kind) {
    // A driven amp evens most of its input out; a clean one doesn't.
    case Kind::InputGain: return {gene.isAmp ? 24.0f : 48.0f};
    case Kind::OutputGain: return {48.0f};
    case Kind::Mix: return {10.0f, true};
    case Kind::EqGain: return {10.0f};  // one band of six
    case Kind::EqFreq:
    case Kind::EqQ: return {3.0f, true};
    case Kind::Fx: break;
    default: return {0.0f};
  }
  if (gene.spec.isSwitch)
    return {0.0f};
  if (is(gene.unit, "dB"))
    return {gene.spec.max - gene.spec.min};
  if (is(gene.param, "drive"))
    return {14.0f};
  if (is(gene.param, "position") || is(gene.param, "resonance"))
    return {15.0f, true};  // a wah
  return {4.0f, true};
}

}  // namespace

RigGenetics::Group RigGenetics::groupOf(BlockControl control) noexcept {
  switch (control.kind) {
    case Kind::Normalize:
    case Kind::InputGain:
    case Kind::OutputGain:
    case Kind::Mix: return Group::Gains;
    case Kind::Enabled:
    case Kind::Fx: return Group::Effects;
    default: return Group::Eq;
  }
}

float RigGenetics::travelOf(const ControlSpec& spec, float value) noexcept {
  const float travel = spec.isLog ? std::log(value / spec.min) / std::log(spec.max / spec.min)
                                  : (value - spec.min) / (spec.max - spec.min);
  return juce::jlimit(0.0f, 1.0f, travel);
}

float RigGenetics::reachOf(const Gene& gene) noexcept {
  if (gene.spec.isSwitch)
    return 0.0f;
  switch (gene.control.kind) {
    case Kind::InputGain: return (gene.isAmp ? 9.0f : 3.0f) / 48.0f;  // dB
    case Kind::OutputGain: return 3.0f / 48.0f;
    case Kind::Mix: return 0.25f;
    case Kind::EqGain: return 0.15f;  // 4.5 dB
    case Kind::EqFreq:
    case Kind::EqQ: return 0.1f;  // an octave
    default: break;
  }
  if (std::strcmp(gene.unit, "dB") == 0)
    return 0.12f;
  if (gene.spec.isLog)
    return 0.25f;  // under two octaves of a delay's time
  return *gene.unit == 0 ? 0.4f : 0.3f;  // drive and tone knobs; percentages
}

bool RigGenetics::isHeard(size_t index, const std::vector<float>& values) const {
  const Gene& gene = genes[index];
  const auto valueOf = [&](Kind kind, int which, float missing) {
    for (size_t i = 0; i < genes.size(); ++i)
      if (genes[i].block == gene.block && genes[i].control == BlockControl{kind, which})
        return values[i];
    return missing;
  };
  if (valueOf(Kind::Enabled, 0, 1.0f) < 0.5f)
    return false;
  if (gene.control.kind == Kind::Mix)
    return values[index] > 0.0f && values[index] < 1.0f;
  if (groupOf(gene.control) != Group::Eq)
    return true;
  if (valueOf(Kind::EqEnabled, 0, 1.0f) < 0.5f)
    return false;
  const auto type = static_cast<BlockEq::BandType>(
      juce::roundToInt(valueOf(Kind::EqType, gene.control.index, 2.0f)));
  const bool isCut = type == BlockEq::BandType::LowCut || type == BlockEq::BandType::HighCut;
  const bool isFlat = std::abs(valueOf(Kind::EqGain, gene.control.index, 0.0f)) < 0.05f;
  // An amp's flat bands are the rig's tone controls at noon.
  return gene.control.kind == Kind::EqGain ? !isCut && (!isFlat || gene.isAmp) : isCut || !isFlat;
}

std::pair<float, float> RigGenetics::levelShift(const std::vector<float>& from,
                                                const std::vector<float>& to) const {
  float up = 0.0f, down = 0.0f;
  for (size_t i = 0; i < genes.size(); ++i) {
    const auto [db, eitherWay] = loudnessOf(genes[i]);
    const float shift = db * (travelOf(genes[i].spec, to[i]) - travelOf(genes[i].spec, from[i]));
    up += eitherWay ? std::abs(shift) : std::max(0.0f, shift);
    down += eitherWay ? std::abs(shift) : std::max(0.0f, -shift);
  }
  return {up, down};
}

// What the blocks that are on add to the level, to compare two parents by.
float RigGenetics::levelOf(const std::vector<float>& values) const {
  float level = 0.0f;
  for (size_t i = 0; i < genes.size(); ++i) {
    const Gene& gene = genes[i];
    const auto [db, eitherWay] = loudnessOf(gene);
    if (eitherWay || db == 0.0f || !isHeard(i, values))
      continue;
    const bool isGain = groupOf(gene.control) == Group::Gains;
    const float unity = isGain                                 ? 0.5f
                        : gene.spec.min < 0.0f && !gene.spec.isLog ? travelOf(gene.spec, 0.0f)
                                                               : 0.0f;
    level += db * (travelOf(gene.spec, values[i]) - unity);
  }
  return level;
}

std::vector<float> RigGenetics::cross(juce::uint64 seed) const {
  std::vector<float> child;
  for (const auto& gene : genes)
    child.push_back(gene.a);

  // A block apart from its EQ, and its EQ: 2 units a block.
  const auto unitOf = [](const Gene& gene) {
    return gene.block * 2 + (groupOf(gene.control) == Group::Eq ? 1 : 0);
  };
  std::vector<int> fromA, fromB;  // the units that differ
  for (const auto& gene : genes) {
    const int unit = unitOf(gene);
    if (gene.locked || gene.a == gene.b ||
        std::find(fromA.begin(), fromA.end(), unit) != fromA.end() ||
        std::find(fromB.begin(), fromB.end(), unit) != fromB.end())
      continue;
    (draw(seed, 0xC205500ull + static_cast<juce::uint64>(unit)) < 0.5f ? fromA : fromB)
        .push_back(unit);
  }
  // Something of each, if there is enough to share.
  if (fromA.size() + fromB.size() > 1 && (fromA.empty() || fromB.empty())) {
    auto& all = fromA.empty() ? fromB : fromA;
    auto& none = fromA.empty() ? fromA : fromB;
    const auto one = static_cast<size_t>(draw(seed, 0xC2055ull) * static_cast<float>(all.size()));
    none.push_back(all[std::min(one, all.size() - 1)]);
    std::erase(all, none.front());
  }

  const auto take = [&](std::vector<float>& values, int unit, bool b) {
    for (size_t i = 0; i < genes.size(); ++i)
      if (unitOf(genes[i]) == unit && !genes[i].locked)
        values[i] = b ? genes[i].b : genes[i].a;
  };
  std::vector<float> parentB = child;
  for (const auto* units : {&fromA, &fromB})
    for (const int unit : *units)
      take(parentB, unit, true);
  const float levelA = levelOf(child), levelB = levelOf(parentB);
  for (const int unit : fromB)
    take(child, unit, true);

  // Two halves can be far louder together than either parent was. Give
  // back the worst until the child is level with them; all of it given
  // back is the first parent.
  const auto excess = [&](const std::vector<float>& values) {
    const float level = levelOf(values);
    return std::max({0.0f, level - std::max(levelA, levelB) - kLevelGuardDb,
                     std::min(levelA, levelB) - kLevelGuardDb - level});
  };
  while (excess(child) > 0.0f && !fromB.empty()) {
    size_t best = 0;
    float least = std::numeric_limits<float>::max();
    for (size_t i = 0; i < fromB.size(); ++i) {
      auto without = child;
      take(without, fromB[i], false);
      if (const float left = excess(without); left < least) {
        least = left;
        best = i;
      }
    }
    take(child, fromB[best], false);
    fromB.erase(fromB.begin() + static_cast<std::ptrdiff_t>(best));
  }
  return child;
}

std::vector<float> RigGenetics::breed(juce::uint32 seed, int index, float amount) const {
  const juce::uint64 own =
      scramble((static_cast<juce::uint64>(seed) << 32) | static_cast<juce::uint32>(index));
  auto child = cross(own);
  if (!(amount > 0.0f))
    return child;
  amount = std::min(amount, 1.0f);

  struct Move {
    size_t gene;
    float from, by;  // travel
    float up, down;  // dB
    bool isLevel;    // a plain gain, first to give way
  };
  std::vector<Move> moves;
  for (size_t i = 0; i < genes.size(); ++i) {
    const Gene& gene = genes[i];
    const float reach = reachOf(gene);
    if (gene.locked || reach == 0.0f || !isHeard(i, child))
      continue;
    const auto key = (static_cast<juce::uint64>(gene.block) << 16) |
                     (static_cast<juce::uint64>(gene.control.kind) << 8) |
                     static_cast<juce::uint64>(gene.control.index);
    float by = amount * reach * (2.0f * draw(own, key) - 1.0f);
    const float from = travelOf(gene.spec, child[i]);
    if (from + by < 0.0f || from + by > 1.0f)
      by = -by;  // at the end of the travel the other way is open
    const auto [db, eitherWay] = loudnessOf(gene);
    const float shift = db * by;
    moves.push_back({i, from, by, eitherWay ? std::abs(shift) : std::max(0.0f, shift),
                     eitherWay ? std::abs(shift) : std::max(0.0f, -shift),
                     groupOf(gene.control) == Group::Gains && !gene.isAmp});
    if (gene.isAmp && gene.control.kind == Kind::OutputGain)
      moves.back().isLevel = true;
  }

  // The level guard: character first, then what room it leaves the gains.
  float roomUp = kLevelGuardDb, roomDown = kLevelGuardDb;
  for (const bool isLevel : {false, true}) {
    float up = 0.0f, down = 0.0f;
    for (const auto& move : moves)
      if (move.isLevel == isLevel) {
        up += move.up;
        down += move.down;
      }
    const float shareUp = up > roomUp ? roomUp / up : 1.0f;
    const float shareDown = down > roomDown ? roomDown / down : 1.0f;
    for (auto& move : moves)
      if (move.isLevel == isLevel) {
        const float share =
            std::min(move.up > 0.0f ? shareUp : 1.0f, move.down > 0.0f ? shareDown : 1.0f);
        move.by *= share;
        roomUp -= move.up * share;
        roomDown -= move.down * share;
      }
    roomUp = std::max(0.0f, roomUp);
    roomDown = std::max(0.0f, roomDown);
  }

  for (const auto& move : moves) {
    const auto& spec = genes[move.gene].spec;
    child[move.gene] =
        spec.between(spec.min, spec.max, juce::jlimit(0.0f, 1.0f, move.from + move.by));
  }
  return child;
}
