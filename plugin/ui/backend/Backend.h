// The UI's only door to the audio engine. State blobs stay `juce::var`,
// exactly as the processor ships them (and as the testbed's JSON fixtures
// hold them); the model/ layer parses them into structs. Two
// implementations: ProcessorBackend (the plugin) and the testbed's
// MockBackend (fixture driven), so every view can render without audio.
//
// Every method is called on the message thread and completes inline. Async
// work (file choosers, HTTP) lives in services/.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "studio/Workstation.h"
#include "../../include/ToneShelf.h"
#include "studio/recording/Reamp.h"

namespace t3k::ui {

class Backend {
public:
  virtual ~Backend() = default;

  // Push notifications from the processor. Chain changes are polled by
  // revision instead (see chainRevision), which is cheaper than an event per
  // edit.
  struct Listener {
    virtual ~Listener() = default;
    virtual void audioDeviceChanged() {}
    virtual void midiMapChanged() {}
    // A MIDI control mapped to the tuner fired: open or close the screen.
    virtual void tunerToggleRequested() {}
    // A MIDI control mapped to the recorder or a practice tool was pressed
    // (MidiMapper::kStudioTargets).
    virtual void studioControlPressed(const juce::String& /*targetId*/) {}
  };
  void addListener(Listener* l) { listeners.add(l); }
  void removeListener(Listener* l) { listeners.remove(l); }

  // Parameters (APVTS ids; nullptr for an unknown id)
  virtual juce::RangedAudioParameter* parameter(const juce::String& id) = 0;

  // Chain state / history
  virtual juce::var getChainState(int knownRevision) = 0;
  virtual juce::uint32 chainRevision() = 0;
  virtual bool undoChain() = 0;
  virtual bool redoChain() = 0;
  virtual bool resetToDefault() = 0;
  // The edits made in `edits` as one step to undo.
  virtual void asOneEdit(const std::function<void()>& edits) = 0;

