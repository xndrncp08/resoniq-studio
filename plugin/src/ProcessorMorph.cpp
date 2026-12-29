#include "Processor.h"

// #############################
// TONE MORPH
// #############################
//
// The rig at a point between two scenes. Each control travels in the domain
// it is heard in (ControlSpec::between), the audio thread moves the rig once
// per callback, and every control's own glide joins the steps. At 0 and 1
// the rig is exactly the scene.
//
// A block that is on in one scene only runs all the way across: the off end
// counts as no wet signal at unity, so it arrives as a mix glide. Switches
// that cannot be blended flip halfway, under the wet mute.
//
// While a morph is on, the live rig belongs to neither scene: both are kept
// as stored, and a hand edit holds until the position next moves. Leaving by
// stopMorph makes the sound an edit of the nearer scene; leaving by
// selecting a scene discards the blend.

namespace {

bool isOn(const ChainBlock& block, const juce::ValueTree& settings) {
  return block_controls::get(settings, block, {BlockControl::Kind::Enabled}) >= 0.5f;
}

}  // namespace

void TONE3000Processor::buildMorph(int from, int to) {
  Morph built;
  built.from = from;
  built.to = to;
  const auto& a = scenes[static_cast<size_t>(from)];
  const auto& b = scenes[static_cast<size_t>(to)];
  // Blocks only one scene knows are left alone, as when switching scenes.
  for (const auto& settings : a) {
    const juce::var id = settings.getProperty("id");
    const auto other = b.getChildWithProperty("id", id);
    const ChainBlock* block = findBlockById(id.toString().toStdString());
    const auto type = settings.getProperty("type").toString();
    if (id.isVoid() || block == nullptr || block->type != chainBlockTypeFromString(type) ||
        other.getProperty("type").toString() != type)
      continue;
    MorphBlock item{block->id, isOn(*block, settings), isOn(*block, other), {}};
    for (const auto control : block_controls::of(*block))
      item.settings.push_back({control, block_controls::spec(*block, control),
                               block_controls::get(settings, *block, control),
                               block_controls::get(other, *block, control)});
    built.blocks.push_back(std::move(item));
  }
  // The macro knobs travel along so they agree with what they hold, and so
  // do the faceplate parameters both scenes recall.
  const auto knobsA = a.getChildWithName("Knobs"), knobsB = b.getChildWithName("Knobs");
  for (int i = 0; i < knobsA.getNumProperties(); ++i) {
    const auto id = knobsA.getPropertyName(i);
    auto* param = recallableKnob(id.toString());
    if (param == nullptr || !knobsB.hasProperty(id))
      continue;
    const auto position = [&](const juce::ValueTree& knobs) {
      const auto value = static_cast<float>(static_cast<double>(knobs.getProperty(id)));
      return param->convertTo0to1(param->getNormalisableRange().getRange().clipValue(
          std::isfinite(value) ? value : 0.0f));
    };
    built.knobs.push_back(
        {param, {0.0f, 1.0f, false, param->isBoolean()}, position(knobsA), position(knobsB)});
  }
  morph = std::move(built);
}

bool TONE3000Processor::moveMorph(KnobMoves& knobs) {
  const float position = morphParam->getValue();
  if (!morph || position == morphApplied)
    return false;
  morphApplied = position;

  using Kind = BlockControl::Kind;
  const bool between = position > 0.0f && position < 1.0f;
  for (const auto& item : morph->blocks) {
    ChainBlock* block = findBlockById(item.id);
    if (block == nullptr || (audition && audition->blockId == item.id))
      continue;
    const bool fading = between && item.fromOn != item.toOn;
    for (const auto& s : item.settings) {
      float from = s.from, to = s.to;
      if (fading) {
        float& off = item.fromOn ? to : from;
        if (s.control.kind == Kind::Enabled)
          from = to = 1.0f;
        else if (s.control.kind == Kind::Mix)
          off = 0.0f;
        else if (s.control.kind == Kind::OutputGain)
          off = 0.5f;
      }
      moveControl(*block, s.control, s.spec.between(from, to, position));
    }
  }
  for (const auto& knob : morph->knobs) {
    // As the parameter will read back, so a macro knob that is only being
    // carried along is not taken for one that was turned.
    const float value = knob.param->convertTo0to1(
        knob.param->convertFrom0to1(knob.spec.between(knob.from, knob.to, position)));
    knobs.add(knob.param, value);
    for (size_t i = 0; i < macroParams.size(); ++i)
      if (macroParams[i] == knob.param)
        macroApplied[i] = value;
  }
  return true;
}

bool TONE3000Processor::startMorph(int from, int to) {
  if (from < 0 || from >= kNumScenes || to < 0 || to >= kNumScenes || from == to)
    return false;
  const ControlHold hold(*this);
  const juce::ScopedLock lock(chainMutex);
  leaveVariation();
  pushChainHistory("morph");
  // The live rig is the active scene, except when it is already a blend.
  if (!morph)
    scenes[static_cast<size_t>(activeScene)] = captureScene();
  for (const int end : {from, to})
    if (auto& scene = scenes[static_cast<size_t>(end)]; !scene.isValid())
      scene = scenes[static_cast<size_t>(activeScene)].createCopy();
  const bool alreadyThere = !morph && (activeScene == from || activeScene == to);
  const int end = !morph && activeScene == to ? to : from;
  if (!alreadyThere)
    applyScene(scenes[static_cast<size_t>(end)]);
  buildMorph(from, to);
  recalledKnobs.emplace_back(morphParam, end == to ? 1.0f : 0.0f);
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::stopMorph() {
  const juce::ScopedLock lock(chainMutex);
  if (!morph)
    return false;
  pushChainHistory();
  activeScene = morphApplied < 0.5f ? morph->from : morph->to;
  morph.reset();
  bumpChainRevision();
  return true;
}

juce::var TONE3000Processor::getMorphReport() const {
  juce::Array<juce::var> report;
  const auto add = [&report](const juce::String& blockId, const juce::String& target, float from,
                             float to, bool isSwitch) {
    juce::DynamicObject::Ptr item = new juce::DynamicObject();
    item->setProperty("blockId", blockId);
    item->setProperty("target", target);
    item->setProperty("from", from);
    item->setProperty("to", to);
    item->setProperty("motion", from == to ? "identical" : isSwitch ? "switches" : "morphs");
    report.add(juce::var(item.get()));
  };
  const juce::ScopedLock lock(chainMutex);
  if (!morph)
    return report;
  for (const auto& item : morph->blocks)
    if (const ChainBlock* block = findBlockById(item.id))
      for (const auto& s : item.settings)
        add(juce::String(item.id), block_controls::id(*block, s.control), s.from, s.to,
            // Power is heard as a mix glide.
            s.spec.isSwitch && s.control.kind != BlockControl::Kind::Enabled);
  for (const auto& knob : morph->knobs)
    add({}, knob.param->paramID, knob.param->convertFrom0to1(knob.from),
        knob.param->convertFrom0to1(knob.to), knob.spec.isSwitch);
  return report;
}
