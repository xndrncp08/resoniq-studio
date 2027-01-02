// Giving a macro something to hold: arm a macro, then move the control it
// should take. Where the control stood is where the macro starts, and where it
// was left is where the macro ends. Any control the engine lets a macro hold
// will do, on a block (through ChainStore) or on the console (a parameter).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <optional>
#include <vector>

#include "ChainStore.h"
#include "backend/Backend.h"
#include "core/DelayedCall.h"

namespace t3k::ui {

class MacroLearn {
public:
  struct Listener {
    virtual ~Listener() = default;
    // Armed, let go of, or done.
    virtual void macroLearnChanged() = 0;
    // The macro took hold of a control, or could not (it is full).
    virtual void macroLearned(int /*index*/, bool /*held*/) {}
  };

  MacroLearn(Backend& backend, ChainStore& chain);
  ~MacroLearn();

  int armed() const { return armed_; }  // -1: none
  // The armed one again lets go of it.
  void arm(int index);
  void cancel();

  // A control for the macro without touching it: from where it is now to the
  // end of its travel that is further away.
  bool hold(int index, const juce::var& target);

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  // A console parameter taken in hand.
  struct Ear;

  void touched(const std::string& blockId, const juce::String& target);
  void settle();
  bool give(int index, const juce::var& target, double from, double to, bool atEnd);
  juce::var find(const std::string& blockId, const juce::String& target) const;
  void changed();

  static constexpr int kQuietMs = 300;  // without a write: the hand has left it

  Backend& backend_;
  ChainStore& chain_;
  int armed_ = -1;
  juce::var before_;  // the target as it was when it was first touched
  std::vector<std::unique_ptr<Ear>> ears_;
  DelayedCall quiet_;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
