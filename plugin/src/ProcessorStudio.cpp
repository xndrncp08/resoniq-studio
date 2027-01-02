// The workstation around the rig (studio/), and the rig as something to keep.
#include "LegacyParamIds.h"
#include "Processor.h"
#include "RigArchive.h"
#include "ToneShelf.h"
#include "studio/Workstation.h"

namespace {
constexpr int kStationHz = 20;  // how often the disk side of playing and recording is seen to
constexpr const char* kInterfaceOnly[] = {"editorWidth", "editorHeight"};
}  // namespace

void TONE3000Processor::openWorkstation() {
  jassert(station == nullptr);
  station = std::make_unique<resoniq::Workstation>();
  if (getSampleRate() > 0.0)
    station->prepare(getSampleRate(), juce::jmax(1, getBlockSize()));
  stationClock = std::make_unique<juce::TimedCallback>([this] { station->update(); });
  stationClock->startTimerHz(kStationHz);
}

namespace {
juce::var archived(juce::ValueTree state, juce::String& error) {
  for (const auto* property : kInterfaceOnly) state.removeProperty(property, nullptr);
  state.removeChild(state.getChildWithName("MidiMappings"), nullptr);
  return t3k::rig_archive::fromTree(state, t3k::rig_archive::defaultStore(), error);
}
}  // namespace

juce::var TONE3000Processor::captureRig(juce::String& error) { return archived(stateTree(), error); }

std::unique_ptr<ToneShelf> TONE3000Processor::toneShelf() {
  return makeToneShelf(presetManager, [this] { return stateTree(); });
}

// What selectScene does to the engine, done to its state. Keep the two alike.
juce::var TONE3000Processor::captureSceneRig(int scene, juce::String& error) {
  if (scene < 0 || scene >= kNumScenes) {
    error = "There is no such snapshot.";
    return {};
  }
  auto state = stateTree();
  auto chain = state.getChildWithName("ChainSnapshot");
  auto stored = chain.getChildWithName("Scenes");
  const bool blended = stored.hasProperty("morphFrom");  // which belongs to no scene
  const int active = stored.getProperty("active", 0);
  if (scene == active && !blended) return archived(state, error);

  if (!stored.isValid()) {
    // Scenes stand before the macros, as captureChainSnapshot has them.
    stored = juce::ValueTree("Scenes");
    chain.addChild(stored, chain.indexOf(chain.getChildWithName("Macros")), nullptr);
  }
  if (!blended) {
    // From the saved blocks, which have no unkept variation in them.
    juce::ValueTree left("Scene");
    for (const auto& lane : chain)
      for (const auto& block : lane) {
        if (!block.hasType("ChainBlock") || block["type"] == "insert") continue;
        juce::ValueTree settings("ChainBlock");
        settings.copyPropertiesFrom(block, nullptr);
        settings.removeProperty("toneJson", nullptr);
        for (const auto& part : block)
          if (!part.hasType("Mics") && !part.hasType("ModelCache")) settings.appendChild(part.createCopy(), nullptr);
        left.appendChild(settings, nullptr);
      }
    {
      const juce::ScopedLock lock(chainMutex);
      left.appendChild(captureKnobs(), nullptr);
    }
    auto old = stored.getChildWithProperty("index", active);
    left.setProperty("index", active, nullptr);
    left.setProperty("stored", true, nullptr);
    left.setProperty("name", old["name"].toString(), nullptr);
    if (const auto lineage = old.getChildWithName("Lineage"); lineage.isValid()) left.appendChild(lineage.createCopy(), nullptr);
    int at = 0;
    while (at < stored.getNumChildren() && static_cast<int>(stored.getChild(at)["index"]) < active) ++at;
    stored.removeChild(old, nullptr);
    stored.addChild(left, at, nullptr);
  }
  for (const char* property : {"morphFrom", "morphTo", "morphPosition"}) stored.removeProperty(property, nullptr);
  stored.setProperty("active", scene, nullptr);

  // A scene that was never visited is the one it is entered from.
  auto entered = stored.getChildWithProperty("index", scene);
  if (!entered["stored"]) return archived(state, error);
  for (auto lane : chain)
    for (auto block : lane) {
      const auto settings = block.hasType("ChainBlock") ? entered.getChildWithProperty("id", block["id"]) : juce::ValueTree();
      if (!settings.isValid() || settings["type"] != block["type"]) continue;
      for (const char* control : {"enabled", "normalize", "inputGain", "outputGain", "mix"})
        if (settings.hasProperty(control)) block.setProperty(control, settings[control], nullptr);
        else block.removeProperty(control, nullptr);
      for (const char* part : {"Fx", "Eq"}) {
        const int at = block.indexOf(block.getChildWithName(part));
        block.removeChild(at, nullptr);
        if (const auto own = settings.getChildWithName(part); own.isValid()) block.addChild(own.createCopy(), at, nullptr);
      }
    }
  const auto knobs = entered.getChildWithName("Knobs");
  auto parameterState = state.getChildWithName("PARAMETERS");
  for (int i = 0; i < knobs.getNumProperties(); ++i) {
    const auto id = knobs.getPropertyName(i);
    if (auto knob = parameterState.getChildWithProperty("id", id.toString()); knob.isValid()) knob.setProperty("value", knobs[id], nullptr);
  }
  // The live blocks are this scene now, so only its name is stored.
  for (int i = entered.getNumChildren(); --i >= 0;)
    if (!entered.getChild(i).hasType("Lineage")) entered.removeChild(i, nullptr);
  entered.setProperty("stored", false, nullptr);
  return archived(state, error);
}

