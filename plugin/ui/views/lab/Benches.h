// The Lab's instruments, each in a file of its own.
#pragma once

#include <memory>

#include "Bench.h"

namespace t3k::ui::lab {

std::unique_ptr<Bench> makeMatchBench(Services&);
std::unique_ptr<Bench> makeScopeBench(Services&);
std::unique_ptr<Bench> makeCheckBench(Services&);
std::unique_ptr<Bench> makePassportBench(Services&);
std::unique_ptr<Bench> makeBlindBench(Services&);
std::unique_ptr<Bench> makeAtlasBench(Services&);
std::unique_ptr<Bench> makeBreedBench(Services&);

}  // namespace t3k::ui::lab
