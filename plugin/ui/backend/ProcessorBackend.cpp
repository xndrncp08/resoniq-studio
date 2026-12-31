#include "ProcessorBackend.h"

#include "AppData.h"
#include "LiveRig.h"
#include "RigArchive.h"

#include "T3kConfig.h"

#include "WindowKeyEvents.h"

namespace t3k::ui {

ProcessorBackend::ProcessorBackend(TONE3000Processor& processor, juce::Component& peerHost)
    : processor_(processor), peerHost_(peerHost) {
  // Bespoke audio settings (standalone only): the controller listens to the
  // device manager and pushes changes; stores re-pull state on the event.
  if (StandaloneAudioSettings::isAvailable())
    audioSettings_ = std::make_unique<StandaloneAudioSettings>(processor_, [this] {
      listeners.call([](Listener& l) { l.audioDeviceChanged(); });
    });

  // MIDI map push (all builds): learn commits, removals and state restores
  // land as one event so the settings UI re-pulls instead of polling.
  processor_.midiMapper.onChanged = [this] {
    listeners.call([](Listener& l) { l.midiMapChanged(); });
  };
  processor_.midiMapper.onTunerToggle = [this] {
    listeners.call([](Listener& l) { l.tunerToggleRequested(); });
  };
  processor_.midiMapper.onStudioControl = [this](const juce::String& targetId) {
    listeners.call([&](Listener& l) { l.studioControlPressed(targetId); });
  };
}

ProcessorBackend::~ProcessorBackend() {
  masterReference.clear();
  // The mapper outlives the editor (it's the processor's): detach our hooks.
  processor_.midiMapper.onChanged = nullptr;
  processor_.midiMapper.onTunerToggle = nullptr;
  processor_.midiMapper.onStudioControl = nullptr;
  // Tear down the audio settings controller before the listeners it reports to.
  audioSettings_.reset();
  // The tuner and block spectrum analyzers are only useful while the UI is
  // visible; stop feeding them when the editor goes away.
  processor_.setTunerEnabled(false);
  processor_.disableAllBlockSpectrums();
}

juce::RangedAudioParameter* ProcessorBackend::parameter(const juce::String& id) {
  return processor_.parameters.getParameter(id);
}

// Chain state / history
juce::var ProcessorBackend::getChainState(int knownRevision) {
  return processor_.getChainState(knownRevision);
}
juce::uint32 ProcessorBackend::chainRevision() { return processor_.getCurrentChainRevision(); }
bool ProcessorBackend::undoChain() { return processor_.undoChain(); }
bool ProcessorBackend::redoChain() { return processor_.redoChain(); }
bool ProcessorBackend::resetToDefault() { return processor_.resetToDefault(); }
void ProcessorBackend::asOneEdit(const std::function<void()>& edits) { processor_.asOneEdit(edits); }

// Chain mutations
std::string ProcessorBackend::loadTone(const juce::String& toneJson,
                                       const std::string& targetInsertId) {
  return processor_.loadTone(toneJson, targetInsertId);
}
juce::var ProcessorBackend::loadLocalTonePath(const juce::File& source,
                                              const std::string& targetInsertId) {
  return processor_.loadLocalTonePath(source, targetInsertId);
}
juce::var ProcessorBackend::loadLocalToneUrls(const juce::Array<juce::URL>& sources,
                                              const std::string& targetInsertId) {
  return processor_.loadLocalToneUrls(sources, targetInsertId);
}
bool ProcessorBackend::swapTone(const std::string& blockId, const juce::String& toneJson) {
  return processor_.swapTone(blockId, toneJson);
}
bool ProcessorBackend::beginAudition(const juce::String& toneJson, const std::string& targetId) {
  return processor_.beginAudition(toneJson, targetId);
}
bool ProcessorBackend::beginAudition(const ToneShelf::Contents& contents, const std::string& targetId) {
  return !contents.bytes.empty() && processor_.beginAudition(contents.tone, targetId, contents.bytes);
}
std::unique_ptr<ToneShelf> ProcessorBackend::toneShelf() { return processor_.toneShelf(); }
bool ProcessorBackend::commitAudition() { return processor_.commitAudition(); }
bool ProcessorBackend::cancelAudition() { return processor_.cancelAudition(); }
bool ProcessorBackend::refreshToneMetadata(const juce::String& toneJson) {
  return processor_.refreshToneMetadata(toneJson);
}
bool ProcessorBackend::switchModel(const std::string& blockId, int modelId, const juce::var& model) {
  return processor_.switchModel(blockId, modelId, model);
}
bool ProcessorBackend::retryModelLoad(const std::string& blockId) {
  return processor_.retryModelLoad(blockId);
}
bool ProcessorBackend::removeChainBlock(const std::string& blockId) {
  return processor_.removeChainBlock(blockId);
}
bool ProcessorBackend::reorderChainBlocks(const std::vector<std::string>& newOrder) {
  return processor_.reorderChainBlocks(newOrder);
}
bool ProcessorBackend::moveBlockToChain(const std::string& blockId, const juce::String& side,
                                        int index) {
  return processor_.moveBlockToChain(blockId, side, index);
}
std::string ProcessorBackend::duplicateChainBlock(const std::string& blockId,
                                                  const juce::String& side, int index) {
  return processor_.duplicateChainBlock(blockId, side, index);
}
bool ProcessorBackend::copyChainBlock(const std::string& blockId) {
  return processor_.copyChainBlock(blockId);
}
std::string ProcessorBackend::pasteChainBlock(const juce::String& side, int index) {
  return processor_.pasteChainBlock(side, index);
}
bool ProcessorBackend::swapChains() { return processor_.swapChains(); }
bool ProcessorBackend::setChainBranch(const juce::String& side, const std::string& afterBlockId) {
  return processor_.setChainBranch(side, afterBlockId);
}
bool ProcessorBackend::clearChainBranch() { return processor_.clearChainBranch(); }
bool ProcessorBackend::setBranchMode(const juce::String& mode) { return processor_.setBranchMode(mode); }
bool ProcessorBackend::setBranchCrossover(double hz) { return processor_.setBranchCrossover(hz); }
bool ProcessorBackend::setChainMerge(const juce::String& side, const std::string& afterBlockId) {
  return processor_.setChainMerge(side, afterBlockId);
}
bool ProcessorBackend::clearChainMerge() { return processor_.clearChainMerge(); }
void ProcessorBackend::setStereoMode(bool enabled) { processor_.setStereoMode(enabled); }
void ProcessorBackend::setSpreadPre(bool pre) { processor_.setSpreadPre(pre); }
void ProcessorBackend::setInputMode(const juce::String& mode) {
  processor_.setInputMode(TONE3000Processor::inputModeFromString(mode));
}
void ProcessorBackend::setActiveEditChain(const juce::String& side) {
  processor_.setActiveEditChain(side);
}
void ProcessorBackend::setNamSlimSizeDefault(double slimSize) {
  processor_.setNamSlimSizeDefault(slimSize);
}
void ProcessorBackend::setMultiCore(bool enabled) { processor_.setMultiCoreEnabled(enabled); }
void ProcessorBackend::persistParamAsMachineDefault(const juce::String& id) {
  processor_.persistParameterAsMachineDefault(id);
}

// Pedals and snapshots
std::string ProcessorBackend::addFxBlock(const juce::String& kind, const std::string& targetInsertId) {
  return processor_.addFxBlock(kind, targetInsertId);
}

std::string ProcessorBackend::addFxBlock(const juce::String& kind, const juce::String& side, int index) {
  return processor_.addFxBlock(kind, side, index);
}
bool ProcessorBackend::setBlockFxParam(const std::string& blockId, const juce::String& param,
                                       double value) {
  return processor_.setBlockFxParam(blockId, param, value);
}
bool ProcessorBackend::selectSnapshot(int index) { return processor_.selectScene(index); }
bool ProcessorBackend::renameSnapshot(int index, const juce::String& name) {
  return processor_.renameScene(index, name);
}
bool ProcessorBackend::generateVariations(const VariationRequest& r) {
  static_assert(kMaxVariations == TONE3000Processor::kMaxVariations && kParentLive == TONE3000Processor::kParentLive &&
                kParentNone == TONE3000Processor::kParentNone && kParentVariation == TONE3000Processor::kParentVariation);
  return processor_.generateVariations({r.seed, r.amount, r.count, r.parentA, r.parentB, r.lockedBlocks, r.lockGains, r.lockEq, r.lockEffects});
}
bool ProcessorBackend::auditionVariation(int index) { return processor_.auditionVariation(index); }
bool ProcessorBackend::keepVariation(int index, int snapshot) { return processor_.keepVariation(index, snapshot); }
void ProcessorBackend::discardVariations() { processor_.discardVariations(); }

// Per-block params / EQ / spectrum
bool ProcessorBackend::setBlockParam(const std::string& blockId, const juce::String& param,
                                     double value) {
  return processor_.setBlockParam(blockId, param, value);
}
bool ProcessorBackend::setBlockSlimSize(const std::string& blockId, double slimSize) {
  return processor_.setBlockSlimSize(blockId, slimSize);
}
bool ProcessorBackend::setBlockIrStereo(const std::string& blockId, bool stereo) {
  return processor_.setBlockIrStereo(blockId, stereo);
}
bool ProcessorBackend::setBlockEqBand(const std::string& blockId, int bandIndex,
                                      const juce::var& band) {
  return band.isObject() && processor_.setBlockEqBand(blockId, bandIndex, band);
}
bool ProcessorBackend::setBlockEqEnabled(const std::string& blockId, bool enabled) {
  return processor_.setBlockEqEnabled(blockId, enabled);
}
bool ProcessorBackend::setBlockEqPre(const std::string& blockId, bool pre) {
  return processor_.setBlockEqPre(blockId, pre);
}
bool ProcessorBackend::resetBlockEq(const std::string& blockId) {
  return processor_.resetBlockEq(blockId);
}
bool ProcessorBackend::setBlockSpectrumEnabled(const std::string& blockId, bool enabled) {
  return processor_.setBlockSpectrumEnabled(blockId, enabled);
}
juce::var ProcessorBackend::getBlockSpectrum(const std::string& blockId) {
  return processor_.getBlockSpectrum(blockId);
}

// Presets
juce::var ProcessorBackend::getPresetList() { return processor_.getPresetList(); }
juce::var ProcessorBackend::savePreset(const juce::String& name) {
  return processor_.savePreset(name);
}
bool ProcessorBackend::loadPreset(const juce::String& presetId) {
  return processor_.loadPreset(presetId);
}
bool ProcessorBackend::renamePreset(const juce::String& presetId, const juce::String& newName) {
  return processor_.renamePreset(presetId, newName);
}
bool ProcessorBackend::deletePreset(const juce::String& presetId) {
  return processor_.deletePreset(presetId);
}
bool ProcessorBackend::movePreset(const juce::String& presetId, int delta) {
  return processor_.movePreset(presetId, delta);
}

void ProcessorBackend::exportPresetBackup(const juce::File& file, PresetTransferDone done) {
  // The worker owns a file-store copy, never an editor or processor pointer.
  juce::Thread::launch([store = processor_.presetStoreForTransfer(), file, done = std::move(done)] {
    const auto result = store.exportBackup(file);
    juce::MessageManager::callAsync([done, result] { done(result); });
  });
}

void ProcessorBackend::importPresets(const juce::Array<juce::URL>& urls, PresetTransferDone done) {
  juce::WeakReference<ProcessorBackend> self(this);
  juce::Thread::launch([store = processor_.presetStoreForTransfer(), urls, self, done = std::move(done)] {
    // Keep the bookmarked URLs alive and open them through URL, not File: on
    // iOS an iCloud/Files document may be outside the app's sandbox.
    const auto result = [&]() -> juce::Result {
      constexpr juce::int64 maxBytes = 2LL * 1024 * 1024 * 1024;
      juce::OwnedArray<juce::TemporaryFile> copies;
      juce::Array<juce::File> files;
      for (const auto& url : urls) {
        auto input = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress));
        if (!input) return juce::Result::fail("Could not open " + url.getFileName());
        const auto local = copies.add(new juce::TemporaryFile())->getFile();
        juce::FileOutputStream output(local);
        if (!output.openedOk()) return juce::Result::fail("Could not create the import file.");
        const auto size = output.writeFromInputStream(*input, maxBytes + 1);
        output.flush();
        if (size > maxBytes || output.getStatus().failed())
          return juce::Result::fail(url.getFileName() + " is too large or could not be read.");
        files.add(local);
      }
      return store.importPresets(files);
    }();
    juce::MessageManager::callAsync([self, done, result] {
      if (self != nullptr && result.wasOk()) self->processor_.presetsImported();
      done(result);
    });
  });
}

