#include "Processor.h"

// #############################
// MACROS AND THE LIVE CONTROLS
// #############################
//
// The rules are in plugin/docs/macros.md. In short: the last one to move
// wins. A macro moves what it holds only when its own knob moves, so a hand
// edit, a scene or an undo stays until then.

namespace {

constexpr float kKnobMoved = 1.0e-5f;  // the knobs' own grid is 1e-4

bool isMacroTarget(BlockControl control) {
  using Kind = BlockControl::Kind;
  switch (control.kind) {
    case Kind::Enabled:
    case Kind::InputGain:
    case Kind::OutputGain:
    case Kind::Mix:
    case Kind::EqFreq:
    case Kind::EqGain:
    case Kind::Fx: return true;
    default: return false;
  }
}

template <typename Smoother>
bool isSilent(const Smoother& gain) {
  return !gain.isSmoothing() && gain.getCurrentValue() <= 0.001f;
}

}  // namespace

// #############################
// THE LIVE CONTROLS
// #############################

void TONE3000Processor::applyLiveControls() {
  KnobMoves knobs;
  {
    const juce::ScopedTryLock lock(chainMutex);
    if (!lock.isLocked() || controlHolds > 0)
      return;
    bool moved = moveMacros(knobs);
    moved = moveMorph(knobs) || moved;
    moved = flipPendingSwitches(isAudioActive()) || moved;
    if (moved) {
      refreshIrTailLength();  // a pedal's tail follows its knobs
      deferredRevisionBump();
    }
  }
  // A host may answer these, so not under the lock.
  for (int i = 0; i < knobs.count; ++i) {
    const auto& [param, value] = knobs.moves[static_cast<size_t>(i)];
    if (param->getValue() != value)
      param->setValueNotifyingHost(value);
  }
}

bool TONE3000Processor::moveMacros(KnobMoves& knobs) {
  bool moved = false;
  for (size_t i = 0; i < macros.size(); ++i) {
    const float position = macroParams[i]->getValue();
    if (std::abs(position - macroApplied[i]) < kKnobMoved)
      continue;
    macroApplied[i] = position;
    for (const auto& a : macros[i].assignments) {
      const float value = curveValue(a.curve, position, a.min, a.max);
      if (a.param != nullptr)
        knobs.add(a.param, a.param->convertTo0to1(value));
      else if (ChainBlock* block = findBlockById(a.blockId))
        moveControl(*block, a.control, value);
      moved = true;
    }
  }
  return moved;
}

void TONE3000Processor::moveControl(ChainBlock& block, BlockControl control,
                                    float value) noexcept {
  // Power has a fade of its own (ChainBlock::wetFadeGain).
  if (!block_controls::spec(block, control).isSwitch ||
      control.kind == BlockControl::Kind::Enabled) {
    block_controls::set(block, control, value);
    return;
  }
  if (control.kind != BlockControl::Kind::EqType)
    value = value >= 0.5f ? 1.0f : 0.0f;

  int& count = block.numPendingSwitches;
  int slot = 0;
  while (slot < count && block.pendingSwitches[static_cast<size_t>(slot)].first != control)
    ++slot;
  if (slot == count) {
    if (value == block_controls::get(block, control) ||
        count == static_cast<int>(block.pendingSwitches.size()))
      return;
    ++count;
  }
  block.pendingSwitches[static_cast<size_t>(slot)] = {control, value};
}

bool TONE3000Processor::flipPendingSwitches(bool audioRunning) noexcept {
  bool flipped = false;
  for (const ChainSide side : kChainSides) {
    const bool heard = audioRunning && laneLive(side);
    for (auto& block : lane(side)) {
      if (block->numPendingSwitches == 0 ||
          (heard && block->loaded && !isSilent(block->swapWetMuteGain) &&
           !isSilent(block->wetFadeGain)))
        continue;
      for (int i = 0; i < block->numPendingSwitches; ++i) {
        const auto& [control, value] = block->pendingSwitches[static_cast<size_t>(i)];
        block_controls::set(*block, control, value);
      }
      block->numPendingSwitches = 0;
      flipped = true;
    }
  }
  return flipped;
}

