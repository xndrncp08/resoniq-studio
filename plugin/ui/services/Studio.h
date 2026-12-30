// The workstation as the interface uses it: the open session, the transport and
// what went wrong, each told to whoever draws it. `available()` is false in a
// plugin, where none of this exists.
//
// Edits to the session go through edit(), so they can be undone. To read it,
// take data(): it never changes under the reader.
#pragma once

#include <memory>

#include "AudioDeviceStore.h"
#include "Toast.h"
#include "UiClock.h"
#include "UiPrefs.h"
#include "backend/Backend.h"

namespace t3k::ui {

class Studio : private UiClock::Listener {
public:
  struct Listener {
    virtual ~Listener() = default;
    // The session was opened, closed or edited, or the transport started,
    // stopped, or changed its settings.
    virtual void studioChanged() = 0;
    // The play head moved. At most once a frame.
    virtual void playHeadMoved() {}
  };

  Studio(Backend&, UiClock&, UiPrefs&, AudioDeviceStore&, Toast&);
  ~Studio() override;

  bool available() const { return station_ != nullptr; }
  resoniq::Workstation& workstation() const { return *station_; }
  Backend& backend() const { return backend_; }

  // Transport
  bool isPlaying() const { return station_->transport.isPlaying(); }
  bool isRecording() const { return station_->isRecording(); }
  // Counting in, or waiting for the disk.
  bool isStarting() const { return station_->isStarting(); }
  std::int64_t position() const { return station_->transport.position(); }
  resoniq::Tempo tempo() const { return station_->transport.tempo(); }
  void togglePlay();
  // Onto the armed tracks. Makes a session first if there is none, so that the
  // idea is caught and named later.
  void toggleRecord();
  void toStart() { station_->seek(0); }
  void toggleLoop();
  // One drag of a tempo is one step to undo: `gesture` names it.
  void setTempo(resoniq::Tempo, const juce::String& gesture = {});
  // "3.2.08" (bar, beat, hundredths of a beat), or "0:04.25".
  juce::String positionText(bool bars) const;

  // Session
  std::shared_ptr<const resoniq::SessionData> data() const;
  juce::String sessionName() const;  // empty with none open
  bool create(const juce::String& name);
  bool open(const juce::File& folder);
  // Goes back to one of Session::backups() of the open session.
  bool restore(const juce::File& backup);
  bool close();
  bool edit(const juce::String& name, const std::function<bool(resoniq::SessionData&)>&, const juce::String& gesture = {});
  bool undo();
  bool redo();
  juce::Array<juce::File> recentSessions() const;  // that still exist, newest first

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  void tick() override;
  void changed();
  bool report(const juce::Result&);  // true if all went well
  void remember(const juce::File& folder);

  struct State {
    bool playing{false}, recording{false}, starting{false}, click{false}, drums{false};
    double bpm{0.0};
    int beats{0}, unit{0};
    bool operator==(const State&) const = default;
  };
  State state() const;

  Backend& backend_;
  UiClock& clock_;
  UiPrefs& prefs_;
  AudioDeviceStore& device_;
  Toast& toast_;
  resoniq::Workstation* station_;
  State seen_;
  std::int64_t shown_{0};
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
