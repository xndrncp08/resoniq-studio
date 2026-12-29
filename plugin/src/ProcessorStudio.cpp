// The workstation around the rig (studio/), and the rig as something to keep.
#include "Processor.h"
#include "RigArchive.h"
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

juce::var TONE3000Processor::captureRig(juce::String& error) {
  auto state = stateTree();
  for (const auto* property : kInterfaceOnly) state.removeProperty(property, nullptr);
  state.removeChild(state.getChildWithName("MidiMappings"), nullptr);
  return t3k::rig_archive::fromTree(state, t3k::rig_archive::defaultStore(), error);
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
