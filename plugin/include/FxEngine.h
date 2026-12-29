// Effect pedals of the chain (ChainBlockType::FX).
//
// An engine makes the wet signal only. Input gain, EQ, dry/wet mix, output
// gain and every click-free fade belong to the block around it (see
// TONE3000Processor::processLane), the same as for NAM and IR blocks.
//
// Engines always run at kChainBaseSampleRate, inside the block's base-rate
// island like IR convolution, so a pedal sounds the same and costs the same
// at every oversampling factor. The pedals that clip oversample themselves.
//
// Threading: construction allocates everything and happens off the audio
// thread. process() and reset() never allocate, lock or throw.
#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <memory>
#include <optional>

enum class FxKind {
  Compressor,
  Boost,
  Overdrive,
  Distortion,
  Wah,
  Phaser,
  Chorus,
  Flanger,
  Delay,
  Reverb,
  Fuzz,
  BassDrive,
  Limiter,
  Tremolo,
  Vibe,
  Rotary,
  Octaver,
  TapeEcho,
  Spring,
  Shimmer
};

inline constexpr int kNumFxKinds = 20;
inline constexpr int kMaxFxParams = 5;

// Values are stored in their own unit (dB, ms, Hz), never normalized, so
// retuning a knob's travel can't move a saved preset.
struct FxParamSpec {
  const char* id = "";
  const char* name = "";
  const char* unit = "";
  float min = 0.0f;
  float max = 1.0f;
  float def = 0.0f;
  float centre = 0.0f;  // value at half the knob's travel; 0 means linear
  bool isSwitch = false;
  // The only values it takes, when there are any: sanitize() picks the nearest.
  int numChoices = 0;
  std::array<float, 3> choices{};
};

using FxValues = std::array<float, kMaxFxParams>;

struct FxSpec {
  FxKind kind;
  const char* id;  // persisted in presets: never change one
  const char* name;
  float defaultMix;
  int numParams;
  std::array<FxParamSpec, kMaxFxParams> params;

  int indexOf(const juce::String& paramId) const noexcept;
  FxValues defaults() const noexcept;
  // Clamped to the parameter's range and snapped to its choices; a non-finite
  // value gives the default.
  float sanitize(int index, float value) const noexcept;
};

const FxSpec& fxSpec(FxKind kind) noexcept;
std::optional<FxKind> fxKindFromId(const juce::String& id) noexcept;

class FxEngine {
public:
  // Knobs are read and LFOs move once per this many samples of the stream, and
  // glide in between. The grid runs on across process() calls, so a pedal
  // sounds bit-identical at every host buffer size.
  static constexpr int kControlBlock = 32;

  static std::unique_ptr<FxEngine> create(FxKind kind);
  virtual ~FxEngine() = default;

  // `independent`: the two channels are separate takes (Dual Mono), so
  // nothing may link or cross them.
  void process(float* const* channels, int numChannels, int numSamples, const FxValues& values,
               bool independent = false) noexcept;

  // Drops all history. Constant time, safe on the audio thread.
  void reset() noexcept;

  // How long the pedal rings after its input stops.
  virtual double tailSeconds(const FxValues&) const noexcept { return 0.0; }

  // Compressor and Limiter gain reduction in dB (>= 0), for their meter.
  float gainReductionDb() const noexcept { return gainReduction.load(std::memory_order_relaxed); }

protected:
  virtual void clear() noexcept = 0;
  // Starts a control block: whatever render() needs for the next kControlBlock
  // samples, for both channels.
  virtual void update(const FxValues& values, int numChannels, bool independent) noexcept = 0;
  // The next numSamples of the current control block.
  virtual void render(float* const* channels, int numChannels, int numSamples) noexcept = 0;

  std::atomic<float> gainReduction{0.0f};

private:
  int untilUpdate = 0;
  int layoutChannels = 0;
  bool layoutIndependent = false;
};
