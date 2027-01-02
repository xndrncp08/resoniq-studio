// Fixture-driven ui::Backend for the testbed. State comes from one scenario
// entry of fixtures/scenarios.json; mutations acknowledge and bump the
// revision the way the processor would, so drive steps produce the same
// screens the plugin shows, with no audio engine behind them.
#pragma once

#include <memory>
#include <vector>

#include "studio/LabShelf.h"
#include "MockSignal.h"
#include "backend/Backend.h"

namespace t3k::ui::testbed {

class MockBackend : public Backend {
public:
  explicit MockBackend(const juce::var& scenario);
  ~MockBackend() override;

  // Live pokes for drive steps.
  void setChain(juce::var chain);
  void setTuner(juce::var tuner) { tuner_ = std::move(tuner); }
  void setAutoMeasure(juce::var state) { autoMeasure_ = std::move(state); }
  void setDevice(juce::var device);
  // Live: meters, spectrum, tuner and input levels follow a moving signal
  // (MockSignal) instead of the scenario's frozen values.
  void setLive(bool live);
  // As a MIDI control mapped to the tuner firing.
  void fireTunerToggle() {
    listeners.call([](Listener& l) { l.tunerToggleRequested(); });
  }

  // As a MIDI control mapped to one of the studio's controls being pressed.
  void pressStudioControl(const juce::String& targetId) {
    listeners.call([&](Listener& l) { l.studioControlPressed(targetId); });
  }

  juce::RangedAudioParameter* parameter(const juce::String& id) override;

  juce::var getChainState(int knownRevision) override;
  juce::uint32 chainRevision() override;
  // Edits stored by remember() or asOneEdit() can really be taken back.
  bool undoChain() override { return step(undo_, redo_); }
  bool redoChain() override { return step(redo_, undo_); }
  // In here gains and EQs are stored too, so its undo can be tested.
  void asOneEdit(const std::function<void()>& edits) override;
  bool resetToDefault() override { return true; }

  std::string loadTone(const juce::String&, const std::string&) override { return {}; }
  juce::var loadLocalTonePath(const juce::File&, const std::string&) override;
  juce::var loadLocalToneUrls(const juce::Array<juce::URL>&, const std::string&) override;
  bool swapTone(const std::string&, const juce::String&) override { return true; }
  // The fixture chain never changes, so an audition never comes up.
  bool beginAudition(const juce::String&, const std::string&) override { return false; }
  // One off the Lab's shelf does take its place.
  bool beginAudition(const ToneShelf::Contents&, const std::string& targetId) override;
  bool commitAudition() override;
  bool cancelAudition() override;
  std::unique_ptr<ToneShelf> toneShelf() override { return makeLabShelf([this] { return chain_; }, shelf); }
  const std::shared_ptr<ShelfOptions> shelf = std::make_shared<ShelfOptions>();
  bool refreshToneMetadata(const juce::String&) override { return true; }
  bool switchModel(const std::string& blockId, int modelId, const juce::var& model) override;
  bool retryModelLoad(const std::string& blockId) override;
  bool removeChainBlock(const std::string& blockId) override;
  bool reorderChainBlocks(const std::vector<std::string>& order) override;
  // Moves the block between lanes like the processor, and records the call
  // so self-tests can check what a cross-lane drop asked for.
  bool moveBlockToChain(const std::string& blockId, const juce::String& side, int index) override;
  struct ChainMove {
    std::string id;
    juce::String side;
    int index{0};
  };
  const std::vector<ChainMove>& chainMoves() const { return chainMoves_; }
  std::string duplicateChainBlock(const std::string&, const juce::String&, int) override { return {}; }
  bool copyChainBlock(const std::string&) override { return true; }
  std::string pasteChainBlock(const juce::String&, int) override { return {}; }
  bool swapChains() override { return true; }
  bool setChainBranch(const juce::String& side, const std::string& after) override;
  bool clearChainBranch() override;
  bool setBranchMode(const juce::String& mode) override;
  bool setBranchCrossover(double hz) override;
  bool setChainMerge(const juce::String& side, const std::string& after) override;
  bool clearChainMerge() override;
  void setStereoMode(bool enabled) override;
  void setInputMode(const juce::String& mode) override;
  void setSpreadPre(bool pre) override;
  void setActiveEditChain(const juce::String&) override {}
  void setNamSlimSizeDefault(double slimSize) override;
  void setMultiCore(bool enabled) override;
  // Recorded so self-tests can check which Settings-page edits were stored
  // as machine defaults.
  void persistParamAsMachineDefault(const juce::String& id) override { machineDefaults_.push_back(id); }
  const std::vector<juce::String>& machineDefaults() const { return machineDefaults_; }

