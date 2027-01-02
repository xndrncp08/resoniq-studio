// The rendered equipment: pedals, amplifiers, cabinets, microphones and
// console parts, made by design/equipment. Images are decoded and resampled
// once per size at the display's own pixel density, then drawn pixel for
// pixel; the full-size original is not kept.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <optional>
#include <vector>

namespace t3k::ui::equipment {

// Measurements of one render. Points are fractions of the image.
struct Shot {
  juce::Point<float> sizeCm;
  std::vector<juce::Point<float>> knobs, speakers;
  std::optional<juce::Point<float>> lamp, stomp, pivot;
  juce::var raw;  // the rest, for the one view that needs it

  float aspect() const { return sizeCm.x / sizeCm.y; }
};

// Editor-lifetime cache; same rule as Fonts::Cache. Message thread only.
struct Cache {
  struct Entry {
    juce::String name;
    int width = 0, height = 0;  // device px, zero height keeps the source aspect
    juce::Image image;
    juce::uint32 lastUse = 0;
  };
  std::vector<Entry> entries;
  std::map<juce::String, Shot> shots;
  juce::uint32 uses = 0;
  // The window is being resized: draw from the nearest size there is rather
  // than resample for every step on the way. The owner redraws once it rests.
  bool moving = false;
};
using Hold = juce::SharedResourcePointer<Cache>;

// Measurements by name, or nullptr when there is no such render.
const Shot* shot(const juce::String& name);
bool exists(const juce::String& name);

// The largest box of the render's shape inside `area`.
juce::Rectangle<float> fit(const juce::String& name, juce::Rectangle<float> area,
                           juce::Justification just = juce::Justification::centred);

// Draws the render to fill `box`. Unknown names draw nothing.
void draw(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> box, float opacity = 1.0f);

// Fills `area` with a render that repeats, each `height` tall, from its top
// left corner.
void tile(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, float height);

}  // namespace t3k::ui::equipment
