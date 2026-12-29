#include "studio/analysis/BlindAudition.h"

#include "studio/analysis/Loudness.h"
#include "studio/analysis/Spectrum.h"

namespace resoniq {

std::optional<BlindAudition::Candidate> BlindAudition::measure(const juce::String& id, const juce::AudioBuffer<float>& audio, double sampleRate) {
  if (audio.getNumChannels() < 1) return {};
  // Mono comes out of both speakers.
  const float* both[]{audio.getReadPointer(0), audio.getReadPointer(std::min(1, audio.getNumChannels() - 1))};
  // DC alone would still read as a loudness, from the thump of its start.
  const auto count = static_cast<std::size_t>(audio.getNumSamples());
  if (acPower(both[0], count) + acPower(both[1], count) < 1e-7) return {};
  LoudnessMeter meter;
  meter.prepare(sampleRate);
  meter.process(both, 2, audio.getNumSamples());
  if (const auto lufs = meter.integrated()) return Candidate{id, *lufs};
  return {};
}

juce::Result BlindAudition::begin(Mode newMode, std::vector<Candidate> list, std::uint64_t seed) {
  const auto count = static_cast<int>(list.size());
  if (count < kLeast || count > kMost)
    return juce::Result::fail("A blind audition takes " + juce::String(kLeast) + " to " + juce::String(kMost) + " sounds, not " + juce::String(count));
  float quietest = list[0].lufs;
  for (const auto& c : list) {
    if (!std::isfinite(c.lufs)) return juce::Result::fail(c.id + " has no loudness to match");
    quietest = std::min(quietest, c.lufs);
  }
  candidates = std::move(list);
  gains.clear();
  for (const auto& c : candidates) gains.push_back(quietest - c.lufs);
  votes.assign(candidates.size(), 0);
  order.resize(candidates.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
  random.seed(seed);
  mode = newMode;
  chosen = given = correct = trials = 0;
  deal();
  return juce::Result::ok();
}

void BlindAudition::deal() {
  // Written out, because the standard library's shuffle may differ from one
  // system to the next and a seed must always give the same deal.
  if (mode == Mode::preference)
    for (std::size_t i = order.size() - 1; i > 0; --i) std::swap(order[i], order[static_cast<std::size_t>(random() % (i + 1))]);
  xIsA = (random() >> 63) != 0;
  chosen = 0;
}

juce::Result BlindAudition::startPreference(std::vector<Candidate> list, std::uint64_t seed) {
  return begin(Mode::preference, std::move(list), seed);
}

juce::Result BlindAudition::startAbx(const Candidate& a, const Candidate& b, int count, std::uint64_t seed) {
  if (count < 1 || count > kMostTrials) return juce::Result::fail("Choose 1 to " + juce::String(kMostTrials) + " trials");
  const auto result = begin(Mode::abx, {a, b}, seed);
  if (result.wasOk()) trials = count;
  return result;
}

int BlindAudition::playing() const noexcept {
  if (mode == Mode::abx) return chosen == 2 ? (xIsA ? 0 : 1) : chosen;
  return mode == Mode::preference ? order[static_cast<std::size_t>(chosen)] : 0;
}

void BlindAudition::vote() {
  if (mode != Mode::preference) return;
  ++votes[static_cast<std::size_t>(playing())];
  ++given;
  deal();
}

void BlindAudition::answer(bool saysA) {
  if (mode != Mode::abx || isComplete()) return;
  correct += saysA == xIsA ? 1 : 0;
  ++given;
  deal();
}

std::optional<BlindAudition::Results> BlindAudition::reveal() {
  if (!isRunning() || given == 0) return {};
  Results out;
  out.answers = given;
  if (mode == Mode::abx) {
    out.correct = correct;
    out.pValue = guessingChance(correct, given);
  }
  for (std::size_t i = 0; i < candidates.size(); ++i) out.scores.push_back({candidates[i].id, votes[i], gains[i]});
  std::stable_sort(out.scores.begin(), out.scores.end(), [](const auto& a, const auto& b) { return a.votes > b.votes; });
  mode = Mode::idle;
  return out;
}

double BlindAudition::guessingChance(int right, int count) noexcept {
  count = std::clamp(count, 0, kMostTrials);
  // Walk the binomial row from its far end, where terms are smallest.
  double term = std::pow(0.5, count), sum = 0.0;
  for (int k = count; k >= std::max(0, right); --k) {
    sum += term;
    term *= static_cast<double>(k) / (count - k + 1);
  }
  return std::min(1.0, sum);
}

}  // namespace resoniq
