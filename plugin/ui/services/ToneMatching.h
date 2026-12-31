// Match: a recording the player likes the sound of, a phrase played on their
// own guitar, and what to change in the rig to bring the two together
// (resoniq::matchTone). The phrase is kept dry and sent through the rig as it
// is now, so every change to the rig is measured again without playing again.
// Lives in Services, so it outlasts its view. Message thread.
#pragma once

#include <optional>
#include <vector>

#include "Background.h"
#include "ChainStore.h"
#include "Phrase.h"
#include "studio/analysis/ToneMatch.h"

namespace t3k::ui {

class Services;

class ToneMatching : private juce::Timer {
public:
  static constexpr double kMostSeconds = 60.0;  // of the reference

  struct Reference {
    juce::File file;
    juce::String name;
    double seconds = 0;        // the whole file
    std::vector<float> peaks;  // over the whole file
    juce::Range<double> part;  // that is compared
  };
  // One suggestion as a setting of the rig as it stands.
  struct Move {
    resoniq::ToneSuggestion what;
    juce::String name, figure, why;
    bool possible = true;  // false: advice, nothing here can do it
    bool on = true;
  };

  explicit ToneMatching(Services&);
  ~ToneMatching() override;

  // The two sides
  void openReference(const juce::File&);
  void setPart(juce::Range<double> seconds);
  void clearReference();
  const std::optional<Reference>& reference() const { return reference_; }
  void setPhrase(Phrase);
  void takeFrom(const DryTake&);  // of the open session
  void clearPhrase();
  const Phrase& phrase() const { return phrase_; }

  // What came of it. `profile()` is the reference alone, before there is
  // anything to compare it with.
  const std::optional<resoniq::ToneMatchResult>& result() const { return result_; }
  const std::optional<resoniq::ToneProfile>& profile() const { return profile_; }
  const std::vector<Move>& moves() const { return moves_; }
  const juce::String& eqBlockName() const { return eqName_; }
  // Mean difference of the bands both of them play in, in dB. `otherwise`: on
  // the other side of the moves, once they were applied.
  std::optional<float> apart() const { return apart_; }
  std::optional<float> otherwise() const { return before_; }
  // What the chosen EQ moves change at these frequencies, in dB, for the glass.
  std::vector<double> change(const std::vector<double>& hz) const;

  bool busy() const { return reading_.busy() || work_.busy() || waiting_; }
  float progress() const { return reading_.busy() ? reading_.progress() : work_.progress(); }
  void cancel();
  const juce::String& problem() const { return problem_; }

  void choose(size_t move, bool on);
  bool canApply() const;
  void apply();
  // After apply, for as long as the rig is not changed elsewhere: hear it with
  // and without. One step of the rig's own undo, back and forth.
  bool applied() const { return applied_; }
  bool hearingAfter() const { return after_; }
  void hear(bool after);
  void keep();  // done comparing: what is left to change is worked out afresh

  // Listening: the reference, or the phrase through the rig, equally loud.
  enum class Voice { reference, you };
  bool canPlay(Voice) const;
  std::optional<Voice> playing() const;
  double playedTo() const;  // 0..1 of what is playing
  void play(std::optional<Voice>);  // none: stop

  // The bench is up: the rig is watched, and measured again when it changes.
  void attend(std::function<void()> onChange);
  void leave();

private:
  void timerCallback() override;
  void measure();
  void readPart();
  void adopt(resoniq::ToneMatchResult);
  void changed() { if (onChange_) onChange_(); }
  // Everything that decides how the rig sounds, to tell whether it changed.
  juce::String rigNow() const;

  // The blocks whose EQ takes the moves, the ones whose input drives the amp,
  // and the pedal that makes a room.
  struct Hosts {
    std::vector<std::string> eq, amp;
    std::string room;
    juce::String eqName, whyNoEq;
  };
  Hosts hosts() const;

  Services& services_;
  std::optional<Reference> reference_;
  Audio referenceAudio_;  // the part, at its own rate
  double referenceRate_ = 0;
  Audio referenceHeard_, youHeard_;  // at the device's rate
  double heardRate_ = 0;
  Phrase phrase_;
  std::optional<resoniq::ToneMatchResult> result_;
  std::optional<resoniq::ToneProfile> profile_;
  resoniq::EqBands base_{};  // the EQ that was on when it was measured
  std::vector<Move> moves_;
  std::optional<float> apart_, before_;
  juce::String problem_, eqName_;
  // The rig as measured, as it was at the last look, and on either side of
  // the moves.
  juce::String measured_, seen_, beforeMoves_, afterMoves_;
  bool waiting_ = false;  // for the rig to come to rest
  bool applied_ = false, after_ = false;
  std::optional<Voice> voice_;
  std::function<void()> onChange_;
  Background work_, reading_;
};

resoniq::EqBand toStudio(const EqBand&);
EqBand toUi(const resoniq::EqBand&);

}  // namespace t3k::ui