// Audio device settings (standalone only)
juce::var ProcessorBackend::getAudioDeviceState() {
  return withAudioSettings([](auto& s) { return s.getState(); });
}
juce::var ProcessorBackend::setAudioDeviceType(const juce::String& typeName) {
  return withAudioSettings([&](auto& s) { return s.setDeviceType(typeName); });
}
juce::var ProcessorBackend::setAudioDevice(const juce::String& kind, const juce::String& name) {
  return withAudioSettings([&](auto& s) { return s.setDevice(kind, name); });
}
juce::var ProcessorBackend::setAudioInputChannels(const juce::Array<juce::var>& indices) {
  return withAudioSettings([&](auto& s) { return s.setInputChannels(indices); });
}
juce::var ProcessorBackend::setAudioOutputPair(int pairIndex) {
  return withAudioSettings([&](auto& s) { return s.setOutputPair(pairIndex); });
}
juce::var ProcessorBackend::setAudioSampleRate(double rate) {
  return withAudioSettings([&](auto& s) { return s.setSampleRate(rate); });
}
juce::var ProcessorBackend::setAudioBufferSize(int samples) {
  return withAudioSettings([&](auto& s) { return s.setBufferSize(samples); });
}
juce::var ProcessorBackend::setHearYourself(bool hear) {
  return withAudioSettings([&](auto& s) { return s.setHearYourself(hear); });
}
juce::var ProcessorBackend::playTestTone() {
  return withAudioSettings([](auto& s) { return s.playTestTone(); });
}
juce::var ProcessorBackend::openAudioControlPanel() {
  return withAudioSettings([](auto& s) { return s.openControlPanel(); });
}
juce::var ProcessorBackend::restartAudioDevice() {
  return withAudioSettings([](auto& s) { return s.restartDevice(); });
}
juce::var ProcessorBackend::openMicSettings() {
  return withAudioSettings([](auto& s) { return s.openMicSettings(); });
}
juce::var ProcessorBackend::setMidiInputEnabled(const juce::String& id, bool enabled) {
  return withAudioSettings([&](auto& s) { return s.setMidiInputEnabled(id, enabled); });
}
juce::var ProcessorBackend::midiProfile(bool save) {
  return withAudioSettings([&](auto& s) { return s.midiProfile(save); });
}
juce::String ProcessorBackend::midiMonitor() {
  return audioSettings_ ? audioSettings_->midiMonitor() : juce::String();
}
juce::var ProcessorBackend::openBluetoothMidiPairing() {
  return withAudioSettings([](auto& s) { return s.openBluetoothMidiPairing(); });
}
void ProcessorBackend::setAudioInputMetering(bool enabled) {
  if (audioSettings_ != nullptr) audioSettings_->setInputMetering(enabled);
}
juce::var ProcessorBackend::getAudioInputLevels() {
  return withAudioSettings([](auto& s) { return s.getInputLevels(); });
}

