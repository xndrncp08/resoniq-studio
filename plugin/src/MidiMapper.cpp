#include "MidiMapper.h"

#include <algorithm>

namespace {

constexpr const char* kModeNames[] = {"absolute", "toggle", "momentary"};
constexpr int kFineOffset = 32;  // CC n's 14-bit partner, for n below it

}  // namespace

MidiMapper::MidiMapper(juce::AudioProcessorValueTreeState& params) : parameters(params) {}

MidiMapper::~MidiMapper() {
  cancelPendingUpdate();
}

MidiMapper::BlockPowerTarget MidiMapper::blockPowerTargetFor(const juce::String& targetId) {
  const bool right = targetId.startsWith("rightBlock");
  const int prefixLength = right ? 10 : 5;  // "rightBlock" / "block"
  if ((!right && !targetId.startsWith("block")) || !targetId.endsWith("Power"))
    return {};
  const auto middle = targetId.substring(prefixLength, targetId.length() - 5);
  if (middle.isEmpty() || !middle.containsOnly("0123456789"))
    return {};
  const int position = middle.getIntValue();  // 1-based in the id
  if (position < 1 || position > 64)
    return {};
  return {position - 1, right};
}

int MidiMapper::sceneTargetFor(const juce::String& targetId) {
  if (targetId.length() != 6 || !targetId.startsWith("scene"))
    return -1;
  const int index = static_cast<int>(targetId[5]) - '1';
  return index >= 0 && index < 4 ? index : -1;
}

int MidiMapper::studioTargetFor(const juce::String& targetId) {
  const auto* found = std::find_if(std::begin(kStudioTargets), std::end(kStudioTargets),
                                   [&](const char* id) { return targetId == id; });
  return found == std::end(kStudioTargets) ? -1 : static_cast<int>(found - std::begin(kStudioTargets));
}

//==============================================================================
// Audio thread

void MidiMapper::processMidi(const juce::MidiBuffer& midi) {
  if (midi.isEmpty())
    return;

  const int channel = channelFilter.load(std::memory_order_relaxed);

  const auto sourceOf = [](const auto& msg) {
    return msg.isProgramChange() ? Source::program : msg.isController() ? Source::cc : Source::note;
  };
  const auto numberOf = [](const auto& msg) {
    return msg.isProgramChange() ? msg.getProgramChangeNumber()
                                : msg.isController() ? msg.getControllerNumber() : msg.getNoteNumber();
  };
  if (learnArmed.load(std::memory_order_relaxed)) {
    // Learn mode: capture the first eligible event and drive nothing. The
    // control being wiggled may already be mapped elsewhere, and jerking that
    // target mid-learn would be hostile.
    for (const auto metadata : midi) {
      if (metadata.numBytes > 3) continue;
      const auto msg = metadata.getMessage();
      if (channel != 0 && msg.getChannel() != channel)
        continue;
      if (!msg.isController() && !msg.isNoteOn() && !msg.isProgramChange())
        continue;
      if (!learnArmed.exchange(false))
        break;  // another callback captured first
      const int number = numberOf(msg);
      // A 14-bit control sends its fine half right behind.
      bool fine = false;
      if (msg.isController() && number < kFineOffset)
        for (const auto other : midi)
          fine = fine || (other.numBytes <= 3 && other.getMessage().isControllerOfType(number + kFineOffset) &&
                          other.getMessage().getChannel() == msg.getChannel());
      capturedHighRes.store(fine);
      capturedSource.store(static_cast<int>(sourceOf(msg)));
      capturedNumber.store(number);
      triggerAsyncUpdate();
      break;
    }
    return;
  }

  const juce::SpinLock::ScopedTryLockType tryLock(mapLock);
  if (!tryLock.isLocked())
    return;  // rare contended edit: drop one buffer of MIDI, never block audio

  for (const auto metadata : midi) {
    if (metadata.numBytes > 3) continue;
    const auto msg = metadata.getMessage();
    if (channel != 0 && msg.getChannel() != channel)
      continue;

    if (!msg.isController() && !msg.isNoteOnOrOff() && !msg.isProgramChange())
      continue;
    const auto source = sourceOf(msg);
    const int number = numberOf(msg);
    bool matched = false;
    for (auto& mapping : mappings)
      if (mapping.source == source &&
          (mapping.number == number ||
           (mapping.highRes && mapping.number + kFineOffset == number))) {
        matched = true;
        applyEvent(mapping, msg);
      }
    if (!matched && msg.isProgramChange()) {
      pendingProgram.store(number);
      triggerAsyncUpdate();
    }
  }
}