  // Bypass is stored and published, as the processor does; knob values are not.
  bool setBlockParam(const std::string& blockId, const juce::String& param, double value) override;
  std::string addFxBlock(const juce::String& kind, const std::string& targetInsertId) override;
  std::string addFxBlock(const juce::String& kind, const juce::String& side, int index) override;
  std::string insertFx(const juce::String& kind, juce::Array<juce::var>& lane, int index);
  bool setBlockFxParam(const std::string& blockId, const juce::String& param, double value) override;
  juce::var loadCabMic(const std::string& blockId, int slot, const juce::String& toneJson) override;
  juce::var loadCabMicFile(const std::string& blockId, int slot, const juce::File& file) override;
  bool removeCabMic(const std::string& blockId, int slot) override;
  bool setCabMicTimings(const std::string& blockId, const std::vector<std::pair<double, bool>>& delayMsAndInvert) override;
  bool setCabMicParam(const std::string& blockId, int slot, const juce::String& param, const juce::var& value) override;
  // Made-up speakers, each microphone 23 samples later than the one before.
  std::vector<juce::AudioBuffer<float>> getCabMicIrs(const std::string& blockId) override;
  juce::var getGroups() override;
  juce::var saveGroup(const juce::String& name, const std::string& first, const std::string& last) override;
  bool insertGroup(const juce::String& groupId, const juce::String& side, int index) override;
  bool renameGroup(const juce::String& groupId, const juce::String& newName) override;
  bool deleteGroup(const juce::String& groupId) override;
  bool renameMacro(int index, const juce::String& name) override;
  bool setMacroAssignment(int index, const std::string& blockId, const juce::String& target, double min, double max,
                          const juce::String& curve) override;
  bool removeMacroAssignment(int index, const std::string& blockId, const juce::String& target) override;
  bool clearMacro(int index) override;
  juce::var getMacroTargets() override;
  bool startMorph(int from, int to) override;
  bool stopMorph() override;
  juce::var getMorphReport() override;
  bool selectSnapshot(int index) override;
  bool renameSnapshot(int index, const juce::String& name) override;
  bool generateVariations(const VariationRequest& request) override;
  bool auditionVariation(int index) override;
  bool keepVariation(int index, int snapshot) override;
  void discardVariations() override;
  bool setBlockSlimSize(const std::string& blockId, double slimSize) override;
  bool setBlockIrStereo(const std::string& blockId, bool stereo) override;
  bool setBlockEqBand(const std::string& blockId, int band, const juce::var& value) override;
  bool setBlockEqEnabled(const std::string& blockId, bool enabled) override { return setBlockEq(blockId, "enabled", enabled); }
  bool setBlockEqPre(const std::string& blockId, bool pre) override { return setBlockEq(blockId, "pre", pre); }
  bool resetBlockEq(const std::string&) override { return true; }
  bool setBlockSpectrumEnabled(const std::string&, bool) override { return true; }
  juce::var getBlockSpectrum(const std::string&) override;

  juce::var getPresetList() override;
  juce::var savePreset(const juce::String& name) override;
  bool loadPreset(const juce::String& presetId) override;
  bool renamePreset(const juce::String&, const juce::String&) override { return true; }
  bool deletePreset(const juce::String&) override { return true; }
  // Reorders presets_ within the preset's section like the real store, and
  // records the call so self-tests can check what the browser asked for.
  bool movePreset(const juce::String& presetId, int delta) override;
  struct Move {
    juce::String id;
    int delta{0};
  };
  const std::vector<Move>& presetMoves() const { return presetMoves_; }

  juce::var getAudioDeviceState() override { return device_; }
  juce::var setAudioDeviceType(const juce::String&) override { return okResult(); }
  juce::var setAudioDevice(const juce::String&, const juce::String&) override { return okResult(); }
  juce::var setAudioInputChannels(const juce::Array<juce::var>&) override { return okResult(); }
  juce::var setAudioOutputPair(int) override { return okResult(); }
  juce::var setAudioSampleRate(double) override { return okResult(); }
  juce::var setAudioBufferSize(int) override { return okResult(); }
  juce::var setHearYourself(bool) override { return okResult(); }
  juce::var playTestTone() override { return okResult(); }
  juce::var openAudioControlPanel() override { return okResult(); }
  juce::var restartAudioDevice() override { return okResult(); }
  juce::var openMicSettings() override { return okResult(); }
  juce::var setMidiInputEnabled(const juce::String&, bool) override { return okResult(); }
  juce::var openBluetoothMidiPairing() override { return okResult(); }
  void setAudioInputMetering(bool) override {}
  juce::var getAudioInputLevels() override;

  juce::var getMidiMapState() override { return midiMap_; }
  void setMidiChannelFilter(int channel) override;
  void startMidiLearn(const juce::String& targetId) override;
  void cancelMidiLearn() override;
  bool removeMidiMapping(const juce::String& targetId) override;
  bool setMidiCcMapping(const juce::String& targetId, int cc) override;
  bool setMidiMappingOptions(const juce::String& targetId, const juce::var& options) override;