TONE3000Processor::ControlHold::ControlHold(TONE3000Processor& proc) : p(proc) {
  const juce::ScopedLock lock(p.chainMutex);
  ++p.controlHolds;
}

TONE3000Processor::ControlHold::~ControlHold() {
  std::vector<KnobMove> knobs;
  {
    const juce::ScopedLock lock(p.chainMutex);
    knobs.swap(p.recalledKnobs);
  }
  for (const auto& [param, value] : knobs)
    if (param->getValue() != value)
      param->setValueNotifyingHost(value);

  const juce::ScopedLock lock(p.chainMutex);
  for (size_t i = 0; i < p.macros.size(); ++i)
    p.macroApplied[i] = p.macroParams[i]->getValue();
  p.morphApplied = p.morphParam->getValue();
  --p.controlHolds;
}

void TONE3000Processor::KnobListener::parameterValueChanged(int, float) {
  if (!p.isAudioActive())
    p.applyLiveControls();
}

void TONE3000Processor::KnobListener::parameterGestureChanged(int parameterIndex, bool starting) {
  const juce::ScopedLock lock(p.chainMutex);
  auto* param = p.AudioProcessor::getParameters()[parameterIndex];
  if (p.controlHolds > 0 || param == nullptr || (param == p.morphParam && !p.morph))
    return;
  const juce::String key = "knob:" + juce::String(parameterIndex);
  if (starting) {
    gestures[parameterIndex] = {param->getValue(), p.chainHistory.shouldCoalesce(key)
                                                       ? juce::ValueTree()
                                                       : p.captureChainSnapshot()};
    return;
  }
  const auto gesture = gestures.find(parameterIndex);
  if (gesture == gestures.end())
    return;
  // A knob that was only touched leaves no step behind.
  if (gesture->second.before.isValid() && param->getValue() != gesture->second.start) {
    p.chainHistory.push(gesture->second.before, key);
    p.bumpChainRevision();
  }
  gestures.erase(gesture);
}

// #############################
// ASSIGNMENTS
// #############################

bool TONE3000Processor::isLive(const MacroAssignment& assignment) const {
  return assignment.param != nullptr || findBlockById(assignment.blockId) != nullptr;
}

bool TONE3000Processor::macrosInUse() const {
  for (size_t i = 0; i < macros.size(); ++i)
    if (macros[i].name.isNotEmpty() || macroParams[i]->getValue() > 0.0f ||
        std::any_of(macros[i].assignments.begin(), macros[i].assignments.end(),
                    [this](const auto& a) { return isLive(a); }))
      return true;
  return false;
}

juce::RangedAudioParameter* TONE3000Processor::macroTargetParameter(
    const juce::String& paramId) const {
  // The faceplate a preset carries, less what isn't a sound (the pan link),
  // what rebuilds or re-times the engine, and the live controls themselves.
  auto* param = parameters.getParameter(paramId);
  const auto& ids = presetParameterIds();
  const bool allowed = param != nullptr && param->isAutomatable() && paramId != "chainPanLinked" &&
                       param != morphParam &&
                       std::find(macroParams.begin(), macroParams.end(), param) ==
                           macroParams.end() &&
                       std::find(ids.begin(), ids.end(), paramId) != ids.end();
  return allowed ? param : nullptr;
}

std::optional<MacroAssignment> TONE3000Processor::makeMacroAssignment(
    const std::string& blockId, const juce::String& target, double min, double max,
    ControlCurve curve) const {
  if (!std::isfinite(min) || !std::isfinite(max))
    return std::nullopt;
  MacroAssignment out{blockId, target};
  out.curve = curve;
  juce::Range<float> range;
  if (blockId.empty()) {
    out.param = macroTargetParameter(target);
    if (out.param == nullptr)
      return std::nullopt;
    range = out.param->getNormalisableRange().getRange();
  } else {
    const ChainBlock* block = findBlockById(blockId);
    const auto control = block != nullptr ? block_controls::fromId(*block, target) : std::nullopt;
    if (!control || !isMacroTarget(*control))
      return std::nullopt;
    out.control = *control;
    const auto spec = block_controls::spec(*block, *control);
    range = {spec.min, spec.max};
  }
  out.min = range.clipValue(static_cast<float>(min));
  out.max = range.clipValue(static_cast<float>(max));
  return out;
}