void MidiMapper::applyEvent(Mapping& mapping, const juce::MidiMessage& msg) {
  const int value = msg.isController() ? msg.getControllerValue() : msg.isNoteOn() ? 127 : 0;

  if (mapping.mode == Mode::absolute) {
    float position = static_cast<float>(value) / 127.0f;
    if (mapping.highRes) {
      int& full = mapping.lastCcValue;
      if (msg.getControllerNumber() != mapping.number) {
        if (full < 0)
          return;  // half a value
        full = (full & ~127) | value;
      } else if (full < 0) {
        full = value * 129;  // the whole range in 7 bits, until the fine half is in
      } else {
        // The nearest the control can be, so the coarse half alone never
        // overshoots what the fine half behind it corrects.
        full = juce::jlimit(value << 7, (value << 7) | 127, full);
      }
      position = static_cast<float>(full) / 16383.0f;
    }
    mapping.param->setValueNotifyingHost(mapping.shaped(position));
    return;
  }

  if (msg.isController() && msg.getControllerNumber() != mapping.number)
    return;  // a switch has no fine half

  if (mapping.mode == Mode::momentary) {
    const bool held = value >= 64;
    const bool news = mapping.lastCcValue < 0 || (mapping.lastCcValue >= 64) != held;
    mapping.lastCcValue = value;
    if (!news)
      return;
    const bool on = held != mapping.invert;
    switch (mapping.kind) {
      case Kind::parameter:
        mapping.param->setValueNotifyingHost(on ? mapping.max : mapping.min);
        return;
      case Kind::blockPower: {
        const auto bit = juce::uint64(1) << mapping.blockIndex;
        auto& states = mapping.rightBlock ? heldRightBlocks : heldBlocks;
        if (on)
          states.fetch_or(bit);
        else
          states.fetch_and(~bit);
        (mapping.rightBlock ? movedRightBlocks : movedBlocks).fetch_or(bit);
        break;
      }
      case Kind::stereoMode: pendingStereoSet.store(on ? 1 : 0); break;
      // The screen is only ever toggled: once on the way down, once back.
      case Kind::tuner: pendingTunerToggles.fetch_add(1); break;
      default: return;  // triggers have no such mode
    }
    triggerAsyncUpdate();
    return;
  }

  if (mapping.mode == Mode::toggle) {
    // Note-ons always fire. For CCs, detect a *press*: any value ≥ 64, or a
    // value < 64 that doesn't follow a ≥ 64 one from this control. A
    // momentary switch (127 then 0) still fires once per stomp (the 0 is
    // its release), while footswitches programmed to send only low values (a
    // common programmable-pedal setup) fire on every message instead of
    // being silently dropped by a plain ≥ 64 gate.
    if (!msg.isController()) {
      if (!msg.isNoteOn() && !msg.isProgramChange())
        return;
    } else {
      const bool press = value >= 64 || mapping.lastCcValue < 64;
      mapping.lastCcValue = value;
      if (!press)
        return;
    }
    switch (mapping.kind) {
      case Kind::blockPower:
        // Block enable is a locked, undoable chain edit, so hop to the message
        // thread. XOR keeps rapid double-stomps parity-correct if they land
        // before the async update runs.
        (mapping.rightBlock ? pendingRightBlockToggles : pendingBlockToggles)
            .fetch_xor(juce::uint64(1) << mapping.blockIndex);
        triggerAsyncUpdate();
        return;
      case Kind::stereoMode:
        // Same deferral as block powers; a flip counter's parity is the XOR
        // equivalent for a single toggle.
        pendingStereoToggles.fetch_add(1);
        triggerAsyncUpdate();
        return;
      case Kind::tuner:
        pendingTunerToggles.fetch_add(1);
        triggerAsyncUpdate();
        return;
      case Kind::preset:
        pendingProgram.store(kDirect + 128 * static_cast<int>(mapping.source) + mapping.number);
        triggerAsyncUpdate();
        return;
      case Kind::presetStep:
        // Preset loads are heavyweight message-thread work; the signed sum
        // nets rapid prev/next stomps to the right landing spot.
        pendingPresetSteps.fetch_add(mapping.stepDelta);
        triggerAsyncUpdate();
        return;
      case Kind::scene:
        pendingScene.store(mapping.sceneIndex);
        triggerAsyncUpdate();
        return;
      case Kind::sceneStep:
        pendingSceneSteps.fetch_add(mapping.stepDelta);
        triggerAsyncUpdate();
        return;
      case Kind::tapTempo:
        // Timed here: the message thread's own delay would swing the beat.
        pendingTap.store(juce::Time::getMillisecondCounterHiRes());
        triggerAsyncUpdate();
        return;
      case Kind::studio:
        pendingStudio[static_cast<size_t>(mapping.studioIndex)].fetch_add(1);
        triggerAsyncUpdate();
        return;
      case Kind::parameter: {
        // To the end of the range it is further from.
        auto& param = *mapping.param;
        const float now = param.getValue();
        param.setValueNotifyingHost(
            std::abs(now - mapping.min) < std::abs(now - mapping.max) ? mapping.max : mapping.min);
        return;
      }
    }
  }
}

