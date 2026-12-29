// The console knobs: rendered hardware (core/Equipment.h) with a live pointer
// and a lit value ring.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "core/Equipment.h"

namespace t3k::ui {

enum class KnobTone { primary, secondary };

// Holds the rendered layers for as long as an editor exists, and no longer.
// On Windows these images are Direct2D-backed: a process-lifetime static would
// release the last one inside DllMain, where tearing down the D3D device
// deadlocks on the loader lock (Cubase froze on every project close). So the
// cache is a SharedResourcePointer that every editor holds.
using KnobFaceCacheHold = equipment::Hold;

// Paints the knob into `box` (square). `angleDeg` is the pointer angle in
// degrees clockwise from noon (-135..135); `arcFromDeg` is where the value
// arc grows from (noon for centred knobs, -135 for the rest).
void drawKnobFace(juce::Graphics& g, juce::Rectangle<float> box, float angleDeg, float arcFromDeg,
                  KnobTone tone);

// A pedal's knob in place on its enclosure: `box` is the render's own 3.6 cm
// frame at the panel's scale. No ring; the pedal's knobs read by their line.
void drawPedalKnob(juce::Graphics& g, juce::Rectangle<float> box, float angleDeg);

}  // namespace t3k::ui
