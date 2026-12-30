// What leaves the session: the mix or its tracks as audio files, or the whole
// session in one file for someone else.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "Exchange.h"
#include "Keys.h"
#include "Task.h"
#include "services/Services.h"
#include "services/UiClock.h"

namespace t3k::ui::track {

class ExportDeck : public juce::Component, private UiClock::Listener {
public:
  static constexpr int kHeading = 34;
  enum class What { mix, stems, session };

  explicit ExportDeck(Services&);
  ~ExportDeck() override;

  int heightFor(int width) const;
  void sync();  // the session was edited

  void choose(What);
  What what() const { return what_; }
  const resoniq::ExportSettings& settings() const { return settings_; }
  // Into this file, or for the tracks this folder. Then says what came of it.
  void exportTo(const juce::File&);
  bool isRunning() const { return task_.isRunning(); }
  const juce::String& message() const { return message_; }

  std::function<void()> onClose, onResize;  // onResize: heightFor() may have changed

  void paint(juce::Graphics&) override;
  void resized() override;

private:
  // Keys of which one is lit.
  struct Group {
    juce::String name;
    std::vector<std::unique_ptr<TinyKey>> keys;
    std::function<int()> lit;
    juce::Rectangle<int> box;
    int width() const;
  };
  void addGroup(const juce::String& name, std::vector<std::pair<juce::String, juce::String>> words, help::Key, std::function<void(int)> pick, std::function<int()> lit);
  int layOut(int width, bool place);
  void light();
  void browse();
  void say(const juce::String& text, const juce::File& made = {});
  void tick() override;

  Services& services_;
  What what_ = What::mix;
  bool loop_ = false;
  resoniq::ExportSettings settings_;
  std::vector<std::unique_ptr<Group>> groups_;
  TinyKey close_, go_, show_;
  juce::Rectangle<int> goBox_;
  juce::String message_;
  juce::File made_;
  float progress_ = 0.0f;
  std::unique_ptr<juce::FileChooser> chooser_;
  Task task_;
};

}  // namespace t3k::ui::track