//==============================================================================
// Message thread

juce::var MidiMapper::getState() const {
  auto* obj = new juce::DynamicObject();
  juce::var state(obj);

  obj->setProperty("channel", channelFilter.load());
  obj->setProperty("learnTargetId", learnArmed.load() ? learnTargetId : juce::String());

  juce::Array<juce::var> list;
  {
    const juce::SpinLock::ScopedLockType lock(mapLock);
    for (const auto& mapping : mappings) {
      auto* m = new juce::DynamicObject();
      m->setProperty("targetId", mapping.targetId);
      m->setProperty("source", sourceToString(mapping.source));
      m->setProperty("number", mapping.number);
      m->setProperty("min", mapping.min);
      m->setProperty("max", mapping.max);
      m->setProperty("invert", mapping.invert);
      m->setProperty("curve", controlCurveName(mapping.curve));
      m->setProperty("mode", mapping.isTrigger()
                                 ? "trigger"
                                 : kModeNames[static_cast<int>(mapping.mode)]);
      m->setProperty("highRes", mapping.highRes);
      list.add(juce::var(m));
    }
  }
  obj->setProperty("mappings", list);
  return state;
}

void MidiMapper::setChannelFilter(int channel) {
  channelFilter.store(juce::jlimit(0, 16, channel));
  notifyChanged();
}

void MidiMapper::startLearn(const juce::String& targetId) {
  if (!isValidTarget(targetId))
    return;
  learnArmed.store(false);  // quiesce the audio thread while re-targeting
  capturedNumber.store(-1);
  learnTargetId = targetId;
  learnArmed.store(true);
  notifyChanged();
}

void MidiMapper::cancelLearn() {
  learnArmed.store(false);
  capturedNumber.store(-1);
  learnTargetId.clear();
  notifyChanged();
}

bool MidiMapper::removeMapping(const juce::String& targetId) {
  bool removed = false;
  {
    const juce::SpinLock::ScopedLockType lock(mapLock);
    const auto before = mappings.size();
    std::erase_if(mappings, [&](const Mapping& m) { return m.targetId == targetId; });
    removed = mappings.size() != before;
  }
  if (removed)
    notifyChanged();
  return removed;
}

bool MidiMapper::setCcMapping(const juce::String& targetId, int ccNumber) {
  if (!isValidTarget(targetId) || ccNumber < 0 || ccNumber > 127)
    return false;
  auto mapping = makeMapping(targetId, Source::cc, ccNumber);
  {
    const juce::SpinLock::ScopedLockType lock(mapLock);
    std::erase_if(mappings, [&](const Mapping& m) { return m.targetId == targetId; });
    mappings.push_back(std::move(mapping));
  }
  // Typing supersedes a listen on the same target, including a capture
  // already waiting for its async commit; a learn armed for another target
  // keeps listening.
  if (learnTargetId == targetId) {
    learnArmed.store(false);
    capturedNumber.store(-1);
    learnTargetId.clear();
  }
  notifyChanged();
  return true;
}

bool MidiMapper::setMappingOptions(const juce::String& targetId, const juce::var& options) {
  if (!options.isObject())
    return false;
  {
    const juce::SpinLock::ScopedLockType lock(mapLock);
    const auto it = std::find_if(mappings.begin(), mappings.end(),
                                 [&](const Mapping& m) { return m.targetId == targetId; });
    if (it == mappings.end() || !readOptions(*it, options))
      return false;
  }
  notifyChanged();
  return true;
}

MidiMapper::Mode MidiMapper::defaultMode(const Mapping& mapping) {
  const bool continuous = mapping.kind == Kind::parameter && !mapping.param->isBoolean();
  return continuous && mapping.source == Source::cc ? Mode::absolute : Mode::toggle;
}

