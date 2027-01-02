#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <functional>
#include <vector>

#include "Macros.h"

/**
 * MIDI CC / note → target mapping engine with Learn (and direct CC
 * assignment for typed-in numbers), plus program-change preset switching.
 *
 * Lives in the processor, not the device layer, so the same map, learn flow
 * and settings UI work identically in the standalone app (enabled MIDI inputs
 * are merged into processBlock's MidiBuffer by JUCE's standalone player) and
 * in hosts (the DAW hands us the buffer). The map serializes with plugin
 * state (getStateInformation), so it travels with DAW sessions.
 *
 * Targets come in nine kinds:
 *   - APVTS parameters ("gateThreshold").
 *   - Positional block powers ("block1Power" = the first tone block in the
 *     Left lane, "rightBlock1Power" = the first in the Right lane; stereo
 *     only). Positional addressing is deliberate: block ids are ephemeral
 *     (tone swaps, preset loads), but "my second stomp bypasses block 2" is
 *     a pedalboard fact that should survive all of that.
 *   - Stereo mode ("stereoEnabled"): chain state, not a parameter, so it
 *     gets the same virtual-target treatment as block powers.
 *   - Preset steps ("presetPrevious" / "presetNext"): fire-per-press
 *     triggers that walk the preset list, for footswitches programmed with
 *     CC / note buttons instead of program changes.
 *   - Scenes ("scene1" to "scene4"): select that scene of the preset.
 *   - Scene steps ("scenePrevious" / "sceneNext"): walk them, round the ends.
 *   - Tap tempo ("tapTempo"): each press is a beat, timed as it arrives.
 *   - Tuner ("tuner"): opens / closes the tuner screen. The screen is the
 *     editor's, so this does nothing while the editor is closed.
 *   - Studio controls (kStudioTargets: play, record, the looper's switch...):
 *     triggers for the recorder and the practice tools. Theirs to act on, in
 *     the editor, so like the tuner they need it open.
 *
 * Model: one source per target (mapping identity == targetId); one physical
 * control may drive any number of targets. A global channel filter (omni by
 * default) gates everything, program changes included. Behavior is derived
 * from the pairing unless setMappingOptions says otherwise:
 *   - CC on a continuous parameter → absolute (value/127 → normalized,
 *     through the mapping's range, curve and inversion). A 14-bit mapping
 *     reads CC n (0-31) as the coarse half and CC n + 32 as the fine one.
 *   - CC on any toggle/trigger target (boolean parameter, block power,
 *     stereo mode, preset step) → fires once per press. Press detection
 *     (see applyEvent): value ≥ 64 fires; a value < 64 also fires unless it
 *     follows a ≥ 64 value from the same control (a momentary switch's
 *     release). Covers momentary pedals (127 then 0), latching values, and
 *     footswitches that only ever send low values; a plain ≥ 64 gate would
 *     drop that last kind entirely.
 *   - Note-on on any target → toggle (continuous flips between the ends of
 *     the mapping's range).
 *   - Momentary (by option, anything but a trigger) → on while the control
 *     is held (CC ≥ 64, or until the note-off), off when it is let go.
 *   - Program change n → onProgramChange(n), no mapping needed (the
 *     processor loads the nth preset in list order). Only raw-MIDI formats
 *     deliver PC here (Standalone, AU, LV2, CLAP): VST3 strips PC from the
 *     event stream, so there it arrives through the processor's host
 *     program API (setCurrentProgram) instead, same list-order load.
 *
 * Threading: the audio thread applies mappings under a SpinLock try-lock
 * (skipping one buffer on the rare contended edit) and never mutates the map.
 * Parameter writes go through setValueNotifyingHost, the standard MIDI-learn
 * path, which hosts accept from the processing callback. Everything else is
 * deferred to the message thread via AsyncUpdater: learn captures, program
 * changes, preset steps, and block-power / stereo toggles (chain edits take
 * the chain lock and are undoable, so they must never run on the audio
 * thread). Pending toggles are parity-coalesced (XOR per block, a flip
 * counter for stereo, a signed step sum for presets), so two stomps before
 * the async hop still net out to the right state.
 */
class MidiMapper : private juce::AsyncUpdater {
public:
  explicit MidiMapper(juce::AudioProcessorValueTreeState& parameters);
  ~MidiMapper() override;

  // Audio thread.
  void processMidi(const juce::MidiBuffer& midi);

