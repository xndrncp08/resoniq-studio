// ui::Backend over the real TONE3000Processor. Owns the standalone
// audio-settings controller (nullptr in hosts) and forwards its
// device-change pushes and the MIDI mapper's change hook to Backend
// listeners.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Backend.h"
#include "Processor.h"
#include "StandaloneAudioSettings.h"

namespace t3k::ui {

class ProcessorBackend : public Backend {
public:
  // `peerHost` is the editor: its window peer handle is what host-key
  // forwarding needs.
  ProcessorBackend(TONE3000Processor& processor, juce::Component& peerHost);
  ~ProcessorBackend() override;

  juce::RangedAudioParameter* parameter(const juce::String& id) override;

  juce::var getChainState(int knownRevision) override;
  juce::uint32 chainRevision() override;
  bool undoChain() override;
  bool redoChain() override;
  bool resetToDefault() override;
  void asOneEdit(const std::function<void()>& edits) override;

  std::string loadTone(const juce::String& toneJson, const std::string& targetInsertId) override;
  juce::var loadLocalTonePath(const juce::File& source, const std::string& targetInsertId) override;
  juce::var loadLocalToneUrls(const juce::Array<juce::URL>& sources,
                              const std::string& targetInsertId) override;
  bool swapTone(const std::string& blockId, const juce::String& toneJson) override;
  bool beginAudition(const juce::String& toneJson, const std::string& targetId) override;
  bool beginAudition(const ToneShelf::Contents& contents, const std::string& targetId) override;
  std::unique_ptr<ToneShelf> toneShelf() override;
  bool commitAudition() override;
  bool cancelAudition() override;
  bool refreshToneMetadata(const juce::String& toneJson) override;
  bool switchModel(const std::string& blockId, int modelId, const juce::var& model) override;
  bool retryModelLoad(const std::string& blockId) override;
  bool removeChainBlock(const std::string& blockId) override;
  bool reorderChainBlocks(const std::vector<std::string>& newOrder) override;
  bool moveBlockToChain(const std::string& blockId, const juce::String& side, int index) override;
  std::string duplicateChainBlock(const std::string& blockId, const juce::String& side,
                                  int index) override;
  bool copyChainBlock(const std::string& blockId) override;
  std::string pasteChainBlock(const juce::String& side, int index) override;
  bool swapChains() override;
  bool setChainBranch(const juce::String& side, const std::string& afterBlockId) override;
  bool clearChainBranch() override;
  bool setBranchMode(const juce::String& mode) override;
  bool setBranchCrossover(double hz) override;
  bool setChainMerge(const juce::String& side, const std::string& afterBlockId) override;
  bool clearChainMerge() override;
  void setStereoMode(bool enabled) override;
  void setInputMode(const juce::String& mode) override;
  void setSpreadPre(bool pre) override;
  void setActiveEditChain(const juce::String& side) override;
  void setNamSlimSizeDefault(double slimSize) override;
  void setMultiCore(bool enabled) override;
  void persistParamAsMachineDefault(const juce::String& id) override;

  std::string addFxBlock(const juce::String& kind, const std::string& targetInsertId) override;
  std::string addFxBlock(const juce::String& kind, const juce::String& side, int index) override;
  bool setBlockFxParam(const std::string& blockId, const juce::String& param, double value) override;
  juce::var loadCabMic(const std::string& blockId, int slot, const juce::String& toneJson) override;
  juce::var loadCabMicFile(const std::string& blockId, int slot, const juce::File& file) override;
  bool removeCabMic(const std::string& blockId, int slot) override;
  bool setCabMicTimings(const std::string& blockId, const std::vector<std::pair<double, bool>>& delayMsAndInvert) override;
  bool setCabMicParam(const std::string& blockId, int slot, const juce::String& param, const juce::var& value) override;
  std::vector<juce::AudioBuffer<float>> getCabMicIrs(const std::string& blockId) override;
  juce::var getGroups() override;
  juce::var saveGroup(const juce::String& name, const std::string& firstBlockId, const std::string& lastBlockId) override;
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
  bool setBlockParam(const std::string& blockId, const juce::String& param, double value) override;
  bool setBlockSlimSize(const std::string& blockId, double slimSize) override;
  bool setBlockIrStereo(const std::string& blockId, bool stereo) override;
  bool setBlockEqBand(const std::string& blockId, int bandIndex, const juce::var& band) override;
  bool setBlockEqEnabled(const std::string& blockId, bool enabled) override;
  bool setBlockEqPre(const std::string& blockId, bool pre) override;
  bool resetBlockEq(const std::string& blockId) override;
  bool setBlockSpectrumEnabled(const std::string& blockId, bool enabled) override;
  juce::var getBlockSpectrum(const std::string& blockId) override;