template <typename Options>
bool MidiMapper::readOptions(Mapping& mapping, const Options& from) {
  Mapping out = mapping;
  out.min = static_cast<float>(from.getProperty("min", out.min));
  out.max = static_cast<float>(from.getProperty("max", out.max));
  out.invert = from.getProperty("invert", out.invert);
  out.curve =
      controlCurveFromName(from.getProperty("curve", controlCurveName(out.curve)).toString());
  out.highRes = from.getProperty("highRes", out.highRes);
  const auto name = from.getProperty("mode", kModeNames[static_cast<int>(out.mode)]).toString();
  const auto mode = std::find_if(std::begin(kModeNames), std::end(kModeNames),
                                 [&](const char* each) { return name == each; });
  if (!std::isfinite(out.min) || !std::isfinite(out.max) || mode == std::end(kModeNames))
    return false;
  out.min = juce::jlimit(0.0f, 1.0f, out.min);
  out.max = juce::jlimit(0.0f, 1.0f, out.max);
  out.mode = static_cast<Mode>(mode - std::begin(kModeNames));

  const auto usual = defaultMode(out);
  if ((out.mode == Mode::absolute && usual != Mode::absolute) ||
      (out.mode != usual && (out.isTrigger() || out.source == Source::program)) ||
      (out.highRes && (out.source != Source::cc || out.number >= kFineOffset ||
                       usual != Mode::absolute)))
    return false;
  if (out.mode != mapping.mode || out.highRes != mapping.highRes)
    out.lastCcValue = -1;  // it meant something else
  mapping = std::move(out);
  return true;
}

MidiMapper::Mapping MidiMapper::makeMapping(const juce::String& targetId, Source source,
                                            int number) const {
  const auto block = blockPowerTargetFor(targetId);
  const bool sceneStep = targetId == kSceneNextTarget || targetId == kScenePrevTarget;
  const int stepDelta = targetId == kPresetNextTarget || targetId == kSceneNextTarget   ? 1
                        : targetId == kPresetPrevTarget || targetId == kScenePrevTarget ? -1
                                                                                        : 0;
  const int scene = sceneTargetFor(targetId), studio = studioTargetFor(targetId);
  const Kind kind = targetId.startsWith("preset:") ? Kind::preset
                    : sceneStep                   ? Kind::sceneStep
                    : stepDelta != 0            ? Kind::presetStep
                    : targetId == kTapTarget    ? Kind::tapTempo
                    : scene >= 0                ? Kind::scene
                    : studio >= 0               ? Kind::studio
                    : targetId == kStereoTarget ? Kind::stereoMode
                    : targetId == kTunerTarget  ? Kind::tuner
                    : block.index >= 0          ? Kind::blockPower
                                                : Kind::parameter;
  auto* param = kind == Kind::parameter ? parameters.getParameter(targetId) : nullptr;
  jassert(kind != Kind::parameter || param != nullptr);  // callers validate the id first
  Mapping mapping{targetId, kind, param, block.index, block.right, stepDelta, scene, studio, source,
                  number};
  mapping.mode = defaultMode(mapping);
  return mapping;
}

void MidiMapper::notifyChanged() {
  mapDirty.store(true);
  triggerAsyncUpdate();
}

