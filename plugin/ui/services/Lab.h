// What the Lab has found, kept while the player is elsewhere in the app: its
// view goes away with every change of view. Message thread.
#pragma once

#include <memory>

#include "Atlas.h"
#include "BlindTest.h"
#include "Passports.h"
#include "ToneMatching.h"
#include "studio/analysis/Microscope.h"

namespace t3k::ui {

// How Breed was set last.
struct BreedSettings {
  float amount = 0.3f;
  int mate = -1;  // a snapshot to cross with, or none
  bool gains = true, eq = true, effects = true;  // what may change
};

struct Lab {
  std::unique_ptr<resoniq::Microscope::Reading> frozen;  // Scope's picture to compare with
  // Each is made when its instrument is first opened.
  std::unique_ptr<ToneMatching> match;
  std::unique_ptr<Passports> passports;
  std::unique_ptr<BlindTest> blind;
  std::unique_ptr<Atlas> atlas;
  BreedSettings breed;
};

}  // namespace t3k::ui
