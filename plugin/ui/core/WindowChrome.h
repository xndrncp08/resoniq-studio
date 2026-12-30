// The window's own title bar in Studio's graphite, so that the instrument runs
// to the edge of its window. macOS only.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace t3k::ui {

void tintTitleBar(juce::ComponentPeer& peer, juce::Colour colour);

// The person asked macOS for less movement.
bool reducedMotion();

}  // namespace t3k::ui