void MidiMapper::handleAsyncUpdate() {
  // 1. Commit a pending learn capture.
  const int number = capturedNumber.exchange(-1);
  if (number >= 0 && learnTargetId.isNotEmpty()) {
    const auto source = static_cast<Source>(capturedSource.load());
    if (isValidTarget(learnTargetId)) {
      auto mapping = makeMapping(learnTargetId, source, number);
      mapping.highRes = capturedHighRes.load() && mapping.mode == Mode::absolute;
      const juce::SpinLock::ScopedLockType lock(mapLock);
      std::erase_if(mappings, [&](const Mapping& m) { return m.targetId == learnTargetId; });
      mappings.push_back(std::move(mapping));
    }
    learnTargetId.clear();
    mapDirty.store(true);
  }

  // 2. Deliver deferred performance events (presets, block powers).
  const int program = pendingProgram.exchange(-1);
  if (program >= kDirect) {
    juce::String id;
    {
      const juce::SpinLock::ScopedLockType lock(mapLock);
      for (const auto& m : mappings)
        if (m.kind == Kind::preset && program == kDirect + 128 * static_cast<int>(m.source) + m.number)
          id = m.targetId.substring(7);
    }
    if (id.isNotEmpty() && onPresetSelect) onPresetSelect(id);
  } else if (program >= 0 && onProgramChange) {
    onProgramChange(program);
  }

  auto toggles = pendingBlockToggles.exchange(0);
  for (int index = 0; toggles != 0; ++index, toggles >>= 1)
    if ((toggles & 1) != 0 && onBlockPowerToggle)
      onBlockPowerToggle(index, false);

  auto rightToggles = pendingRightBlockToggles.exchange(0);
  for (int index = 0; rightToggles != 0; ++index, rightToggles >>= 1)
    if ((rightToggles & 1) != 0 && onBlockPowerToggle)
      onBlockPowerToggle(index, true);

  for (const bool right : {false, true}) {
    auto moved = (right ? movedRightBlocks : movedBlocks).exchange(0);
    const auto held = (right ? heldRightBlocks : heldBlocks).load();
    for (int index = 0; moved != 0; ++index, moved >>= 1)
      if ((moved & 1) != 0 && onBlockPowerSet)
        onBlockPowerSet(index, right, ((held >> index) & 1) != 0);
  }

  if (pendingStereoToggles.exchange(0) % 2 != 0 && onStereoToggle)
    onStereoToggle();

  if (const int stereo = pendingStereoSet.exchange(-1); stereo >= 0 && onStereoSet)
    onStereoSet(stereo == 1);

  if (pendingTunerToggles.exchange(0) % 2 != 0 && onTunerToggle)
    onTunerToggle();

  if (const int steps = pendingPresetSteps.exchange(0); steps != 0 && onPresetStep)
    onPresetStep(steps);

  if (const int scene = pendingScene.exchange(-1); scene >= 0 && onSceneSelect)
    onSceneSelect(scene);

  if (const int steps = pendingSceneSteps.exchange(0); steps != 0 && onSceneStep)
    onSceneStep(steps);

  if (const double tap = pendingTap.exchange(0.0); tap > 0.0 && onTap)
    onTap(tap);

  for (size_t i = 0; i < pendingStudio.size(); ++i)
    for (int presses = pendingStudio[i].exchange(0); presses > 0; --presses)
      if (onStudioControl)
        onStudioControl(kStudioTargets[i]);

  // 3. Tell the UI, but only when the map/learn state actually moved;
  //    performance events alone shouldn't cause settings re-pulls.
  if (mapDirty.exchange(false) && onChanged)
    onChanged();
}

//==============================================================================
// Plugin state

juce::ValueTree MidiMapper::toValueTree() const {
  juce::ValueTree tree("MidiMappings");
  tree.setProperty("channel", channelFilter.load(), nullptr);

  const juce::SpinLock::ScopedLockType lock(mapLock);
  for (const auto& mapping : mappings) {
    juce::ValueTree child("Mapping");
    child.setProperty("targetId", mapping.targetId, nullptr);
    child.setProperty("source", sourceToString(mapping.source), nullptr);
    child.setProperty("number", mapping.number, nullptr);
    // Options only where they aren't the default, so a plain map is stored
    // as it always was.
    if (mapping.min != 0.0f || mapping.max != 1.0f) {
      child.setProperty("min", mapping.min, nullptr);
      child.setProperty("max", mapping.max, nullptr);
    }
    if (mapping.invert)
      child.setProperty("invert", true, nullptr);
    if (mapping.curve != ControlCurve::Linear)
      child.setProperty("curve", controlCurveName(mapping.curve), nullptr);
    if (mapping.mode != defaultMode(mapping))
      child.setProperty("mode", kModeNames[static_cast<int>(mapping.mode)], nullptr);
    if (mapping.highRes)
      child.setProperty("highRes", true, nullptr);
    tree.appendChild(child, nullptr);
  }
  return tree;
}

void MidiMapper::restoreFromValueTree(const juce::ValueTree& tree) {
  std::vector<Mapping> restored;
  int channel = 0;

  if (tree.hasType("MidiMappings")) {
    channel = juce::jlimit(0, 16, static_cast<int>(tree.getProperty("channel", 0)));
    for (const auto& child : tree) {
      if (!child.hasType("Mapping"))
        continue;
      const auto targetId = child.getProperty("targetId").toString();
      const int number = child.getProperty("number", -1);
      if (number < 0 || number > 127 || !isValidTarget(targetId))
        continue;  // unknown/renamed target in an old project: drop it
      restored.push_back(makeMapping(targetId,
                                     sourceFromString(child.getProperty("source").toString()),
                                     number));
      readOptions(restored.back(), child);  // options that don't fit: the defaults
    }
  }

  channelFilter.store(channel);
  {
    const juce::SpinLock::ScopedLockType lock(mapLock);
    mappings = std::move(restored);
  }
  notifyChanged();
}