// MIDI mapping
juce::var ProcessorBackend::getMidiMapState() { return processor_.midiMapper.getState(); }
void ProcessorBackend::setMidiChannelFilter(int channel) {
  processor_.midiMapper.setChannelFilter(channel);
}
void ProcessorBackend::startMidiLearn(const juce::String& targetId) {
  processor_.midiMapper.startLearn(targetId);
}
void ProcessorBackend::cancelMidiLearn() { processor_.midiMapper.cancelLearn(); }
bool ProcessorBackend::removeMidiMapping(const juce::String& targetId) {
  return processor_.midiMapper.removeMapping(targetId);
}
bool ProcessorBackend::setMidiMappingOptions(const juce::String& targetId, const juce::var& options) {
  return processor_.midiMapper.setMappingOptions(targetId, options);
}
bool ProcessorBackend::setMidiCcMapping(const juce::String& targetId, int cc) {
  return processor_.midiMapper.setCcMapping(targetId, cc);
}

// Meters / tuner / auto-measure
juce::var ProcessorBackend::getMeterLevels() { return processor_.getMeterLevels(); }
void ProcessorBackend::setTunerEnabled(bool enabled) { processor_.setTunerEnabled(enabled); }
void ProcessorBackend::setTunerMuted(bool muted) { processor_.setTunerMuted(muted); }
juce::var ProcessorBackend::getTunerReading() { return processor_.getTunerReading(); }
void ProcessorBackend::startAutoBalance() { processor_.startAutoBalance(); }
void ProcessorBackend::cancelAutoBalance() { processor_.cancelAutoBalance(); }
juce::var ProcessorBackend::pollAutoBalance() { return processor_.pollAutoBalance(); }
void ProcessorBackend::startAutoOffset() { processor_.startAutoOffset(); }
void ProcessorBackend::cancelAutoOffset() { processor_.cancelAutoOffset(); }
juce::var ProcessorBackend::pollAutoOffset() { return processor_.pollAutoOffset(); }

