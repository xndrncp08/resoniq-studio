// The practice tools as the interface uses them: what the engine cannot be
// asked for (levels, edited patterns, which file the song is), kept from one
// start to the next, and what goes on while the tray is closed: a footswitch,
// and a cleared loop that can still be brought back.
//
// Only with a workstation (Studio::available()); in a plugin nothing here may
// be called.
#pragma once

#include <array>
#include <functional>
#include <vector>

#include "Studio.h"
#include "core/DelayedCall.h"
#include "studio/practice/TapTempo.h"

namespace t3k::ui {

class Practice : private Backend::Listener {
public:
  struct Listener {
    virtual ~Listener() = default;
    // Any setting, pattern or loop was changed, by hand or by foot.
    virtual void practiceChanged() = 0;
  };

  Practice(Studio&, UiPrefs&, Toast&);
  ~Practice() override;

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

  // --- Metronome ---------------------------------------------------------------
  using Accent = resoniq::Metronome::Accent;
  struct Click {
    float level{0.7f};
    int subdivision{1}, countIn{1};
  };
  const Click& click() const { return click_; }
  void setClick(const Click&);
  void setAccent(int beat, Accent);
  void setMetre(int beatsPerBar, int beatUnit);
  bool clickSounds() const;  // with the transport, or on its own
  // By itself, with the transport stopped, until it is switched off.
  void startClick();
  void stopClick();
  void tap(double seconds);

  // --- Drums -------------------------------------------------------------------
  const resoniq::DrumProject& drums() const { return drums_; }
  int pattern() const { return pattern_; }
  const resoniq::DrumPattern& shownPattern() const { return drums_.patterns[static_cast<size_t>(pattern_)]; }
  // Also puts the transport in the pattern's metre, so that the metronome and
  // the drums agree on where the bar begins.
  void choosePattern(int index);
  bool metreAgrees() const;
  void matchMetre();
  // Each edit can be taken back; those with the same non-empty `gesture`, one
  // drag, as one.
  void editDrums(const std::function<void(resoniq::DrumProject&)>&, const juce::String& gesture = {});
  bool canUndoDrums() const { return !drumsBefore_.empty(); }
  void undoDrums();
  bool isBuiltIn(int index) const { return index < static_cast<int>(builtIn_.patterns.size()); }
  bool isEdited(int index) const;  // a built-in pattern that is no longer as it came
  void resetPattern();
  void copyPattern();  // of its own, and chosen
  void deletePattern();  // one of the user's own
  float drumLevel() const { return drumLevel_; }
  void setDrumLevel(float);
  bool songMode() const { return songMode_; }
  void setSongMode(bool);  // an empty song begins with the chosen pattern

  // --- Looper ------------------------------------------------------------------
  using LoopState = resoniq::Looper::State;
  struct Loop {
    float level{1.0f}, pan{0.0f};
    bool reverse{false}, half{false};
  };
  int loop() const { return loop_; }  // the one the switch works on
  void selectLoop(int track);
  const Loop& loopSettings(int track) const { return loops_[static_cast<size_t>(track)]; }
  void setLoopSettings(int track, const Loop&);
  bool barQuantise() const { return barQuantise_; }
  void setBarQuantise(bool);
  // A cleared loop reads as empty, though it can still come back.
  LoopState loopState(int track) const;
  bool hasLoop(int track) const;
  // The one switch: record, then play, then overdub, and play again.
  void stomp();
  void stopLoop();
  void stopAllLoops();  // or starts them again together, if none runs
  bool anyLoopRuns() const;
  void undoLoop();
  void redoLoop();
  // Kept by the engine until the next loop is recorded; until then
  // restoreLoop() has it back.
  void clearLoop();
  bool canRestoreLoop(int track) const { return cleared_[static_cast<size_t>(track)]; }
  void restoreLoop();
  bool saveLoop(const juce::File&, bool allOfThem);
  bool loopToTrack();  // as a new audio track of the session, from this bar

  // --- Backing track -------------------------------------------------------------
  struct Song {
    juce::File file;
    float level{0.8f};
    double speed{1.0}, semitones{0.0};
    double loopStart{0.0}, loopEnd{0.0};  // seconds
    bool loopOn{false};
  };
  const Song& song() const { return song_; }
  bool hasSong() const { return station().backing.lengthSeconds() > 0.0; }
  const juce::String& songError() const { return songError_; }  // why `song().file` could not be opened
  bool openSong(const juce::File&);
  void reopenSong();  // the last one, if it is not open; when the tray first needs it
  void closeSong();
  void setSong(const Song&);  // everything but the file
  // Tied to the transport: plays, stops and is found along with the timeline.
  bool songFollows() const { return songFollows_; }
  void setSongFollows(bool);
  bool songPlays() const;
  void playSong();  // or stops it. Tied to the transport it counts in first.
  double songPosition() const;
  void seekSong(double seconds);

private:
  void studioControlPressed(const juce::String& targetId) override;
  resoniq::Workstation& station() const { return studio_.workstation(); }
  void changed(bool keep = true);
  void restore();
  void save();
  void sendDrums();
  void sendSong(const Song& before);
  void forgetCleared();

  Studio& studio_;
  UiPrefs& prefs_;
  Toast& toast_;
  juce::ListenerList<Listener> listeners_;
  DelayedCall saver_;

  Click click_;
  resoniq::TapTempo tapTempo_;
  juce::String tapGesture_;

  const resoniq::DrumProject builtIn_;
  resoniq::DrumProject drums_;
  std::vector<resoniq::DrumProject> drumsBefore_;
  juce::String drumGesture_;
  int pattern_{0};
  float drumLevel_{0.8f};
  bool songMode_{false};

  std::array<Loop, resoniq::Looper::kTracks> loops_;
  std::array<bool, resoniq::Looper::kTracks> cleared_{};
  int loop_{0};
  bool barQuantise_{false};

  Song song_;
  juce::String songError_;
  bool songFollows_{false};
};

}  // namespace t3k::ui