  juce::var getPresetList() override;
  juce::var savePreset(const juce::String& name) override;
  bool loadPreset(const juce::String& presetId) override;
  bool renamePreset(const juce::String& presetId, const juce::String& newName) override;
  bool deletePreset(const juce::String& presetId) override;
  bool movePreset(const juce::String& presetId, int delta) override;

  void exportPresetBackup(const juce::File& file, PresetTransferDone done) override;
  void importPresets(const juce::Array<juce::URL>& urls, PresetTransferDone done) override;

  juce::var getAudioDeviceState() override;
  juce::var setAudioDeviceType(const juce::String& typeName) override;
  juce::var setAudioDevice(const juce::String& kind, const juce::String& name) override;
  juce::var setAudioInputChannels(const juce::Array<juce::var>& indices) override;
  juce::var setAudioOutputPair(int pairIndex) override;
  juce::var setAudioSampleRate(double rate) override;
  juce::var setAudioBufferSize(int samples) override;
  juce::var setHearYourself(bool hear) override;
  juce::var playTestTone() override;
  juce::var openAudioControlPanel() override;
  juce::var restartAudioDevice() override;
  juce::var openMicSettings() override;
  juce::var setMidiInputEnabled(const juce::String& id, bool enabled) override;
  juce::var midiProfile(bool save) override;
  juce::String midiMonitor() override;
  juce::var openBluetoothMidiPairing() override;
  void setAudioInputMetering(bool enabled) override;
  juce::var getAudioInputLevels() override;

  juce::var getMidiMapState() override;
  void setMidiChannelFilter(int channel) override;
  void startMidiLearn(const juce::String& targetId) override;
  void cancelMidiLearn() override;
  bool removeMidiMapping(const juce::String& targetId) override;
  bool setMidiCcMapping(const juce::String& targetId, int cc) override;
  bool setMidiMappingOptions(const juce::String& targetId, const juce::var& options) override;

  juce::var getMeterLevels() override;
  void setTunerEnabled(bool enabled) override;
  void setTunerMuted(bool muted) override;
  juce::var getTunerReading() override;
  void startAutoBalance() override;
  void cancelAutoBalance() override;
  juce::var pollAutoBalance() override;
  void startAutoOffset() override;
  void cancelAutoOffset() override;
  juce::var pollAutoOffset() override;

  resoniq::Workstation* workstation() override;
  juce::File sessionsFolder() override;
  juce::File labFolder() override;
  juce::Result recordingSource(resoniq::Workstation::Source&) override;
  juce::var captureRig(juce::String& error) override;
  juce::Result applyRig(const juce::var& rig) override;
  juce::var captureSnapshotRig(int index, juce::String& error) override;
  juce::var capturePresetRig(const juce::String& presetId, juce::String& error) override;
  juce::File rigFiles() override;
  bool keepRigFile(const juce::File&) override;
  std::unique_ptr<resoniq::RigRenderer> makeRigRenderer() override;
  void resetPerformanceMetrics() override;
  juce::var getPerformanceMetrics() override;
  void clearOutputRunaway() override;

  juce::String pluginVersion() override;
  juce::String uniqueDeviceId() override;
  void setAccessToken(const juce::String& token) override;
  void copyToClipboard(const juce::String& text) override;
  bool copyLogs() override;
  juce::String revealLogs() override;
  bool canOpenPresetsFolder() override;
  bool openPresetsFolder() override;
  bool canOpenDateTimeSettings() override;
  bool openDateTimeSettings() override;
  bool forwardKeyToHost(HostKey key) override;

private:
  // Standalone-only calls resolve to void in hosts.
  template <typename Fn>
  juce::var withAudioSettings(Fn&& fn) {
    return audioSettings_ != nullptr ? fn(*audioSettings_) : juce::var();
  }

  TONE3000Processor& processor_;
  juce::Component& peerHost_;
  std::unique_ptr<StandaloneAudioSettings> audioSettings_;
  JUCE_DECLARE_WEAK_REFERENCEABLE(ProcessorBackend)
};

}  // namespace t3k::ui
