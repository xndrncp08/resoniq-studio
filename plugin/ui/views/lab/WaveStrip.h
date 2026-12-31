// A recording as a strip of its loudness, with how far it has played. Given
// `onPart`, a stretch of it is chosen here too: drag the stretch, one of its
// ends, or a new one; with the keyboard the arrows move it a second, with
// Shift they make it longer or shorter.
#pragma once

#include "Bench.h"
#include "services/Phrase.h"

namespace t3k::ui::lab {

class WaveStrip : public juce::Component {
public:
  static constexpr int kHeight = 44;

  explicit WaveStrip(const juce::String& name);

  void setWave(std::vector<float> peaks, double seconds);
  void setPart(juce::Range<double> seconds);
  void setPlayed(std::optional<double> at);  // 0..1 of the part, or of the whole
  // Being recorded: the wave fills `seconds` from the left, in amber.
  void setLive(bool live);
  // While the hand is still on it, then once it lets go.
  std::function<void(juce::Range<double>, bool done)> onPart;

  void paint(juce::Graphics& g) override;
  void mouseMove(const juce::MouseEvent& e) override;
  void mouseDown(const juce::MouseEvent& e) override;
  void mouseDrag(const juce::MouseEvent& e) override;
  void mouseUp(const juce::MouseEvent& e) override;
  bool keyPressed(const juce::KeyPress& key) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  enum class Grip { none, start, end, whole, fresh };
  Grip gripAt(float x) const;
  float xOf(double seconds) const;
  double secondsAt(float x) const;
  void move(juce::Range<double> part, bool done);

  std::vector<float> peaks_;
  double seconds_ = 0;
  juce::Range<double> part_, held_;
  std::optional<double> played_;
  bool live_ = false;
  Grip grip_ = Grip::none;
};

// 0:07
juce::String clock(double seconds);

// One of the sounds an instrument works with: its name, its wave, and the keys
// for it.
class SoundModule : public Module {
public:
  WaveStrip wave;
  Key first, second, play;

  SoundModule(const juce::String& title, const juce::String& waveName, const juce::String& firstLabel, help::Key firstHint, Key::Glyph firstGlyph,
              const juce::String& secondLabel, help::Key secondHint, Key::Glyph secondGlyph, help::Key playHint);
  int bodyHeight(int) override { return WaveStrip::kHeight + 8 + Key::kHeight; }
  void resized() override;
};
// The session's guitar takes, to choose one from.
void openTakes(MenuHolder& menu, juce::Component& at, Services& services, std::function<void(const DryTake&)> onChoose);

// A phrase while it is recorded, on a whole glass: large enough to see from
// where one plays, along a scale of the time there is.
std::vector<Mark> captureMarks();
void paintCapture(juce::Graphics& g, juce::Rectangle<float> area, const PhraseCapture& capture);

}  // namespace t3k::ui::lab
