// Comparing sounds without knowing which is which, at equal loudness. Holds
// the shuffling, the gains and the score; the caller does the playing.
// Message thread.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <optional>
#include <random>
#include <vector>

namespace resoniq {

class BlindAudition {
public:
  static constexpr int kLeast = 2, kMost = 8, kMostTrials = 1000;

  struct Candidate {
    juce::String id;
    float lufs{0.0f};  // integrated loudness, BS.1770
  };
  // Render every candidate from the same performance before measuring. Empty
  // when there is too little sound to measure.
  static std::optional<Candidate> measure(const juce::String& id, const juce::AudioBuffer<float>& audio, double sampleRate);

  // The listener sees slots 0, 1, 2... Each vote deals them out afresh.
  juce::Result startPreference(std::vector<Candidate> candidates, std::uint64_t seed);
  // The listener hears A, B and X, and says which of the two X is.
  juce::Result startAbx(const Candidate& a, const Candidate& b, int trials, std::uint64_t seed);

  bool isRunning() const noexcept { return mode != Mode::idle; }
  int slots() const noexcept { return mode == Mode::abx ? 3 : static_cast<int>(order.size()); }  // for ABX: A, B, X
  void select(int slot) noexcept { chosen = juce::jlimit(0, std::max(0, slots() - 1), slot); }
  int selected() const noexcept { return chosen; }

  // For the player only, never for the screen: which candidate to play, in
  // the order they were given, and how loud. Every gain is a cut, down to
  // the quietest candidate, so matching cannot clip.
  int playing() const noexcept;
  float gainDb() const noexcept { return isRunning() ? gains[static_cast<std::size_t>(playing())] : 0.0f; }

  void vote();                // preference: the selected slot is the best of this round
  void answer(bool xIsA);     // ABX: nothing tells the listener whether it was right
  int answersGiven() const noexcept { return given; }
  bool isComplete() const noexcept { return mode == Mode::abx && given >= trials; }

  struct Results {
    struct Score { juce::String id; int votes{0}; float gainDb{0.0f}; };
    std::vector<Score> scores;  // preference, most votes first
    int answers{0};
    int correct{0};             // ABX
    // ABX: how often plain guessing does at least this well. Under 0.05 is
    // the usual mark for a difference that was really heard.
    std::optional<double> pValue;
  };
  // Ends the session and lifts the blindfold. Empty when none is running or
  // nothing was answered.
  std::optional<Results> reveal();

  // Chance of `correct` or more out of `trials` coin tosses, exact.
  static double guessingChance(int correct, int trials) noexcept;

private:
  enum class Mode { idle, preference, abx };
  juce::Result begin(Mode newMode, std::vector<Candidate> newCandidates, std::uint64_t seed);
  void deal();

  Mode mode{Mode::idle};
  std::vector<Candidate> candidates;
  std::vector<float> gains;
  std::vector<int> votes;
  std::vector<int> order;     // slot to candidate
  std::mt19937_64 random;
  bool xIsA{false};
  int chosen{0}, given{0}, correct{0}, trials{0};
};

}  // namespace resoniq