  // Chain mutations
  // Returns the new block id, "" on failure.
  virtual std::string loadTone(const juce::String& toneJson, const std::string& targetInsertId) = 0;
  // { blockId } or a user-facing { error }.
  virtual juce::var loadLocalTonePath(const juce::File& source, const std::string& targetInsertId) = 0;
  virtual juce::var loadLocalToneUrls(const juce::Array<juce::URL>& sources,
                                      const std::string& targetInsertId) = 0;
  virtual bool swapTone(const std::string& blockId, const juce::String& toneJson) = 0;
  // A pedal by its FxSpec id, at an insert slot or at the end of the chain.
  // Returns the new block id, "" on failure.
  virtual std::string addFxBlock(const juce::String& kind, const std::string& targetInsertId) = 0;
  virtual std::string addFxBlock(const juce::String& kind, const juce::String& side, int index) = 0;
  // One of a pedal's controls, in its own unit.
  virtual bool setBlockFxParam(const std::string& blockId, const juce::String& param, double value) = 0;
  // The microphones of a cabinet block, and each one's settings (Processor.h
  // has the parameters and their units). Loading gives { slot } or { error }.
  virtual juce::var loadCabMic(const std::string& blockId, int slot, const juce::String& toneJson) = 0;
  virtual juce::var loadCabMicFile(const std::string& blockId, int slot, const juce::File& file) = 0;
  virtual bool removeCabMic(const std::string& blockId, int slot) = 0;
  virtual bool setCabMicTimings(const std::string& blockId, const std::vector<std::pair<double, bool>>& delayMsAndInvert) = 0;
  virtual bool setCabMicParam(const std::string& blockId, int slot, const juce::String& param, const juce::var& value) = 0;
  // Reads files: when a microphone's recording changes, never from a repaint.
  virtual std::vector<juce::AudioBuffer<float>> getCabMicIrs(const std::string& blockId) = 0;
  // Groups of neighbouring blocks, saved to use again: { id, name }.
  virtual juce::var getGroups() = 0;
  virtual juce::var saveGroup(const juce::String& name, const std::string& firstBlockId, const std::string& lastBlockId) = 0;
  virtual bool insertGroup(const juce::String& groupId, const juce::String& side, int index) = 0;
  virtual bool renameGroup(const juce::String& groupId, const juce::String& newName) = 0;
  virtual bool deleteGroup(const juce::String& groupId) = 0;
  // Macro knobs. Their positions are the parameters "macro1" to "macro8".
  virtual bool renameMacro(int index, const juce::String& name) = 0;
  virtual bool setMacroAssignment(int index, const std::string& blockId, const juce::String& target, double min, double max,
                                  const juce::String& curve) = 0;
  virtual bool removeMacroAssignment(int index, const std::string& blockId, const juce::String& target) = 0;
  virtual bool clearMacro(int index) = 0;
  virtual juce::var getMacroTargets() = 0;
  // Between two snapshots, at the parameter "morph".
  virtual bool startMorph(int from, int to) = 0;
  virtual bool stopMorph() = 0;
  virtual juce::var getMorphReport() = 0;
  virtual bool selectSnapshot(int index) = 0;
  virtual bool renameSnapshot(int index, const juce::String& name) = 0;
  // Tone Genetics (Processor.h has the rules): breed new settings for the rig
  // from one or two parents, hear them, and keep one as a snapshot.
  static constexpr int kMaxVariations = 8;
  static constexpr int kParentLive = -1, kParentNone = -2, kParentVariation = 100;
  struct VariationRequest {
    int seed = 0;
    float amount = 0.3f;
    int count = 4;
    int parentA = kParentLive, parentB = kParentNone;
    std::vector<std::string> lockedBlocks;
    bool lockGains = false, lockEq = false, lockEffects = false;
  };
  virtual bool generateVariations(const VariationRequest& request) = 0;
  virtual bool auditionVariation(int index) = 0;  // -1: the rig as it is
  virtual bool keepVariation(int index, int snapshot) = 0;
  virtual void discardVariations() = 0;
  // Audition (see ToneAudition): play a tone at `targetId` (an insert slot
  // or a tone block) without making it part of the chain, then keep it or
  // put the chain back. Each says whether it applied.
  virtual bool beginAudition(const juce::String& toneJson, const std::string& targetId) = 0;
  // The same for one off the shelf, which needs no network.
  virtual bool beginAudition(const ToneShelf::Contents& contents, const std::string& targetId) = 0;
  virtual bool commitAudition() = 0;
  virtual bool cancelAudition() = 0;
  virtual bool refreshToneMetadata(const juce::String& toneJson) = 0;
  virtual bool switchModel(const std::string& blockId, int modelId, const juce::var& model) = 0;
  virtual bool retryModelLoad(const std::string& blockId) = 0;
  virtual bool removeChainBlock(const std::string& blockId) = 0;
  virtual bool reorderChainBlocks(const std::vector<std::string>& newOrder) = 0;
  virtual bool moveBlockToChain(const std::string& blockId, const juce::String& side, int index) = 0;
  virtual std::string duplicateChainBlock(const std::string& blockId, const juce::String& side,
                                          int index) = 0;
  virtual bool copyChainBlock(const std::string& blockId) = 0;
  virtual std::string pasteChainBlock(const juce::String& side, int index) = 0;
  virtual bool swapChains() = 0;
  virtual bool setChainBranch(const juce::String& side, const std::string& afterBlockId) = 0;
  virtual bool clearChainBranch() = 0;
  // "full": both chains hear everything; "split": Left below the crossover,
  // Right above it.
  virtual bool setBranchMode(const juce::String& mode) = 0;
  virtual bool setBranchCrossover(double hz) = 0;
  virtual bool setChainMerge(const juce::String& side, const std::string& afterBlockId) = 0;
  virtual bool clearChainMerge() = 0;
  virtual void setStereoMode(bool enabled) = 0;
  virtual void setInputMode(const juce::String& mode) = 0;
  // Spread before the chain (true) or after it (see Processor.h, setSpreadPre).
  virtual void setSpreadPre(bool pre) = 0;
  virtual void setActiveEditChain(const juce::String& side) = 0;
  virtual void setNamSlimSizeDefault(double slimSize) = 0;
  virtual void setMultiCore(bool enabled) = 0;
  // Store a Settings-page parameter's current value (calibration,
  // oversampling) as the machine-wide default new instances start from. The
  // parameter itself is set through ParamBinding as usual; this is the
  // extra step a user edit takes that a host restore never does.
  virtual void persistParamAsMachineDefault(const juce::String& id) = 0;