  // Message thread (the UI's calls).
  /** { channel, learnTargetId, mappings: [{ targetId, source, number, min,
      max, invert, curve, mode, highRes }] }; `mode` is "trigger" where a
      press fires an action and there is nothing to choose. */
  juce::var getState() const;
  /** Global channel filter: 0 = omni, 1-16 = that channel only. */
  void setChannelFilter(int channel);
  /** Arm learn for a target: the next CC / note-on (passing the channel
      filter) wins and replaces any existing mapping for that target. Arming
      a second target re-targets the same armed listen. */
  void startLearn(const juce::String& targetId);
  void cancelLearn();
  bool removeMapping(const juce::String& targetId);
  /** Assign a CC number to a target directly, the typed alternative to
      learn. Replaces any existing mapping for the target and supersedes a
      learn armed for it. Rejects unknown targets and numbers outside
      0-127. */
  bool setCcMapping(const juce::String& targetId, int ccNumber);
  /** How a mapping plays: any of { min, max, invert, curve, mode, highRes },
      what is left out stays. `min` / `max` (0-1 of the target's travel; min
      above max is allowed) and `curve` ("linear", "log", "s") shape a
      continuous target. `mode` is "absolute", "toggle" or "momentary".
      `highRes` pairs CC n (0-31) with CC n + 32. False, and nothing
      changes, for a target without a mapping or an option it can't have.
      A new source for the target starts from the defaults again. */
  bool setMappingOptions(const juce::String& targetId, const juce::var& options);

  // Plugin state.
  juce::ValueTree toValueTree() const;
  /** Replaces the whole map (an invalid/missing tree clears it; a project
      without mappings must not inherit the previous session's). Unknown
      target ids are dropped. Safe off the message thread. */
  void restoreFromValueTree(const juce::ValueTree& tree);

  // Message-thread hooks (set once by the owning processor / editor).
  /** Fired after any change to the map, channel filter or learn state. The
      editor forwards it to the UI (Backend::Listener::midiMapChanged) so the
      settings page refreshes without polling. */
  std::function<void()> onChanged;
  /** Program change n arrived (post channel filter). */
  std::function<void(const juce::String&)> onPresetSelect;
  std::function<void(int program)> onProgramChange;
  /** A mapped block-power control fired for the given chain position
      (rightLane = the Right lane's Nth tone block, stereo mode only). */
  std::function<void(int blockIndex, bool rightLane)> onBlockPowerToggle;
  /** A momentary block-power control was pressed or let go. */
  std::function<void(int blockIndex, bool rightLane, bool on)> onBlockPowerSet;
  /** A mapped stereo-mode control fired (net of parity coalescing). */
  std::function<void()> onStereoToggle;
  /** A momentary stereo-mode control was pressed or let go. */
  std::function<void(bool on)> onStereoSet;
  /** A mapped scene control fired; the last one wins. */
  std::function<void(int index)> onSceneSelect;
  /** Mapped scene prev/next controls fired; net steps, like presets. */
  std::function<void(int delta)> onSceneStep;
  /** A mapped tap-tempo control was pressed, at this
      Time::getMillisecondCounterHiRes(). */
  std::function<void(double atMs)> onTap;
  /** Mapped preset prev/next controls fired; delta is the net step count
      (+1 per next press, -1 per previous, coalesced like the toggles). */
  std::function<void(int delta)> onPresetStep;
  /** A mapped tuner control fired (net of parity coalescing). Set by the
      editor, which owns the tuner screen. */
  std::function<void()> onTunerToggle;
  /** A mapped studio control was pressed: its target id. Set by the editor. */
  std::function<void(const juce::String& targetId)> onStudioControl;

  /** The studio controls (the UI catalog uses the same ids). */
  static constexpr const char* kStudioTargets[] = {"transportPlay", "transportRecord", "looperSwitch", "looperStop",
                                                   "looperUndo",    "looperClear",     "backingPlay"};

private:
  enum class Source : int { cc = 0, note = 1, program = 2 };
  enum class Mode : int { absolute = 0, toggle = 1, momentary = 2 };
  enum class Kind : int { parameter = 0, blockPower = 1, stereoMode = 2, presetStep = 3, tuner = 4, scene = 5,
                            sceneStep = 6, tapTempo = 7, studio = 8, preset = 9 };

  /** Virtual target id for the chain's stereo on/off (chain state, not an
      APVTS parameter; the UI catalog uses the same id). */
  static constexpr const char* kStereoTarget = "stereoEnabled";
  /** Virtual target ids for preset stepping (the UI catalog uses the same
      ids). Triggers, not toggles: each press walks the preset list. */
  static constexpr const char* kPresetPrevTarget = "presetPrevious";
  static constexpr const char* kPresetNextTarget = "presetNext";
  static constexpr const char* kScenePrevTarget = "scenePrevious";
  static constexpr const char* kSceneNextTarget = "sceneNext";
  static constexpr const char* kTapTarget = "tapTempo";
  /** Virtual target id for the tuner screen (the UI catalog uses the same id). */
  static constexpr const char* kTunerTarget = "tuner";

  struct Mapping {
    juce::String targetId;
    Kind kind = Kind::parameter;
    juce::RangedAudioParameter* param = nullptr;  // Kind::parameter only
    int blockIndex = -1;                          // Kind::blockPower only
    bool rightBlock = false;                      // Kind::blockPower only: Right lane
    int stepDelta = 0;                            // Kind::presetStep / sceneStep: +1 / -1
    int sceneIndex = -1;                          // Kind::scene only
    int studioIndex = -1;                         // Kind::studio only, in kStudioTargets
    Source source = Source::cc;
    int number = 0;       // CC number or note number
    Mode mode = Mode::absolute;  // see defaultMode
    float min = 0.0f, max = 1.0f;
    bool invert = false;
    ControlCurve curve = ControlCurve::Linear;
    bool highRes = false;
    // Audio-thread scratch (see applyEvent): the last controller value seen
    // for this mapping (14-bit if it is), -1 before the first event.
    int lastCcValue = -1;