  juce::var getMeterLevels() override;
  // As the processor: closing the tuner clears the mute.
  void setTunerEnabled(bool enabled) override {
    if (!enabled) tunerMuted_ = false;
  }
  void setTunerMuted(bool muted) override { tunerMuted_ = muted; }
  bool tunerMuted() const { return tunerMuted_; }
  juce::var getTunerReading() override { return signal_ != nullptr ? signal_->tuner() : tuner_; }
  void startAutoBalance() override {}
  void cancelAutoBalance() override {}
  juce::var pollAutoBalance() override { return autoMeasure_; }
  void startAutoOffset() override {}
  void cancelAutoOffset() override {}
  juce::var pollAutoOffset() override { return autoMeasure_; }

  resoniq::Workstation* workstation() override;
  juce::File sessionsFolder() override;
  juce::File labFolder() override { return sessionsFolder().getChildFile("Lab"); }
  juce::Result recordingSource(resoniq::Workstation::Source&) override;
  juce::var captureRig(juce::String& error) override;
  juce::Result applyRig(const juce::var& rig) override;
  juce::var captureSnapshotRig(int index, juce::String& error) override;
  juce::var capturePresetRig(const juce::String& presetId, juce::String& error) override;
  juce::File rigFiles() override { return sessionsFolder().getChildFile("Rig files"); }
  bool keepRigFile(const juce::File& file) override { return rigFiles().createDirectory() && file.copyFileTo(rigFiles().getChildFile(file.getFileName())); }
  std::unique_ptr<resoniq::RigRenderer> makeRigRenderer() override;
  // Rigs take this long to load, for a view that is closed meanwhile.
  void slowRigs(int ms) { rigLoadMs_ = ms; }
  void setMetrics(const juce::var& metrics) { metrics_ = metrics; }  // in place of the usual ones
  void resetPerformanceMetrics() override { ++metricsResets_; }
  int metricsResets() const { return metricsResets_; }
  juce::var getPerformanceMetrics() override;
  void clearOutputRunaway() override { runaway_ = false; }
  // As the engine cutting an output that ran away.
  void setRunaway() { runaway_ = true; }
  // As the engine silencing a block's broken signal, and giving up on it.
  void setFaults(const std::string& blockId, int count) { faults_[blockId] = count; }
  void switchOff(const std::string& blockId);
  void setMeters(juce::var meters) { meters_ = std::move(meters); }

  // The workstation is the real one. This plays it `seconds` of a guitar at
  // once, as an audio device would over that time.
  void playAudio(double seconds);
  const std::vector<juce::var>& appliedRigs() const { return appliedRigs_; }

  juce::String pluginVersion() override { return version_; }
  juce::String uniqueDeviceId() override { return "testbed-device"; }
  void setAccessToken(const juce::String&) override {}
  void copyToClipboard(const juce::String&) override {}
  bool copyLogs() override { return true; }
  juce::String revealLogs() override { return "/tmp/TONE3000.log"; }
  bool canOpenPresetsFolder() override { return true; }
  bool openPresetsFolder() override { return true; }
  bool canOpenDateTimeSettings() override { return true; }
  bool openDateTimeSettings() override { return true; }
  bool forwardKeyToHost(HostKey) override { return false; }

private:
  static juce::var okResult();
  juce::DynamicObject* findBlock(const std::string& blockId);
  juce::Array<juce::var>* mics(const std::string& blockId);
  juce::DynamicObject* macro(int index);
  void remember() { undo_.push_back(chain_.clone()); redo_.clear(); }
  void bumpChain();
  juce::DynamicObject& snapshots();
  bool step(std::vector<juce::var>& from, std::vector<juce::var>& to);
  juce::DynamicObject* paramsOf(const std::string& blockId);
  bool setBlockEq(const std::string& blockId, const char* name, const juce::var& value);
  void notifyMidiMapChanged();
  // Set or clear the "branch" / "merge" routing.
  bool setRouting(const juce::String& routing, const juce::String& side, const std::string& after);
  bool clearRouting(const juce::String& routing);

  // Parameters need a processor for change gestures; this one has no audio.
  struct Params;
  std::unique_ptr<Params> params_;

  juce::var chain_;
  juce::var device_;
  juce::var midiMap_;
  juce::var presets_;
  std::vector<Move> presetMoves_;
  std::vector<ChainMove> chainMoves_;
  std::vector<juce::String> machineDefaults_;
  juce::var meters_;
  juce::var tuner_;
  bool tunerMuted_ = false;
  juce::var autoMeasure_;
  juce::String version_;
  std::unique_ptr<MockSignal> signal_;
  std::unique_ptr<resoniq::Workstation> station_;
  std::unique_ptr<juce::TimedCallback> audio_;
  juce::int64 played_{0};
  juce::File sessions_;
  std::vector<juce::var> appliedRigs_;
  std::vector<juce::var> undo_, redo_;
  bool grouping_{false};
  juce::var triedOver_;  // the chain without the tone under trial
  juce::var bredFrom_;  // the lanes as they are without a variation
  int metricsResets_{0};
  juce::var metrics_;
  bool runaway_ = false;
  struct Group {
    juce::String id, name;
    juce::Array<juce::var> blocks;
  };
  std::vector<Group> groups_;
  std::map<std::string, int> faults_;
  int rigLoadMs_ = 0;
};

}  // namespace t3k::ui::testbed