  // Per-block params / EQ / spectrum
  virtual bool setBlockParam(const std::string& blockId, const juce::String& param, double value) = 0;
  virtual bool setBlockSlimSize(const std::string& blockId, double slimSize) = 0;
  virtual bool setBlockIrStereo(const std::string& blockId, bool stereo) = 0;
  virtual bool setBlockEqBand(const std::string& blockId, int bandIndex, const juce::var& band) = 0;
  virtual bool setBlockEqEnabled(const std::string& blockId, bool enabled) = 0;
  virtual bool setBlockEqPre(const std::string& blockId, bool pre) = 0;
  virtual bool resetBlockEq(const std::string& blockId) = 0;
  virtual bool setBlockSpectrumEnabled(const std::string& blockId, bool enabled) = 0;
  virtual juce::var getBlockSpectrum(const std::string& blockId) = 0;

  // Presets
  virtual juce::var getPresetList() = 0;
  virtual juce::var savePreset(const juce::String& name) = 0;
  virtual bool loadPreset(const juce::String& presetId) = 0;
  virtual bool renamePreset(const juce::String& presetId, const juce::String& newName) = 0;
  virtual bool deletePreset(const juce::String& presetId) = 0;
  virtual bool movePreset(const juce::String& presetId, int delta) = 0;

  // Completion runs on the message thread. File work runs in the background.
  using PresetTransferDone = std::function<void(juce::Result)>;
  virtual void exportPresetBackup(const juce::File&, PresetTransferDone done) {
    done(juce::Result::fail("Preset backup is unavailable in this preview."));
  }
  // Backup ZIPs and preset files; their presets are added.
  virtual void importPresets(const juce::Array<juce::URL>&, PresetTransferDone done) {
    done(juce::Result::fail("Preset backup is unavailable in this preview."));
  }

  // Audio device settings (standalone only; void var elsewhere)
  virtual juce::var getAudioDeviceState() = 0;
  virtual juce::var setAudioDeviceType(const juce::String& typeName) = 0;
  virtual juce::var setAudioDevice(const juce::String& kind, const juce::String& name) = 0;
  virtual juce::var setAudioInputChannels(const juce::Array<juce::var>& indices) = 0;
  virtual juce::var setAudioOutputPair(int pairIndex) = 0;
  virtual juce::var setAudioSampleRate(double rate) = 0;
  virtual juce::var setAudioBufferSize(int samples) = 0;
  virtual juce::var setHearYourself(bool hear) = 0;
  virtual juce::var playTestTone() = 0;
  virtual juce::var openAudioControlPanel() = 0;
  virtual juce::var restartAudioDevice() = 0;
  virtual juce::var openMicSettings() = 0;
  virtual juce::var setMidiInputEnabled(const juce::String& id, bool enabled) = 0;
  virtual juce::var midiProfile(bool) { return {}; }
  virtual juce::String midiMonitor() { return {}; }
  virtual juce::var openBluetoothMidiPairing() = 0;
  virtual void setAudioInputMetering(bool enabled) = 0;
  virtual juce::var getAudioInputLevels() = 0;

  // MIDI mapping (every build)
  virtual juce::var getMidiMapState() = 0;
  virtual void setMidiChannelFilter(int channel) = 0;
  virtual void startMidiLearn(const juce::String& targetId) = 0;
  virtual void cancelMidiLearn() = 0;
  virtual bool removeMidiMapping(const juce::String& targetId) = 0;
  virtual bool setMidiCcMapping(const juce::String& targetId, int cc) = 0;
  // Any of { min, max, invert, curve, mode, highRes } (MidiMapper::setMappingOptions).
  virtual bool setMidiMappingOptions(const juce::String& targetId, const juce::var& options) = 0;

