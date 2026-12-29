#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include "GlidingBiquad.h"

/**
 * Six-band parametric EQ, one per chain block. Runs on the block's wet
 * signal by default (after the model, before the dry/wet mix, so the dry
 * share of Mix stays untouched); the `pre` flag moves it between the
 * block's input gain and its model instead, shaping the signal
 * that drives the amp/IR. Self-contained module: band parameters, biquad
 * coefficient math (RBJ cookbook, mirrored exactly by the editor's
 * plugin/ui/core/EqMath so the drawn curve is the audio truth),
 * processing, and (de)serialization.
 *
 * Threading model: setters run while `chainMutex` is held (the audio thread
 * holds the same lock during processing), so plain members are safe. They
 * run on the message thread, and on the audio thread for a macro or a morph.
 * Neither they nor process() allocate.
 *
 * Glide: a change while the EQ sounds glides (GlidingBiquad.h).
 *
 * Flat-skip: a band that is flat (a bell or shelf at ~0 dB) or bypassed by
 * `enabled` (the EQ power button) glides out of circuit and then costs
 * nothing. Cut bands shape the signal the moment that type is selected. When
 * every band is out, isActive() is false and callers skip process()
 * entirely; a flat EQ costs one branch per audio block.
 */
class BlockEq {
public:
  static constexpr int kNumBands = 6;
  static constexpr float kMinFreqHz = 20.0f;
  static constexpr float kMaxFreqHz = 20000.0f;
  static constexpr float kMaxAbsGainDb = 15.0f;
  static constexpr float kMinQ = 0.1f;
  static constexpr float kMaxQ = 10.0f;

  enum class BandType { LowCut, LowShelf, Bell, HighShelf, HighCut };

  struct Band {
    BandType type{BandType::Bell};
    float freqHz{1000.0f};
    float gainDb{0.0f};
    float q{1.0f};
  };

  /** Guitar/bass-voiced defaults, all flat (0 dB): low shelf 100 Hz, bells at
      250 (mud) / 650 (boxiness) / 1.6k (presence) / 3.5k (bite, tighter Q),
      high shelf 8 kHz (fizz/air). */
  static std::array<Band, kNumBands> defaultBands();

  /**
   * Fixed channel-strip band roles (mirrored by the UI's type selector):
   * band 0 is low cut or low shelf, the last band is high cut or high shelf,
   * everything in between is a bell. Out-of-role types (including anything in
   * older saved state) coerce to the band's shelf/bell.
   */
  static BandType coerceTypeForBand(int index, BandType type);

  BlockEq();

  /** Message thread (under chainMutex). Recomputes coefficients for the given
      sample rate; resets filter state. */
  void prepare(double sampleRate);

  /** Message thread (under chainMutex). Clamps values, recomputes the band's
      coefficients and activity. Returns false for an out-of-range index. */
  bool setBand(int index, const Band& band);

  /** Message thread (under chainMutex). Parses { type, freqHz, gainDb, q }. */
  bool setBandFromVar(int index, const juce::var& bandVar);

  /** Message thread (under chainMutex). Back to flat defaults (and enabled). */
  void resetToDefault();

  /** Message thread (under chainMutex). Bypass toggle: band settings are
      kept; a disabled EQ is skipped exactly like a flat one. */
  void setEnabled(bool shouldBeEnabled);
  bool isEnabled() const { return enabled; }

  /** Message thread (under chainMutex). Position toggle: true = before the
      block's model (after its input gain), false = after the model on the
      wet path (default). Filter state resets on change; the EQ taps a
      different signal point. */
  void setPre(bool shouldBePre);
  bool isPre() const { return pre; }

  const Band& getBand(int index) const { return bands[static_cast<size_t>(index)]; }

  /** Anything for process() to do: a band in circuit, or gliding out of it. */
  bool isActive() const { return running; }

  /** Drop the filters' history. Under chainMutex, any thread. */
  void resetState() noexcept {
    for (auto& f : filters)
      f.resetState();
  }

  /** Audio thread (under chainMutex). Processes up to 2 channels in place.
      Only call when isActive(). */
  void process(juce::AudioBuffer<float>& buffer);

  /** { enabled, pre, bands: [{ type, freqHz, gainDb, q } x6] } for the UI chain state. */
  juce::var toVar() const;

  /** ValueTree persistence (plugin state save/restore). */
  juce::ValueTree toValueTree() const;
  /** `sounding`: the block is mid-note, so filters that keep running keep
      their history. */
  void restoreFromValueTree(const juce::ValueTree& tree, bool sounding = false);

  static juce::String bandTypeToString(BandType type);
  static BandType bandTypeFromString(const juce::String& s);

private:
  static bool isBandActive(const Band& band);
  static Band clampBand(Band band);
  GlidingBiquad::Coefficients design(const Band& band) const;
  /** Point a band's filter at its settings: `glide` there, or be there at
      once with clean history. */
  void updateFilter(size_t index, bool glide);
  void updateFilters(bool glide);

  std::array<Band, kNumBands> bands;
  std::array<GlidingBiquad, kNumBands> filters;
  bool running{false};
  bool enabled{true};
  bool pre{false};
  double sampleRate{48000.0};
};