juce::var TONE3000Processor::capturePresetRig(const juce::String& presetId, juce::String& error) {
  const auto preset = presetManager.load(presetId);
  const auto snapshot = preset.getChildWithName("ChainSnapshot");
  if (!snapshot.isValid()) {
    error = "This preset could not be read.";
    return {};
  }
  auto state = stateTree();
  state.setProperty("activePresetId", presetId, nullptr);
  state.setProperty("activePresetName", preset["name"], nullptr);
  state.removeChild(state.getChildWithName("ChainSnapshot"), nullptr);
  state.appendChild(snapshot.createCopy(), nullptr);
  auto from = preset.getChildWithName("Params").createCopy(), to = state.getChildWithName("PARAMETERS");
  t3k::legacy_ids::migrateParamIds(from, "id");
  // What a preset does not name is at its default (see applyPresetParameters).
  for (const auto& id : presetParameterIds())
    if (const auto* p = parameters.getParameter(id)) {
      const auto stored = from.getChildWithProperty("id", id);
      to.getChildWithProperty("id", id).setProperty(
          "value", stored.isValid() ? stored["value"] : juce::var(p->convertFrom0to1(p->getDefaultValue())), nullptr);
    }
  return archived(state, error);
}

namespace {
juce::Result readRig(const juce::var& rig, juce::ValueTree& state) {
  juce::StringArray missing;
  state = t3k::rig_archive::toTree(rig, t3k::rig_archive::defaultStore(), &missing);
  if (!state.hasType("TONE3000State"))
    return juce::Result::fail("This is not a rig.");
  // A catalog tone can still be fetched again, so this is not the end of it.
  if (!missing.isEmpty())
    juce::Logger::writeToLog("[Rig] Files gone: " + missing.joinIntoString(", "));
  return juce::Result::ok();
}
}  // namespace

juce::Result TONE3000Processor::applyRig(const juce::var& rig) {
  juce::ValueTree state;
  if (const auto read = readRig(rig, state); read.failed())
    return read;
  juce::ValueTree preset(PresetManager::kPresetTag), params("Params");
  preset.setProperty("name", state["activePresetName"], nullptr);
  params.copyPropertiesAndChildrenFrom(state.getChildWithName("PARAMETERS"), nullptr);
  preset.appendChild(params, nullptr);
  preset.appendChild(state.getChildWithName("ChainSnapshot").createCopy(), nullptr);
  supersedeStagedPreset();
  applyPreset(state["activePresetId"].toString(), preset);
  return juce::Result::ok();
}

juce::Result TONE3000Processor::becomeRig(const juce::var& rig) {
  juce::ValueTree state;
  if (const auto read = readRig(rig, state); read.failed())
    return read;
  restoreState(state);
  return juce::Result::ok();
}
