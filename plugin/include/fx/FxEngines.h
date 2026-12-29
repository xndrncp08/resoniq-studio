// The pedals that live outside FxEngine.cpp, for FxEngine::create().
#pragma once

#include "FxEngine.h"

namespace fx {

std::unique_ptr<FxEngine> makeFuzz();
std::unique_ptr<FxEngine> makeBassDrive();
std::unique_ptr<FxEngine> makeLimiter();
std::unique_ptr<FxEngine> makeTremolo();
std::unique_ptr<FxEngine> makeVibe();
std::unique_ptr<FxEngine> makeRotary();
std::unique_ptr<FxEngine> makeOctaver();
std::unique_ptr<FxEngine> makeTapeEcho();
std::unique_ptr<FxEngine> makeSpring();
std::unique_ptr<FxEngine> makeShimmer();

}  // namespace fx