// Misc
juce::String ProcessorBackend::pluginVersion() { return config::kPluginVersion; }
juce::String ProcessorBackend::uniqueDeviceId() { return juce::SystemStats::getUniqueDeviceID(); }
void ProcessorBackend::setAccessToken(const juce::String& token) {
  processor_.setAccessToken(token, config::kApiOrigin);
}
void ProcessorBackend::copyToClipboard(const juce::String& text) {
  juce::SystemClipboard::copyTextToClipboard(text);
}

bool ProcessorBackend::copyLogs() {
  const juce::File logFile = TONE3000Processor::getLogFile();
  if (!logFile.existsAsFile()) return false;
  // Ship only the tail so we never dump a multi-MB file onto the clipboard.
  juce::String text = logFile.loadFileAsString();
  constexpr int maxChars = 200000;
  if (text.length() > maxChars) text = text.getLastCharacters(maxChars);
  juce::SystemClipboard::copyTextToClipboard(text);
  return true;
}

juce::String ProcessorBackend::revealLogs() {
  const juce::File logFile = TONE3000Processor::getLogFile();
  if (!logFile.existsAsFile()) return {};
  logFile.revealToUser();
  return logFile.getFullPathName();
}

bool ProcessorBackend::canOpenPresetsFolder() {
#if JUCE_IOS
  return false;
#else
  return true;
#endif
}

