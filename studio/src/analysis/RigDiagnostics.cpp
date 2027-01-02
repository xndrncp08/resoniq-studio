#include "studio/analysis/RigDiagnostics.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace resoniq {

namespace {

using Severity = Finding::Severity;
using Kind = Finding::Kind;

// juce::String(v, 0) writes every decimal there is.
juce::String text(double v, int decimals = 1) { return decimals > 0 ? juce::String(v, decimals) : juce::String(juce::roundToInt(v)); }
juce::String percent(double v) { return juce::String(juce::roundToInt(100.0 * v)) + "%"; }

template <typename T>
bool given(const std::optional<T>& v) { return v && std::isfinite(*v); }

}  // namespace

std::vector<Finding> diagnoseRig(const RigFacts& rig) {
  std::vector<Finding> out;
  const auto add = [&](Severity severity, Kind kind, int block, double weight, juce::String title, juce::String evidence, juce::String fix) {
    out.push_back({severity, kind, std::move(title), std::move(evidence), std::move(fix), block, static_cast<float>(weight)});
  };
  const auto clips = [](std::int64_t n) { return juce::String(n) + (n == 1 ? " sample" : " samples"); };

  // --- Converters ---
  const float inputPeak = given(rig.inputPeakDb) ? *rig.inputPeakDb : -200.0f;
  if (rig.inputClips > 0)
    add(Severity::problem, Kind::inputClipping, -1, 3.0, "The input is clipping", clips(rig.inputClips) + " hit full scale at the interface",
        "Turn the input gain on the interface down by about 6 dB. Nothing after the converter can repair this");
  const float outputPeak = given(rig.outputPeakDb) ? *rig.outputPeakDb : -200.0f;
  if (rig.outputClips > 0 || outputPeak > 0.0f)
    add(Severity::problem, Kind::outputClipping, -1, 2.5, "The output is clipping",
        (outputPeak > 0.0f ? "Peaks reach " + text(outputPeak) + " dBFS" : clips(rig.outputClips) + " went over full scale") +
            " at the interface, which stops at 0",
        "Lower the output level by " + text(std::max(0.0f, outputPeak) + 1.0f) + " dB");

  // --- Each block ---
  std::map<int, double> laneLatency;
  double blockMicros = 0.0;
  int heaviest = -1, slowest = -1;
  const auto count = static_cast<int>(rig.blocks.size());
  const auto at = [&](int i) -> const BlockFacts& { return rig.blocks[static_cast<std::size_t>(i)]; };
  // The block right before this one in its lane that is switched on
  const auto before = [&](int i) {
    int found = -1;
    for (int j = 0; j < count; ++j)
      if (!at(j).bypassed && at(j).lane == at(i).lane && at(j).position < at(i).position && (found < 0 || at(j).position > at(found).position))
        found = j;
    return found;
  };
  for (int i = 0; i < count; ++i) {
    const auto& b = at(i);
    laneLatency[b.lane] += b.latencySamples;
    if (b.latencySamples > 0 && (slowest < 0 || b.latencySamples > at(slowest).latencySamples)) slowest = i;
    if (b.bypassed) continue;
    if (given(b.cpuMicros)) {
      blockMicros += *b.cpuMicros;
      if (heaviest < 0 || *b.cpuMicros > *at(heaviest).cpuMicros) heaviest = i;
    }
    if (b.clippedSamples > 0)
      add(Severity::problem, Kind::blockClipping, i, 2.0, b.name + " is clipping",
          clips(b.clippedSamples) + " cut off inside it" + (given(b.peakInDb) ? ", with peaks of " + text(*b.peakInDb) + " dBFS going in" : juce::String()),
          "Lower the level going into " + b.name + (given(b.peakInDb) && *b.peakInDb > 0.0f ? " by " + text(*b.peakInDb + 1.0) + " dB" : juce::String()));

    if (b.kind == BlockFacts::Kind::amp && given(b.peakInDb)) {
      if (*b.peakInDb > 0.0f)
        add(Severity::warning, Kind::tooHot, i, 1.0 + *b.peakInDb / 6.0, b.name + " is driven past its capture",
            "Peaks of " + text(*b.peakInDb) + " dBFS go in; a capture has only learned what happens up to 0",
            "Lower the level going into " + b.name + " by " + text(*b.peakInDb + 1.0) + " dB, and use a hotter capture for more gain");
      // Only while someone plays: a quiet room is not a fault.
      else if (*b.peakInDb < -36.0f && inputPeak > -50.0f) {
        const bool fromTheStart = inputPeak < -36.0f;
        add(Severity::warning, Kind::tooQuiet, i, (-36.0 - *b.peakInDb) / 6.0, b.name + " gets very little signal",
            "Peaks of " + text(*b.peakInDb) + " dBFS go in" +
                (fromTheStart ? ", and the interface only delivers " + text(inputPeak) : ", though the interface delivers " + text(inputPeak)) + " dBFS",
            fromTheStart ? "Raise the input gain on the interface until hard playing peaks near -12 dBFS"
                         : "Something before " + b.name + " turns the signal down by " + text(inputPeak - *b.peakInDb) + " dB. Raise its output");
      }
    }

    if (b.kind == BlockFacts::Kind::cabinet)
      for (int j = 0; j < count; ++j)
        if (!at(j).bypassed && at(j).kind == BlockFacts::Kind::amp && at(j).lane == b.lane && at(j).position > b.position) {
          add(Severity::warning, Kind::cabinetBeforeAmp, i, 1.5, "A cabinet comes before the amp",
              b.name + " sits at position " + juce::String(b.position + 1) + ", " + at(j).name + " at " + juce::String(at(j).position + 1),
              "Move " + b.name + " after " + at(j).name + ". An amp fed through a speaker loses its top end before it can work on it");
          break;
        }

    if (given(b.nativeSampleRate) && !b.resampled && rig.sampleRate > 0.0 && *b.nativeSampleRate > 0.0 &&
        std::abs(*b.nativeSampleRate - rig.sampleRate) > 1.0) {
      const double shift = 12.0 * std::log2(rig.sampleRate / *b.nativeSampleRate);
      add(Severity::problem, Kind::sampleRateMismatch, i, 1.0 + std::abs(shift) / 12.0, b.name + " runs at the wrong sample rate",
          "It was made at " + text(*b.nativeSampleRate / 1000.0) + " kHz and runs at " + text(rig.sampleRate / 1000.0) +
              " kHz without conversion, so its whole voicing sits " + text(std::abs(shift)) + " semitones too " + (shift > 0.0 ? "high" : "low"),
          "Set the interface to " + text(*b.nativeSampleRate / 1000.0) + " kHz, or turn on resampling for this block");
    }

    // Reported where it starts; the blocks after it only pass it on.
    if (given(b.dcOffset) && std::abs(*b.dcOffset) > 0.01f) {
      const int previous = before(i);
      if (previous < 0 || !given(at(previous).dcOffset) || std::abs(*at(previous).dcOffset) < 0.5f * std::abs(*b.dcOffset))
        add(Severity::warning, Kind::dcOffset, i, std::abs(*b.dcOffset) / 0.05, b.name + " adds a DC offset",
            "Its output sits " + percent(std::abs(*b.dcOffset)) + " of full scale off centre, which costs headroom and clicks when switched",
            "Put a low cut at 20 to 30 Hz after " + b.name);
    }
  }

  // --- Lanes against each other ---
  for (const auto& pair : rig.lanes) {
    if (!std::isfinite(pair.correlation) || !std::isfinite(pair.firstDb) || !std::isfinite(pair.secondDb)) continue;
    if (std::max(pair.firstDb, pair.secondDb) < -70.0f) continue;
    // Level of the mix against the same two lanes without any relation
    const double a = std::pow(10.0, pair.firstDb / 20.0), b = std::pow(10.0, pair.secondDb / 20.0);
    const double kept = (a * a + b * b + 2.0 * std::clamp(pair.correlation, -1.0f, 1.0f) * a * b) / (a * a + b * b);
    const double lost = -10.0 * std::log10(std::max(1e-4, kept));
    if (lost < 1.5) continue;
    add(lost > 6.0 ? Severity::problem : Severity::warning, Kind::phaseCancellation, -1, lost / 3.0,
        "Lanes " + juce::String(pair.first + 1) + " and " + juce::String(pair.second + 1) + " cancel each other",
        "Their correlation is " + text(pair.correlation, 2) + ", so the mix is " + text(lost) + " dB quieter than it should be",
        "Flip the polarity of lane " + juce::String(pair.second + 1) + ", or line the two up with phase alignment");
  }

  // --- Time ---
  if (rig.sampleRate > 0.0 && rig.blockSize > 0) {
    const double budget = 1e6 * rig.blockSize / rig.sampleRate;
    const double used = given(rig.chainMicros) ? *rig.chainMicros : blockMicros, share = used / budget;
    if (share > 0.6 || rig.dropouts > 0) {
      const double part = heaviest >= 0 && used > 0.0 ? *at(heaviest).cpuMicros / used : 0.0;
      const bool dominates = part > 0.5 && share > 0.5;
      juce::String evidence = "Each buffer leaves " + text(budget, 0) + " microseconds and the rig needs " + text(used, 0) + " (" + percent(share) + ")";
      if (heaviest >= 0) evidence += "; " + at(heaviest).name + " takes " + percent(part) + " of that";
      if (rig.dropouts > 0) evidence = juce::String(rig.dropouts) + (rig.dropouts == 1 ? " dropout. " : " dropouts. ") + evidence;
      // With time to spare, whatever interrupted the audio was not the rig.
      const juce::String fix = share < 0.5 ? "The rig itself has time to spare. Close other busy apps, or raise the buffer size one step"
                               : dominates ? "Use a lighter version of " + at(heaviest).name + ", or raise the buffer size"
                                           : juce::String("Raise the buffer size, or bypass blocks you do not hear");
      add(share > 0.9 || rig.dropouts > 0 ? Severity::problem : Severity::warning, Kind::cpu, dominates ? heaviest : -1, share / 0.6,
          rig.dropouts > 0 ? "Audio is dropping out" : "The rig is close to the CPU limit", evidence, fix);
    }

    double chain = 0.0;
    for (const auto& [lane, samples] : laneLatency) chain = std::max(chain, samples);
    const double toMs = 1000.0 / rig.sampleRate, total = (chain + rig.deviceLatencySamples) * toMs;
    if (total > 12.0) {
      const bool blocks = slowest >= 0 && chain > rig.deviceLatencySamples;
      add(total > 25.0 ? Severity::problem : Severity::warning, Kind::latency, blocks ? slowest : -1, total / 12.0, "The delay is long enough to feel",
          text(total) + " ms from string to speaker: " + text(rig.deviceLatencySamples * toMs) + " ms in the interface and " + text(chain * toMs) + " ms in the blocks",
          blocks ? "Bypass " + at(slowest).name + ", which adds " + text(at(slowest).latencySamples * toMs) + " ms"
                 : juce::String("Lower the buffer size"));
    }
  }

  std::stable_sort(out.begin(), out.end(), [](const Finding& a, const Finding& b) {
    return a.severity != b.severity ? a.severity < b.severity : a.weight > b.weight;
  });
  return out;
}

}  // namespace resoniq
