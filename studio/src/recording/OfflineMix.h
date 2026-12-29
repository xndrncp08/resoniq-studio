// The player's mix without the player: the same layers and the same mixing
// code, read straight from disk.
#pragma once

#include "studio/recording/ClipLayer.h"
#include "studio/recording/MixPlan.h"

namespace resoniq::rec {

class OfflineMix : private MixSource {
public:
  static constexpr int kMaxBlock = 4096;

  // Starts at `from`. With `only`, every other track is silent.
  OfflineMix(const SessionData& d, const juce::File& audioFolder, std::int64_t from, int only = -1)
      : plan(d), buffers(plan.numBuses, kMaxBlock), files(audioFolder, d.sampleRate), position(from) {
    for (std::size_t i = 0; i < d.tracks.size(); ++i) {
      const bool wanted = only < 0 || only == static_cast<int>(i);
      layers.push_back(wanted && plan.strips[i].gain.audible ? ClipLayer::of(d.tracks[i], false, d.sampleRate) : ClipLayer());
      paths.emplace_back(from, 0, 0);
    }
  }

  void render(float* left, float* right, int n) {
    juce::FloatVectorOperations::clear(left, n);
    juce::FloatVectorOperations::clear(right, n);
    mixBlock(plan, buffers, *this, position, true, left, right, n);
    position += n;
  }
  const juce::StringArray& problems() const noexcept { return files.problems(); }

private:
  bool pull(int strip, float* left, float* right, int n) noexcept override {
    const auto i = static_cast<std::size_t>(strip);
    if (layers[i].parts.empty()) return false;
    paths[i].render(layers[i], files, left, right, n);
    return true;
  }

  MixPlan plan;
  MixBuffers buffers;
  AudioFiles files;
  std::vector<ClipLayer> layers;
  std::vector<LayerPath> paths;
  std::int64_t position;
};

}  // namespace resoniq::rec
