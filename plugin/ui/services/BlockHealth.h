// What is wrong with a block, for its gear on the bench and for the
// inspector: it clips, it was silenced for a broken signal, or the engine
// switched it off. Clips come from the meters' latches and the switch-off from
// the chain; the faults are counted by the engine and asked for twice a
// second, while something listens.
#pragma once

#include <juce_events/juce_events.h>

#include <map>
#include <string>

#include "ChainStore.h"
#include "MeterStore.h"
#include "UiClock.h"
#include "backend/Backend.h"
#include "core/Help.h"

namespace t3k::ui {

enum class BlockTrouble { none, hotIn, hotOut, fault, off };

// One or two words for the gear, and the reason with what to do about it.
juce::String troubleWord(BlockTrouble trouble);
const juce::String& troubleReason(BlockTrouble trouble);

class BlockHealth : private UiClock::Listener {
public:
  struct Listener {
    virtual ~Listener() = default;
    virtual void blockHealthChanged(const std::string& blockId) = 0;
  };

  BlockHealth(Backend& backend, UiClock& clock, ChainStore& chain, MeterStore& meters);
  ~BlockHealth() override { clock_.removeListener(this); }

  BlockTrouble of(const std::string& blockId) const;
  // Seen: quiet until it happens again. A block that is off stays off.
  void clear(const std::string& blockId);

  void addListener(Listener* l);
  void removeListener(Listener* l);

private:
  static constexpr juce::uint32 kPollMs = 500;
  struct Faults {
    juce::int64 count = 0, seen = 0;
  };

  void tick() override;
  void readFaults();
  void notify();

  Backend& backend_;
  UiClock& clock_;
  ChainStore& chain_;
  MeterStore& meters_;
  std::map<std::string, Faults> faults_;
  std::map<std::string, BlockTrouble> shown_;
  juce::uint32 lastPoll_ = 0;
  bool read_ = false;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
