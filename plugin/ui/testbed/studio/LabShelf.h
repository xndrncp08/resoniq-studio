// A shelf of made-up amps, pedals and cabinets for the testbed. They are run
// and measured by the real analysis, so the map they make is a real one.
#pragma once

#include "../../../include/ToneShelf.h"

namespace t3k::ui::testbed {

struct ShelfOptions {
  bool empty = false;  // nothing but the rig
  std::atomic<int> pauseMs{0};  // added measurement delay
};
// `rig` gives the chain payload, whose captures come first.
std::unique_ptr<ToneShelf> makeLabShelf(std::function<juce::var()> rig, std::shared_ptr<const ShelfOptions> options);

}  // namespace t3k::ui::testbed