  // Meters / tuner / auto-measure
  virtual juce::var getMeterLevels() = 0;
  virtual void setTunerEnabled(bool enabled) = 0;
  virtual void setTunerMuted(bool muted) = 0;
  virtual juce::var getTunerReading() = 0;
  virtual void startAutoBalance() = 0;
  virtual void cancelAutoBalance() = 0;
  virtual juce::var pollAutoBalance() = 0;
  virtual void startAutoOffset() = 0;
  virtual void cancelAutoOffset() = 0;
  virtual juce::var pollAutoOffset() = 0;

  // The session, its recorder and the practice tools (studio/). Null in a
  // plugin: that is its host's part.
  virtual resoniq::Workstation* workstation() = 0;
  // Where new sessions go.
  virtual juce::File sessionsFolder() = 0;
  // Where the Lab keeps the guitars it knows and what it measured of tones.
  virtual juce::File labFolder() = 0;
  // What a recording starting now keeps about the signal: the interface's
  // round trip, the rig's delay, and the rig itself.
  virtual juce::Result recordingSource(resoniq::Workstation::Source&) = 0;
  // The rig as it is, with every file it plays, as something to keep; and back
  // to one, as an undoable step.
  virtual juce::var captureRig(juce::String& error) = 0;
  virtual juce::Result applyRig(const juce::var& rig) = 0;
  // The rig as another snapshot or a preset would have it. What is being played
  // is not touched. Message thread; void, with `error` set, if it cannot be.
  virtual juce::var captureSnapshotRig(int index, juce::String& error) = 0;
  virtual juce::var capturePresetRig(const juce::String& presetId, juce::String& error) = 0;
  // Where the files of kept rigs are: {"file": name} in a rig is one in here.
  virtual juce::File rigFiles() = 0;
  // Takes in one that came with someone's session. False if it is not what its
  // name says. Any thread.
  virtual bool keepRigFile(const juce::File&) = 0;
  // A second engine to play recordings through. Made here, on the message
  // thread; run and thrown away on any other.
  virtual std::unique_ptr<resoniq::RigRenderer> makeRigRenderer() = 0;

  // The captures and cabinets the app holds itself, for the Lab's map.
  virtual std::unique_ptr<ToneShelf> toneShelf() = 0;

  // Count what getPerformanceMetrics tells afresh.
  virtual void resetPerformanceMetrics() = 0;
  // What each block costs and clips, and whether the output was cut for running
  // away (Processor::getPerformanceMetrics has the shape).
  virtual juce::var getPerformanceMetrics() = 0;
  // Hear the output again after it was cut.
  virtual void clearOutputRunaway() = 0;

  // Misc
  virtual juce::String pluginVersion() = 0;
  virtual juce::String uniqueDeviceId() = 0;
  // Bearer token for native model downloads (kept in sync by ToneSession);
  // only ever sent to the configured API origin.
  virtual void setAccessToken(const juce::String& token) = 0;
  virtual void copyToClipboard(const juce::String& text) = 0;
  virtual bool copyLogs() = 0;
  virtual juce::String revealLogs() = 0;
  // Open the user presets folder in the OS file browser (creating it if no
  // preset has been saved yet). False on platforms with no file browser to
  // open (iOS); the UI hides the section.
  virtual bool canOpenPresetsFolder() = 0;
  virtual bool openPresetsFolder() = 0;
  // False when the platform has no settings URI (the UI hides the button).
  virtual bool canOpenDateTimeSettings() = 0;
  virtual bool openDateTimeSettings() = 0;
  // Hand a transport key no control consumed to the host DAW (its play/stop
  // or return-to-start shortcut); false in standalone, where there is none.
  enum class HostKey { space, enter };
  virtual bool forwardKeyToHost(HostKey key) = 0;

protected:
  juce::ListenerList<Listener> listeners;
};

}  // namespace t3k::ui