    bool isTrigger() const {
      return kind == Kind::preset || kind == Kind::presetStep || kind == Kind::scene || kind == Kind::sceneStep ||
             kind == Kind::tapTempo || kind == Kind::studio;
    }
    // Where a control at `position` (0..1) puts the target.
    float shaped(float position) const {
      return curveValue(curve, invert ? 1.0f - position : position, min, max);
    }
  };
  /** Absolute for a CC on a continuous parameter, toggle for the rest. */
  static Mode defaultMode(const Mapping& mapping);
  /** Reads the options `from` (a var or a ValueTree) has over `mapping`'s.
      False, with `mapping` untouched, if one doesn't fit. */
  template <typename Options>
  static bool readOptions(Mapping& mapping, const Options& from);

  static Source sourceFromString(const juce::String& s) {
    return s == "pc" ? Source::program : s == "note" ? Source::note : Source::cc;
  }
  static const char* sourceToString(Source s) { return s == Source::program ? "pc" : s == Source::note ? "note" : "cc"; }

  /** Parsed block-power target: index -1 for anything else. */
  struct BlockPowerTarget {
    int index = -1;
    bool right = false;
  };

  /** "block3Power" → {2, left}, "rightBlock3Power" → {2, right}; index -1
      for anything else. Bounded by the width of the pending-toggle bitmask. */
  static BlockPowerTarget blockPowerTargetFor(const juce::String& targetId);

  /** "scene2" → 1; -1 for anything else. */
  static int sceneTargetFor(const juce::String& targetId);
  /** Its place in kStudioTargets; -1 for anything else. */
  static int studioTargetFor(const juce::String& targetId);

  bool isValidTarget(const juce::String& targetId) const {
    return (targetId.startsWith("preset:") && targetId.length() > 7) ||
           blockPowerTargetFor(targetId).index >= 0 || targetId == kStereoTarget ||
           sceneTargetFor(targetId) >= 0 || studioTargetFor(targetId) >= 0 ||
           targetId == kPresetPrevTarget || targetId == kPresetNextTarget ||
           targetId == kScenePrevTarget || targetId == kSceneNextTarget ||
           targetId == kTapTarget ||
           targetId == kTunerTarget || parameters.getParameter(targetId) != nullptr;
  }

  Mapping makeMapping(const juce::String& targetId, Source source, int number) const;
  void applyEvent(Mapping& mapping, const juce::MidiMessage& msg);

  /** All deferred work lands here on the message thread: commit a pending
      learn capture, deliver program changes and block toggles, and fire
      onChanged when the map/learn state actually moved. */
  void handleAsyncUpdate() override;

  /** Mark the map/learn state dirty and schedule the async notification. */
  void notifyChanged();

  juce::AudioProcessorValueTreeState& parameters;

  mutable juce::SpinLock mapLock;
  std::vector<Mapping> mappings;

  std::atomic<int> channelFilter{0};  // 0 = omni

  // Learn handshake. The audio thread disarms on first capture and records
  // the source into the atomics; handleAsyncUpdate turns them into a mapping.
  // learnTargetId is message-thread-only (set before arming, read on commit).
  std::atomic<bool> learnArmed{false};
  std::atomic<int> capturedSource{0};
  std::atomic<int> capturedNumber{-1};  // -1 = nothing captured
  std::atomic<bool> capturedHighRes{false};
  juce::String learnTargetId;

  // Audio → message thread deliveries (see class comment).
  // 0..127 select by bank order. Learned destinations stay in the locked
  // map so the audio thread never needs to copy or release a preset ID.
  static constexpr int kDirect = 128;
  std::atomic<int> pendingProgram{-1};
  // XOR-coalesced block-power toggles, bit = block position, one mask per lane.
  std::atomic<juce::uint64> pendingBlockToggles{0};
  std::atomic<juce::uint64> pendingRightBlockToggles{0};
  // Momentary controls, same bits: which moved, and whether they are held.
  std::atomic<juce::uint64> movedBlocks{0}, movedRightBlocks{0};
  std::atomic<juce::uint64> heldBlocks{0}, heldRightBlocks{0};
  std::atomic<int> pendingStereoToggles{0};  // flip count; parity applies
  std::atomic<int> pendingStereoSet{-1};     // 0 / 1; last one wins
  std::atomic<int> pendingTunerToggles{0};   // flip count; parity applies
  std::atomic<int> pendingPresetSteps{0};    // signed sum of ±1 steps
  std::atomic<int> pendingScene{-1};         // last one wins
  std::atomic<int> pendingSceneSteps{0};     // signed sum of ±1 steps
  std::atomic<double> pendingTap{0.0};       // its time in ms; 0 = none
  std::array<std::atomic<int>, std::size(kStudioTargets)> pendingStudio{};  // presses
  std::atomic<bool> mapDirty{false};                 // gate for onChanged

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiMapper)
};