bool ProcessorBackend::openPresetsFolder() {
  const juce::File dir = processor_.getUserPresetsDir();
  // A fresh install has no folder until the first save; make it so the
  // user lands somewhere they can drop files into.
  if (!dir.isDirectory() && !dir.createDirectory()) return false;
  // startAsProcess opens the folder itself (Finder / Explorer / xdg-open);
  // revealToUser would select it inside its parent instead.
  return dir.startAsProcess();
}

bool ProcessorBackend::canOpenDateTimeSettings() {
#if JUCE_MAC || JUCE_WINDOWS
  return true;
#else
  // No reliable settings URI across Linux desktops; the UI hides the button.
  return false;
#endif
}

bool ProcessorBackend::openDateTimeSettings() {
#if JUCE_MAC
  // Ventura+ pane id; older systems fall back to the settings root.
  return juce::Process::openDocument(
      "x-apple.systempreferences:com.apple.Date-Time-Settings.extension", {});
#elif JUCE_WINDOWS
  return juce::Process::openDocument("ms-settings:dateandtime", {});
#else
  return false;
#endif
}

bool ProcessorBackend::forwardKeyToHost(HostKey key) {
  if (juce::JUCEApplicationBase::isStandaloneApp()) return false;
  if (auto* peer = peerHost_.getPeer())
    HostKeys::forwardKeyToHost(peer->getNativeHandle(),
                               key == HostKey::enter ? HostKeys::HostKey::enter : HostKeys::HostKey::space);
  return true;
}

resoniq::Workstation* ProcessorBackend::workstation() { return processor_.workstation(); }

juce::File ProcessorBackend::sessionsFolder() {
  return juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Resoniq Studio");
}
juce::File ProcessorBackend::labFolder() { return appdata::root().getChildFile("Lab"); }

juce::Result ProcessorBackend::recordingSource(resoniq::Workstation::Source& source) {
  source.roundTripSamples = audioSettings_ != nullptr ? audioSettings_->roundTripSamples() : 0;
  source.rigLatencySamples = processor_.getLatencySamples();
  juce::String error;
  source.rig = processor_.captureRig(error);
  return error.isEmpty() ? juce::Result::ok() : juce::Result::fail(error);
}

