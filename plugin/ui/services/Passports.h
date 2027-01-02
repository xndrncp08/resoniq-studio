// The guitars the app knows. It measures one while it is played, keeps them
// in a file, and sets the input and the gate for the one in hand. Message
// thread.
#pragma once

#include <juce_events/juce_events.h>

#include <functional>
#include <optional>

#include "studio/Workstation.h"
#include "studio/analysis/GuitarPassport.h"

namespace t3k::ui {

class Services;

class Passports : private juce::Timer {
public:
  using Stage = resoniq::GuitarPassport::Stage;
  struct Tuning {
    juce::String name;
    std::vector<int> notes;
  };
  static const std::vector<Tuning>& tunings();
  static juce::String tuningName(const std::vector<int>& notes);

  explicit Passports(Services& services);
  ~Passports() override;

  // The bench is up. What it measures is given up when it goes.
  void attend(std::function<void()> onChange);
  void leave();

  // The book. One of them is in hand, or none: a new guitar.
  const std::vector<resoniq::Instrument>& guitars() const { return book_.instruments; }
  const resoniq::Instrument* inHand() const;
  void take(std::optional<size_t> guitar);
  void rename(const juce::String& name);
  void remove();
  // The last one that was removed or measured over, and its way back.
  juce::String lost() const { return lost_ ? lost_->name : juce::String(); }
  void bringBack();
  void setTuning(const std::vector<int>& notes);
  const std::vector<int>& tuning() const { return tuning_; }

  // Measuring
  void start(const juce::String& name);
  void stop();
  void again();   // the part that went wrong
  void finish();  // the open strings, with those that were heard
  bool measuring() const { return isTimerRunning(); }
  const resoniq::GuitarPassport& passport() const { return passport_; }
  float level() const { return level_; }  // peak of the last moment, dBFS

  // What the guitar in hand asks for, and whether the rig is set so.
  struct Settings {
    resoniq::PassportSettings wanted;
    double inputDb = 0, gateDb = 0;  // as the rig has them
    bool gateOn = false, set = false;
  };
  std::optional<Settings> settings() const;
  void use();
  bool canPutBack() const { return before_.has_value(); }
  void putBack();

  // Why something did not work, until the next step.
  const juce::String& problem() const { return problem_; }

private:
  void timerCallback() override;
  void keep(resoniq::Instrument guitar);
  void save();
  void changed();
  double shown(const char* parameter) const;
  void set(const char* parameter, double value);

  Services& services_;
  resoniq::Workstation& station_;
  resoniq::PassportBook book_;
  resoniq::GuitarPassport passport_;
  std::optional<size_t> hand_;
  std::vector<int> tuning_{resoniq::Instrument().tuning};
  std::optional<resoniq::Instrument> lost_;
  struct Before { double input, gate; };
  std::optional<Before> before_;
  std::array<std::vector<float>, resoniq::AudioTap::kChannels> read_;
  size_t side_ = 0;
  double rate_ = 0;
  float level_ = -120.0f;
  juce::int64 lostSamples_ = 0;
  juce::String problem_;
  std::function<void()> onChange_;
};

}  // namespace t3k::ui
