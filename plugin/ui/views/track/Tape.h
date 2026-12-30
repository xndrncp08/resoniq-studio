// How a recording looks: a length of tape, cut at the slant of a splice. What
// was played stands above its middle line in ivory, the same part through the
// rig hangs below it in the brown of the oxide.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Timeline.h"
#include "Waveforms.h"
#include "core/Theme.h"
#include "studio/recording/SessionData.h"

namespace t3k::ui::track::tape {

inline constexpr float kSlant = 7.0f;  // the console's seams have the same
inline constexpr int kOver = 4;        // a clip's component is this much wider at each end, for its slanted cuts
inline constexpr int kTitle = 17;      // the strip its name is on

inline const juce::Colour kDry = theme::kWhite;
inline const juce::Colour kWet{0xffc27a3c};

struct Look {
  bool selected = false, over = false, muted = false, recording = false;
};

// The outline: `box` is the clip from its start to its end. A fade is a corner
// cut away, so two that cross show each other. `perPoint` is samples to a point.
juce::Path outline(juce::Rectangle<float> box, const resoniq::Clip* fades = nullptr, double perPoint = 1.0);
void drawBody(juce::Graphics&, juce::Rectangle<float> box, const Look&, const resoniq::Clip* fades = nullptr, double perPoint = 1.0);

// One of a take's two recordings.
struct Strip {
  const Waveforms::Shape* shape = nullptr;
  std::int64_t origin = 0;              // the timeline position of the file's first sample
  std::int64_t start = 0, end = 0;      // what is heard of it, on the timeline
  double gain = 1.0;
  const resoniq::Clip* fades = nullptr;  // null: none
};
// From `middle` upwards or downwards, no further than `reach`. `x0` is where
// the timeline's x 0 falls. Only what the clip region of `g` needs.
void drawWave(juce::Graphics&, const Timeline&, const Strip&, float x0, float middle, float reach, bool up, juce::Colour);

// Both recordings of a take as the clip plays it, one above the other.
void drawTake(juce::Graphics&, const Timeline&, const resoniq::Clip&, const resoniq::Take&, const Waveforms::Shape* dry,
              const Waveforms::Shape* wet, float x0, juce::Rectangle<float> area, float strength);

// The gain of a clip's fades and of the clip itself.
float gainAt(const resoniq::Clip&, std::int64_t position);
juce::String gainText(double db);  // "+1.5"

}  // namespace t3k::ui::track::tape
