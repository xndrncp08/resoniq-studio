#include "Processor.h"

// #############################
// SCENES ("Snapshots" in the UI; that word is taken by undo in this code)
// #############################
//
// A preset holds kNumScenes settings of the same rig: which blocks are on and
// how every block's controls are set. Switching rebuilds nothing and reloads
// nothing, so it is instant, echoes ring through it, and every change glides
// the way it does under a knob.
//
// Edits belong to the active scene. Leaving a scene stores it, and a scene
// never visited starts as a copy of the one it is entered from. Blocks added
// since a scene was stored keep their current settings there. The blocks
// themselves, their order and their models are common to all scenes.
//
// A scene also holds the macro knobs and the faceplate parameters a macro
// holds, so after a switch every knob agrees with what it controls (see
// plugin/docs/macros.md).

juce::ValueTree TONE3000Processor::captureScene() const {
  juce::ValueTree scene("Scene");
  for (const auto& l : lanes)
    for (const auto& live : l) {
      const ChainBlock* block = committedBlock(*live);
      if (block == nullptr || block->type == ChainBlockType::INSERT)
        continue;
      juce::ValueTree settings = serializeBlockSettings(*block);
      settings.removeProperty("toneJson", nullptr);  // common to all scenes
      scene.appendChild(settings, nullptr);
    }
  scene.appendChild(captureKnobs(), nullptr);
  return scene;
}

void TONE3000Processor::applyScene(const juce::ValueTree& scene) {
  for (const auto& settings : scene) {
    ChainBlock* block = findBlockById(settings.getProperty("id").toString().toStdString());
    if (block == nullptr || (audition && audition->blockId == block->id) ||
        block->type != chainBlockTypeFromString(settings.getProperty("type").toString()))
      continue;
    applyBlockControls(*block, settings);
    // Only a real change touches the filters: their history is mid-note.
    if (const auto eq = settings.getChildWithName("Eq"); !eq.isEquivalentTo(block->eq.toValueTree()))
      block->eq.restoreFromValueTree(eq, true);
  }
  recallKnobs(scene.getChildWithName("Knobs"));
  refreshIrTailLength();
}

bool TONE3000Processor::selectScene(int index) {
  if (index < 0 || index >= kNumScenes)
    return false;
  const ControlHold hold(*this);
  juce::ScopedLock lock(chainMutex);
  leaveVariation();
  if (index == activeScene && !morph)
    return true;
  pushChainHistory("scene");
  // A morph's blend belongs to no scene; the ones it runs between are stored.
  if (!morph)
    scenes[static_cast<size_t>(activeScene)] = captureScene();
  morph.reset();
  activeScene = index;
  if (const auto& scene = scenes[static_cast<size_t>(index)]; scene.isValid())
    applyScene(scene);
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::renameScene(int index, const juce::String& name) {
  if (index < 0 || index >= kNumScenes)
    return false;
  juce::ScopedLock lock(chainMutex);
  pushChainHistory();
  sceneNames[static_cast<size_t>(index)] = name.trim().substring(0, 24);
  bumpChainRevision();
  return true;
}

// Written only once scenes are in use, so a rig that never touches them
// stores what it always did. The active scene is the live blocks themselves,
// except during a morph.
juce::ValueTree TONE3000Processor::serializeScenes() const {
  juce::ValueTree tree("Scenes");
  for (int i = 0; i < kNumScenes; ++i) {
    const auto slot = static_cast<size_t>(i);
    const bool stored = (i != activeScene || morph) && scenes[slot].isValid();
    if (!stored && sceneNames[slot].isEmpty() && !sceneLineage[slot].isValid())
      continue;
    juce::ValueTree scene = stored ? scenes[slot].createCopy() : juce::ValueTree("Scene");
    scene.setProperty("index", i, nullptr);
    scene.setProperty("stored", stored, nullptr);
    scene.setProperty("name", sceneNames[slot], nullptr);
    if (sceneLineage[slot].isValid())
      scene.appendChild(sceneLineage[slot].createCopy(), nullptr);
    tree.appendChild(scene, nullptr);
  }
  if (tree.getNumChildren() == 0 && activeScene == 0)
    return {};
  tree.setProperty("active", activeScene, nullptr);
  if (morph) {
    tree.setProperty("morphFrom", morph->from, nullptr);
    tree.setProperty("morphTo", morph->to, nullptr);
    tree.setProperty("morphPosition", morphParam->getValue(), nullptr);
  }
  return tree;
}

void TONE3000Processor::restoreScenes(const juce::ValueTree& tree) {
  forgetAudition();
  scenes = {};
  sceneNames = {};
  sceneLineage = {};
  activeScene = juce::jlimit(0, kNumScenes - 1, static_cast<int>(tree.getProperty("active", 0)));
  for (const auto& scene : tree) {
    const int index = scene.getProperty("index", -1);
    if (index < 0 || index >= kNumScenes)
      continue;
    sceneNames[static_cast<size_t>(index)] = scene.getProperty("name").toString();
    auto settings = scene.createCopy();
    if (const auto lineage = settings.getChildWithName("Lineage"); lineage.isValid()) {
      settings.removeChild(lineage, nullptr);
      sceneLineage[static_cast<size_t>(index)] = lineage;
    }
    if (scene.getProperty("stored"))
      scenes[static_cast<size_t>(index)] = settings;
  }
  morph.reset();
  const int from = tree.getProperty("morphFrom", -1), to = tree.getProperty("morphTo", -1);
  const auto stored = [this](int i) {
    return i >= 0 && i < kNumScenes && scenes[static_cast<size_t>(i)].isValid();
  };
  if (from != to && stored(from) && stored(to)) {
    buildMorph(from, to);
    // The blocks are already where this put them.
    const float position = tree.getProperty("morphPosition", 0.0f);
    recalledKnobs.emplace_back(morphParam,
                               std::isfinite(position) ? juce::jlimit(0.0f, 1.0f, position) : 0.0f);
  }
}
