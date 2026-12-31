// A blind choice between sounds: snapshots or presets, each playing the same
// phrase, or takes of the session. All of them equally loud, and nobody is
// told which is which until the end. Message thread.
#pragma once

#include <functional>
#include <optional>

#include "Background.h"
#include "Phrase.h"
#include "studio/analysis/BlindAudition.h"

namespace t3k::ui {

class Services;

class BlindTest {
public:
  enum class Kind { snapshots, presets, takes };
  enum class Stage { choosing, preparing, listening, revealed };
  struct Candidate {
    juce::String id, name;
    bool on = false;
  };

  explicit BlindTest(Services& services);
  ~BlindTest();

  void attend(std::function<void()> onChange);
  void leave();  // stops the work and the sound; a test under way is kept

  // What there is to choose between
  Kind kind() const { return kind_; }
  void setKind(Kind kind);
  const std::vector<Candidate>& candidates() const { return candidates_; }
  void choose(size_t candidate, bool on);
  int chosen() const;
  const Phrase& phrase() const { return phrase_; }
  void setPhrase(Phrase phrase);
  void takeFrom(const DryTake& take);
  bool needsPhrase() const { return kind_ != Kind::takes; }

  Stage stage() const { return stage_; }
  bool canStart() const;
  void start();
  void stop();  // back to choosing
  float progress() const { return work_.progress(); }

  // Listening. The slots say nothing about what is in them.
  int slots() const;
  int selected() const;
  void select(int slot);  // and hears it
  bool isPlaying() const;
  void setPlaying(bool on);
  double playedTo() const;
  void vote();  // the one that is heard
  int rounds() const { return blind_.answersGiven(); }
  void reveal();

  // After that, most votes first
  struct Score {
    size_t candidate = 0;
    juce::String name;
    int votes = 0;
    float louderDb = 0;     // than the quietest, before they were made equal
  };
  const std::vector<Score>& scores() const { return scores_; }
  // Those left out because they are the same sound as another.
  const juce::StringArray& same() const { return same_; }
  const std::vector<size_t>& leftOut() const { return leftOut_; }
  // Puts the one that is heard into the rig. Takes stay where they are.
  bool canUse() const { return stage_ == Stage::revealed && kind_ != Kind::takes; }
  void use();

  const juce::String& problem() const { return problem_; }

private:
  struct Rendered {
    size_t candidate = 0;
    Audio audio;  // at the device's rate
    resoniq::BlindAudition::Candidate measured;
  };
  void list();
  void ready(std::vector<Rendered> made, double rate, juce::String why);
  void sendVoices();
  void hear();
  void changed();

  Services& services_;
  Kind kind_ = Kind::snapshots;
  Stage stage_ = Stage::choosing;
  std::vector<Candidate> candidates_;
  Phrase phrase_;
  Background work_;
  resoniq::BlindAudition blind_;
  std::vector<Rendered> voices_;
  std::vector<float> gains_;
  double rate_ = 0;
  std::vector<Score> scores_;
  std::vector<size_t> leftOut_;
  int shown_ = 0;  // of the scores
  bool playing_ = false;
  juce::StringArray same_;
  juce::String problem_;
  std::function<void()> onChange_;
};

}  // namespace t3k::ui
