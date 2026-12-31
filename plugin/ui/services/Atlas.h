// The Lab's map of tones: what the app holds of captures and cabinets, how
// each measures, which lie close together and which cabinets go with an amp.
// Measuring is one tone at a time off the message thread, each kept on disk as
// soon as it is done, so it can be stopped at any point. Message thread.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "../../include/ToneShelf.h"
#include "Background.h"
#include "studio/analysis/SmartPairing.h"
#include "studio/analysis/ToneAtlas.h"

namespace t3k::ui {

class Services;

class Atlas {
public:
  enum class Kind { captures, cabinets };
  using Held = ToneShelf::Held;

  explicit Atlas(Services& services);
  ~Atlas();

  // The view is up: looks through what is there now, then measures what is new.
  void attend(std::function<void()> onChange);
  // It is gone: nothing goes on measuring, and the rig is the rig again.
  void leave();

  // Which map is out, and the tone picked on each.
  Kind kind() const { return kind_; }
  void setKind(Kind kind);
  const juce::String& picked() const { return picked_[index(kind_)]; }
  void pick(const juce::String& id);

  // Those with a place. A tone that could not be measured has none.
  const resoniq::ToneAtlas::Map& map() const { return maps_[index(kind_)]; }
  const Held* find(const juce::String& id) const;
  // The tone's name, or the capture's where several are of one tone.
  juce::String name(const juce::String& id) const;
  const resoniq::CaptureFeatures* features(const juce::String& id) const;
  std::vector<resoniq::ToneAtlas::Neighbour> near(const juce::String& id, int count) const;
  // What sets it apart from the others on its map, "darker, soft attack".
  juce::String character(const juce::String& id) const;
  // The cabinets that suit an amp, best first. Empty for anything else.
  std::vector<resoniq::CabMatch> cabinetsFor(const juce::String& id, int count) const;

  // Looking and measuring.
  bool looking() const { return looking_; }
  int measured() const { return done_; }
  int toMeasure() const { return done_ + static_cast<int>(waiting_.size()); }
  bool measuring() const { return !waiting_.empty() && work_.busy(); }
  void stop();
  void goOn();
  int unreadable() const { return static_cast<int>(problems_.size()); }

  // Folders of the player's own, looked through with the rest.
  const juce::StringArray& folders() const { return folders_; }
  void addFolder(const juce::File& folder);
  void removeFolder(const juce::String& path);

  // Whether the rig plays it, and as part of it or to try only.
  enum class InRig { no, coming, trying, part };
  InRig inRig(const juce::String& id) const;
  // Plays it where it would go: in place of the amp, pedal or cabinet that is
  // there, or in a free slot.
  void hear(const juce::String& id);
  bool keep();
  void back();
  const juce::String& problem() const { return problem_; }

private:
  static size_t index(Kind kind) { return static_cast<size_t>(kind); }
  void look();
  void found(std::vector<Held> all);
  void next();
  void chart(size_t which);
  juce::File file(size_t which) const;
  std::string slotFor(const Held& held) const;
  void changed();

  Services& services_;
  std::function<void()> onChange_;
  const std::shared_ptr<ToneShelf> shelf_;
  std::map<juce::String, Held> held_;
  // Every measurement ever made, and of those the ones that are here.
  std::array<resoniq::ToneAtlas, 2> known_, atlases_;
  std::array<resoniq::ToneAtlas::Map, 2> maps_;
  std::array<juce::String, 2> picked_;
  Kind kind_ = Kind::captures;
  std::vector<juce::String> waiting_;  // to be measured, the next one last
  std::map<juce::String, juce::String> problems_;
  juce::StringArray folders_;
  juce::String problem_, coming_;
  int done_ = 0;
  bool looking_ = false, paused_ = false;
  int mine_ = 0;     // the model whose audition was started here
  int unsaved_ = 0;  // measurements
  void save();
  const std::shared_ptr<std::mutex> shelfLock_ = std::make_shared<std::mutex>();  // for list and open
  Background work_{juce::Thread::Priority::low}, reading_;
};

}  // namespace t3k::ui