juce::var ProcessorBackend::captureRig(juce::String& error) { return processor_.captureRig(error); }
juce::Result ProcessorBackend::applyRig(const juce::var& rig) { return processor_.applyRig(rig); }
juce::var ProcessorBackend::captureSnapshotRig(int index, juce::String& error) { return processor_.captureSceneRig(index, error); }
juce::var ProcessorBackend::capturePresetRig(const juce::String& presetId, juce::String& error) {
  return processor_.capturePresetRig(presetId, error);
}
juce::File ProcessorBackend::rigFiles() { return t3k::rig_archive::defaultStore(); }
bool ProcessorBackend::keepRigFile(const juce::File& file) {
  juce::MemoryBlock bytes;
  if (!file.loadFileAsData(bytes) || t3k::appdata::contentName(bytes.getData(), bytes.getSize()) != file.getFileName()) return false;
  const auto store = t3k::rig_archive::defaultStore(), kept = store.getChildFile(file.getFileName());
  return kept.existsAsFile() || (store.createDirectory() && kept.replaceWithData(bytes.getData(), bytes.getSize()));
}
std::unique_ptr<resoniq::RigRenderer> ProcessorBackend::makeRigRenderer() { return std::make_unique<LiveRig>(); }
void ProcessorBackend::resetPerformanceMetrics() { processor_.resetPerformanceMetrics(); }
juce::var ProcessorBackend::getPerformanceMetrics() { return processor_.getPerformanceMetrics(); }
void ProcessorBackend::clearOutputRunaway() { processor_.clearOutputRunaway(); }

// Cabinet microphones
juce::var ProcessorBackend::loadCabMic(const std::string& blockId, int slot, const juce::String& toneJson) {
  return processor_.loadCabMic(blockId, slot, toneJson);
}
juce::var ProcessorBackend::loadCabMicFile(const std::string& blockId, int slot, const juce::File& file) {
  return processor_.loadCabMicFile(blockId, slot, file);
}
bool ProcessorBackend::removeCabMic(const std::string& blockId, int slot) { return processor_.removeCabMic(blockId, slot); }
bool ProcessorBackend::setCabMicTimings(const std::string& blockId, const std::vector<std::pair<double, bool>>& delayMsAndInvert) {
  std::vector<TONE3000Processor::CabMicTiming> timings;
  for (const auto& [delay, invert] : delayMsAndInvert) timings.push_back({delay, invert});
  return processor_.setCabMicTimings(blockId, timings);
}

bool ProcessorBackend::setCabMicParam(const std::string& blockId, int slot, const juce::String& param, const juce::var& value) {
  return processor_.setCabMicParam(blockId, slot, param, value);
}
std::vector<juce::AudioBuffer<float>> ProcessorBackend::getCabMicIrs(const std::string& blockId) {
  return processor_.getCabMicIrs(blockId);
}

// Groups
juce::var ProcessorBackend::getGroups() { return processor_.getGroups(); }
juce::var ProcessorBackend::saveGroup(const juce::String& name, const std::string& firstBlockId, const std::string& lastBlockId) {
  return processor_.saveGroup(name, firstBlockId, lastBlockId);
}
bool ProcessorBackend::insertGroup(const juce::String& groupId, const juce::String& side, int index) {
  return processor_.insertGroup(groupId, side, index);
}
bool ProcessorBackend::renameGroup(const juce::String& groupId, const juce::String& newName) {
  return processor_.renameGroup(groupId, newName);
}
bool ProcessorBackend::deleteGroup(const juce::String& groupId) { return processor_.deleteGroup(groupId); }

// Macros and morph
bool ProcessorBackend::renameMacro(int index, const juce::String& name) { return processor_.renameMacro(index, name); }
bool ProcessorBackend::setMacroAssignment(int index, const std::string& blockId, const juce::String& target, double min, double max,
                                          const juce::String& curve) {
  return processor_.setMacroAssignment(index, blockId, target, min, max, curve);
}
bool ProcessorBackend::removeMacroAssignment(int index, const std::string& blockId, const juce::String& target) {
  return processor_.removeMacroAssignment(index, blockId, target);
}
bool ProcessorBackend::clearMacro(int index) { return processor_.clearMacro(index); }
juce::var ProcessorBackend::getMacroTargets() { return processor_.getMacroTargets(); }
bool ProcessorBackend::startMorph(int from, int to) { return processor_.startMorph(from, to); }
bool ProcessorBackend::stopMorph() { return processor_.stopMorph(); }
juce::var ProcessorBackend::getMorphReport() { return processor_.getMorphReport(); }

}  // namespace t3k::ui
