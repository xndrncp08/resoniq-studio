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

juce::ValueTree TONE3000Processor::captureScene() const {
  juce::ValueTree scene("Scene");
  for (const auto& l : lanes)
    for (const auto& live : l) {
      const ChainBlock* block = committedBlock(*live);
      if (block == nullptr || block->type == ChainBlockType::INSERT)
        continue;
      juce::ValueTree settings = serializeBlockSettings(*block);
      settings.removeProperty("toneJson", nullptr);  // common to all scenes
      settings.removeChild(settings.getChildWithName("Mics"), nullptr);  // likewise
      scene.appendChild(settings, nullptr);
    }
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
  refreshIrTailLength();
}

bool TONE3000Processor::selectScene(int index) {
  if (index < 0 || index >= kNumScenes)
    return false;
  juce::ScopedLock lock(chainMutex);
  if (index == activeScene)
    return true;
  pushChainHistory("scene");
  scenes[static_cast<size_t>(activeScene)] = captureScene();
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
// stores what it always did. The active scene is the live blocks themselves.
juce::ValueTree TONE3000Processor::serializeScenes() const {
  juce::ValueTree tree("Scenes");
  for (int i = 0; i < kNumScenes; ++i) {
    const auto slot = static_cast<size_t>(i);
    const bool stored = i != activeScene && scenes[slot].isValid();
    if (!stored && sceneNames[slot].isEmpty())
      continue;
    juce::ValueTree scene = stored ? scenes[slot].createCopy() : juce::ValueTree("Scene");
    scene.setProperty("index", i, nullptr);
    scene.setProperty("stored", stored, nullptr);
    scene.setProperty("name", sceneNames[slot], nullptr);
    tree.appendChild(scene, nullptr);
  }
  if (tree.getNumChildren() == 0 && activeScene == 0)
    return {};
  tree.setProperty("active", activeScene, nullptr);
  return tree;
}

void TONE3000Processor::restoreScenes(const juce::ValueTree& tree) {
  scenes = {};
  sceneNames = {};
  activeScene = juce::jlimit(0, kNumScenes - 1, static_cast<int>(tree.getProperty("active", 0)));
  for (const auto& scene : tree) {
    const int index = scene.getProperty("index", -1);
    if (index < 0 || index >= kNumScenes)
      continue;
    sceneNames[static_cast<size_t>(index)] = scene.getProperty("name").toString();
    if (scene.getProperty("stored"))
      scenes[static_cast<size_t>(index)] = scene.createCopy();
  }
}