bool TONE3000Processor::renameMacro(int index, const juce::String& name) {
  if (index < 0 || index >= kNumMacros)
    return false;
  const juce::ScopedLock lock(chainMutex);
  pushChainHistory();
  macros[static_cast<size_t>(index)].name = name.trim().substring(0, 24);
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::setMacroAssignment(int index, const std::string& blockId,
                                           const juce::String& target, double min, double max,
                                           const juce::String& curve) {
  if (index < 0 || index >= kNumMacros)
    return false;
  const juce::ScopedLock lock(chainMutex);
  const auto assignment =
      makeMacroAssignment(blockId, target, min, max, controlCurveFromName(curve));
  if (!assignment)
    return false;

  auto& held = macros[static_cast<size_t>(index)].assignments;
  const auto same = [&](const MacroAssignment& a) {
    return a.blockId == blockId && a.target == target;
  };
  auto it = std::find_if(held.begin(), held.end(), same);
  if (it == held.end() &&
      std::count_if(held.begin(), held.end(), [this](const auto& a) { return isLive(a); }) >=
          kMaxMacroAssignments)
    return false;

  // Setting a range is a drag, like a knob.
  pushChainHistory("macro:" + juce::String(index) + ":" + juce::String(blockId) + ":" + target);
  if (it != held.end()) {
    *it = *assignment;
  } else {
    std::erase_if(held, [this](const auto& a) { return !isLive(a); });
    held.push_back(*assignment);
  }
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::removeMacroAssignment(int index, const std::string& blockId,
                                              const juce::String& target) {
  if (index < 0 || index >= kNumMacros)
    return false;
  const juce::ScopedLock lock(chainMutex);
  auto& held = macros[static_cast<size_t>(index)].assignments;
  const auto it = std::find_if(held.begin(), held.end(), [&](const MacroAssignment& a) {
    return a.blockId == blockId && a.target == target;
  });
  if (it == held.end())
    return false;
  pushChainHistory();
  held.erase(it);
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::clearMacro(int index) {
  if (index < 0 || index >= kNumMacros)
    return false;
  const juce::ScopedLock lock(chainMutex);
  pushChainHistory();
  macros[static_cast<size_t>(index)] = {};
  bumpChainRevision();
  return true;
}

void TONE3000Processor::copyMacroAssignments(const std::string& fromBlockId,
                                             const std::string& toBlockId) {
  for (auto& macro : macros) {
    std::erase_if(macro.assignments, [this](const auto& a) { return !isLive(a); });
    std::vector<MacroAssignment> copies;
    for (const auto& a : macro.assignments)
      if (a.blockId == fromBlockId &&
          macro.assignments.size() + copies.size() < static_cast<size_t>(kMaxMacroAssignments)) {
        copies.push_back(a);
        copies.back().blockId = toBlockId;
      }
    macro.assignments.insert(macro.assignments.end(), copies.begin(), copies.end());
  }
}

juce::var TONE3000Processor::getMacroTargets() const {
  juce::Array<juce::var> targets;
  const auto add = [&targets](const juce::String& blockId, const juce::String& target,
                              const ControlSpec& spec, float value) {
    juce::DynamicObject::Ptr item = new juce::DynamicObject();
    item->setProperty("blockId", blockId);
    item->setProperty("target", target);
    item->setProperty("min", spec.min);
    item->setProperty("max", spec.max);
    item->setProperty("value", value);
    item->setProperty("isSwitch", spec.isSwitch);
    item->setProperty("isLog", spec.isLog);
    targets.add(juce::var(item.get()));
  };
  {
    const juce::ScopedLock lock(chainMutex);
    for (const auto& l : lanes)
      for (const auto& block : l)
        for (const auto control : block_controls::of(*block))
          if (isMacroTarget(control))
            add(juce::String(block->id), block_controls::id(*block, control),
                block_controls::spec(*block, control), block_controls::get(*block, control));
  }
  for (const auto& id : presetParameterIds())
    if (auto* param = macroTargetParameter(id)) {
      const auto range = param->getNormalisableRange().getRange();
      add({}, id, {range.getStart(), range.getEnd(), false, param->isBoolean()},
          param->convertFrom0to1(param->getValue()));
    }
  return targets;
}

// #############################
// SAVING
// #############################

// Written only once macros are in use, like the scenes.
juce::ValueTree TONE3000Processor::serializeMacros() const {
  if (!macrosInUse())
    return {};
  juce::ValueTree tree("Macros");
  for (size_t i = 0; i < macros.size(); ++i) {
    juce::ValueTree macro("Macro");
    macro.setProperty("index", static_cast<int>(i), nullptr);
    macro.setProperty("name", macros[i].name, nullptr);
    for (const auto& a : macros[i].assignments) {
      if (!isLive(a))
        continue;
      juce::ValueTree child("Assignment");
      child.setProperty("block", juce::String(a.blockId), nullptr);
      child.setProperty("target", a.target, nullptr);
      child.setProperty("min", a.min, nullptr);
      child.setProperty("max", a.max, nullptr);
      child.setProperty("curve", controlCurveName(a.curve), nullptr);
      macro.appendChild(child, nullptr);
    }
    if (macro.getNumChildren() > 0 || macros[i].name.isNotEmpty())
      tree.appendChild(macro, nullptr);
  }
  tree.appendChild(auditioning < 0 ? captureKnobs()
                                   : variationOriginal.getChildWithName("Knobs").createCopy(),
                   nullptr);
  return tree;
}

void TONE3000Processor::restoreMacros(const juce::ValueTree& tree) {
  macros = {};
  for (const auto& child : tree) {
    const int index = child.getProperty("index", -1);
    if (!child.hasType("Macro") || index < 0 || index >= kNumMacros)
      continue;
    auto& macro = macros[static_cast<size_t>(index)];
    macro.name = child.getProperty("name").toString();
    for (const auto& stored : child) {
      const auto assignment = makeMacroAssignment(
          stored.getProperty("block").toString().toStdString(),
          stored.getProperty("target").toString(), stored.getProperty("min"),
          stored.getProperty("max"), controlCurveFromName(stored.getProperty("curve").toString()));
      if (assignment && macro.assignments.size() < static_cast<size_t>(kMaxMacroAssignments))
        macro.assignments.push_back(*assignment);
    }
  }
  const auto knobs = tree.getChildWithName("Knobs");
  for (auto* param : macroParams)
    if (!knobs.hasProperty(param->paramID))
      recalledKnobs.emplace_back(param, param->getDefaultValue());
  recallKnobs(knobs);
}

juce::RangedAudioParameter* TONE3000Processor::recallableKnob(const juce::String& paramId) const {
  auto* param = parameters.getParameter(paramId);
  if (param == nullptr ||
      std::find(macroParams.begin(), macroParams.end(), param) != macroParams.end())
    return param;
  for (const auto& macro : macros)
    for (const auto& a : macro.assignments)
      if (a.param == param)
        return param;
  return nullptr;
}

juce::ValueTree TONE3000Processor::captureKnobs() const {
  juce::ValueTree knobs("Knobs");
  const auto store = [&knobs](juce::RangedAudioParameter* param) {
    knobs.setProperty(param->paramID, param->convertFrom0to1(param->getValue()), nullptr);
  };
  for (auto* param : macroParams)
    store(param);
  for (const auto& macro : macros)
    for (const auto& a : macro.assignments)
      if (a.param != nullptr)
        store(a.param);
  return knobs;
}

void TONE3000Processor::recallKnobs(const juce::ValueTree& knobs) {
  for (int i = 0; i < knobs.getNumProperties(); ++i) {
    const auto id = knobs.getPropertyName(i);
    auto* param = recallableKnob(id.toString());
    const auto value = static_cast<float>(static_cast<double>(knobs.getProperty(id)));
    if (param != nullptr && std::isfinite(value))
      recalledKnobs.emplace_back(
          param,
          param->convertTo0to1(param->getNormalisableRange().getRange().clipValue(value)));
  }
}
