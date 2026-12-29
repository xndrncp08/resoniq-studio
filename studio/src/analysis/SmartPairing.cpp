#include "studio/analysis/SmartPairing.h"

namespace resoniq {

namespace {

double average(const Thirds& db, double lowHz, double highHz) {
  double sum = 0.0;
  const int first = thirdAt(lowHz), last = thirdAt(highHz);
  for (int b = first; b <= last; ++b) sum += db[static_cast<std::size_t>(b)];
  return sum / (last - first + 1);
}

// Standard deviation of the curve where a guitar lives.
double unevenness(const Thirds& db) {
  const double mean = average(db, 100.0, 5000.0);
  double square = 0.0;
  for (int b = thirdAt(100.0); b <= thirdAt(5000.0); ++b) square += std::pow(db[static_cast<std::size_t>(b)] - mean, 2.0);
  return std::sqrt(square / (thirdAt(5000.0) - thirdAt(100.0) + 1));
}

double outside(double value, const BalanceTarget::Range& r) { return value < r.low ? value - r.low : value > r.high ? value - r.high : 0.0; }

juce::String text(double value) { return juce::String(value, 1); }
juce::String hz(double value) {
  return value < 1000.0 ? juce::String(juce::roundToInt(value)) + " Hz" : juce::String(value / 1000.0, 1) + " kHz";
}

}  // namespace

std::vector<CabMatch> rankCabinets(const CaptureFeatures& amp, const std::vector<CabCandidate>& cabinets, const BalanceTarget& target) {
  std::vector<CabMatch> out;
  if (!amp.valid) return out;
  const double alone = unevenness(amp.responseDb);
  for (const auto& cab : cabinets) {
    if (!cab.features.valid) continue;
    CabMatch m;
    m.id = cab.id;
    m.name = cab.name;
    auto& sum = m.combinedDb;
    for (std::size_t b = 0; b < sum.size(); ++b) sum[b] = amp.responseDb[b] + cab.features.responseDb[b];
    const auto level = static_cast<float>(average(sum, 100.0, 5000.0));
    for (auto& db : sum) db -= level;

    m.lowsDb = static_cast<float>(average(sum, 80.0, 250.0));
    m.midsDb = static_cast<float>(average(sum, 400.0, 1600.0));
    m.presenceDb = static_cast<float>(average(sum, 2500.0, 5000.0));
    m.fizzDb = static_cast<float>(average(sum, 8000.0, 16000.0));
    m.harshDb = m.buildUpDb = -200.0f;
    for (int b = thirdAt(2000.0); b <= thirdAt(5000.0); ++b) {
      // Above both sides: next to a roll-off everything stands above one.
      const auto at = [&](int i) { return sum[static_cast<std::size_t>(i)]; };
      const float peak = at(b) - 0.5f * std::max(at(b - 2) + at(b - 1), at(b + 1) + at(b + 2));
      if (peak > m.harshDb) {
        m.harshDb = peak;
        m.harshHz = static_cast<float>(thirdHz(b));
      }
    }
    for (int b = thirdAt(80.0); b <= thirdAt(250.0); ++b)
      if (const float above = sum[static_cast<std::size_t>(b)] - m.midsDb; above > m.buildUpDb) {
        m.buildUpDb = above;
        m.buildUpHz = static_cast<float>(thirdHz(b));
      }
    m.evennessDb = static_cast<float>(alone - unevenness(sum));

    const std::array<double, 6> misses{outside(m.lowsDb, target.lowsDb),
                                       outside(m.midsDb, target.midsDb),
                                       outside(m.presenceDb, target.presenceDb),
                                       outside(m.fizzDb, target.fizzDb),
                                       std::max(0.0f, m.harshDb - target.harshLimitDb),
                                       std::max(0.0f, m.buildUpDb - target.buildUpLimitDb)};
    double square = 0.0;
    for (const double miss : misses) square += miss * miss;
    m.missDb = static_cast<float>(std::sqrt(square / misses.size()));

    const auto worst = static_cast<std::size_t>(
        std::max_element(misses.begin(), misses.end(), [](double a, double b) { return std::abs(a) < std::abs(b); }) - misses.begin());
    const auto side = [&](const char* where, double value, const BalanceTarget::Range& r) {
      return juce::String(where) + " end up " + text(std::abs(misses[worst])) + " dB too " + (misses[worst] < 0.0 ? "weak" : "strong") +
             " (" + text(value) + " dB, wanted " + text(r.low) + " to " + text(r.high) + ")";
    };
    if (std::abs(misses[worst]) < 0.05)
      m.reason = "Balance lands in the target: lows " + text(m.lowsDb) + ", mids " + text(m.midsDb) + ", presence " + text(m.presenceDb) + " dB";
    else if (worst == 0) m.reason = side("Lows", m.lowsDb, target.lowsDb);
    else if (worst == 1) m.reason = side("Mids", m.midsDb, target.midsDb);
    else if (worst == 2) m.reason = side("Presence frequencies", m.presenceDb, target.presenceDb);
    else if (worst == 3) m.reason = side("Highs above 8 kHz", m.fizzDb, target.fizzDb);
    else if (worst == 4) m.reason = "A harsh peak: " + text(m.harshDb) + " dB above its surroundings at " + hz(m.harshHz);
    else m.reason = "Low end piles up: " + text(m.buildUpDb) + " dB above the mids at " + hz(m.buildUpHz);
    if (std::abs(m.evennessDb) >= 0.5f)
      m.reason += juce::String("; the cab ") + (m.evennessDb > 0.0f ? "evens out" : "adds to") + " the amp's curve by " +
                  text(std::abs(m.evennessDb)) + " dB";
    out.push_back(m);
  }
  std::sort(out.begin(), out.end(), [](const CabMatch& a, const CabMatch& b) {
    if (a.missDb < b.missDb || b.missDb < a.missDb) return a.missDb < b.missDb;
    if (a.evennessDb < b.evennessDb || b.evennessDb < a.evennessDb) return a.evennessDb > b.evennessDb;
    return a.id < b.id;
  });
  return out;
}

}  // namespace resoniq
