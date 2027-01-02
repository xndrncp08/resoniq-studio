// Cabinet microphones: up to four on an IR block, blended into the one kernel
// it convolves (CabBlend.h). The first is the block's own tone and loads,
// switches and persists the way tones do; the others each bring a tone along.
//
// A change that sounds moves CabRig::revision. The kernel is rebuilt by the
// ordinary model load of the block (cache first, off the audio thread, swapped
// in under its fade), which reads the microphones as it starts. Whatever
// changed meanwhile shows as a revision the loaded engine is behind, and
// another rebuild follows.
#include "Processor.h"

namespace {

// Lets a drag settle into a few rebuilds a second instead of one per event.
constexpr int kRebuildDebounceMs = 80;

bool isCabinet(const ChainBlock* block) {
  return block != nullptr && block->type == ChainBlockType::IR;
}

juce::var micResult(const char* property, const juce::var& value) {
  juce::DynamicObject::Ptr result = new juce::DynamicObject();
  result->setProperty(property, value);
  return juce::var(result.get());
}

}  // namespace

// #############################
// EDITS
// #############################

juce::var TONE3000Processor::loadCabMic(const std::string& blockId, int slot,
                                        const juce::String& toneJson) {
  CabMic tone;
  if (!setMicTone(tone, toneJson))
    return micResult("error", "Only an impulse response fits a microphone");

  juce::ScopedLock lock(chainMutex);
  ChainBlock* block = findBlockById(blockId);
  if (!isCabinet(block))
    return micResult("error", "The cabinet is gone");
  auto& mics = block->cab.mics;
  if (slot < 0)
    slot = static_cast<int>(mics.size());
  if (slot >= cab_blend::kMaxMics || slot > static_cast<int>(mics.size()))
    return micResult("error", "A cabinet holds four microphones");
  if (slot == 0)
    return swapTone(blockId, toneJson) ? micResult("slot", 0)
                                       : micResult("error", "Couldn't load the file");

  pushChainHistory();
  if (slot == static_cast<int>(mics.size()))
    mics.emplace_back();
  CabMic& mic = mics[static_cast<size_t>(slot)];
  // A new file on the same stand: the settings stay.
  tone.mic = mic.mic;
  tone.name = mic.name;
  tone.position = mic.position;
  mic = std::move(tone);
  cabChanged(*block);
  bumpChainRevision();
  return micResult("slot", slot);
}

juce::var TONE3000Processor::loadCabMicFile(const std::string& blockId, int slot,
                                            const juce::File& irFile) {
  juce::String error;
  const juce::String toneJson = localIrTone(irFile, error);
  return error.isNotEmpty() ? micResult("error", error) : loadCabMic(blockId, slot, toneJson);
}

bool TONE3000Processor::removeCabMic(const std::string& blockId, int slot) {
  juce::ScopedLock lock(chainMutex);
  ChainBlock* block = findBlockById(blockId);
  if (!isCabinet(block))
    return false;
  auto& mics = block->cab.mics;
  if (slot < 0 || slot >= static_cast<int>(mics.size()) || mics.size() < 2)
    return false;

  pushChainHistory();
  mics.erase(mics.begin() + slot);
  if (slot > 0) {
    cabChanged(*block);
  } else {
    // The next microphone becomes the block's own tone.
    CabMic& first = mics.front();
    setToneOnBlock(*block, first.toneId, first.toneJson, juce::JSON::parse(first.toneJson));
    block->activeModelId = first.modelId;
    if (const auto ir = block->cab.irs.find(first.url); ir != block->cab.irs.end())
      block->modelCache[first.modelId] = *ir->second;
    CabMic own;
    own.mic = first.mic;
    own.name = first.name;
    own.position = first.position;
    first = std::move(own);
    ++block->cab.revision;
    block->loadFailed = false;
    block->modelLoading = true;
    queueActiveModelLoad(*block);
  }
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::setCabMicParam(const std::string& blockId, int slot,
                                       const juce::String& param, const juce::var& value) {
  juce::ScopedLock lock(chainMutex);
  ChainBlock* block = findBlockById(blockId);
  if (!isCabinet(block) || slot < 0 || slot >= static_cast<int>(block->cab.mics.size()))
    return false;

  CabMic next = block->cab.mics[static_cast<size_t>(slot)];
  const bool isText = param == "name" || param == "position";
  if (isText)
    (param == "name" ? next.name : next.position) = value.toString().trim().substring(0, 48);
  else if (!next.mic.set(param, value))
    return false;

  const bool isSwitch = param == "invert" || param == "on" || param == "solo";
  pushChainHistory(isSwitch ? juce::String()
                            : "mic:" + juce::String(blockId) + ":" + juce::String(slot) + param);
  CabMic& mic = block->cab.mics[static_cast<size_t>(slot)];
  const bool sounds = next.mic != mic.mic;
  mic = std::move(next);
  if (sounds)
    cabChanged(*block);
  if (isSwitch)
    bumpChainRevision();
  else
    deferredRevisionBump();
  return true;
}

bool TONE3000Processor::setCabMicTimings(const std::string& blockId,
                                         const std::vector<CabMicTiming>& timings) {
  juce::ScopedLock lock(chainMutex);
  ChainBlock* block = findBlockById(blockId);
  if (!isCabinet(block) || timings.size() != block->cab.mics.size())
    return false;
  auto next = block->cab.mics;
  for (size_t i = 0; i < timings.size(); ++i)
    if (!next[i].mic.set("delay", timings[i].delayMs) || !next[i].mic.set("invert", timings[i].invert))
      return false;
  pushChainHistory();
  block->cab.mics = std::move(next);
  cabChanged(*block);
  bumpChainRevision();
  return true;
}

std::vector<juce::AudioBuffer<float>> TONE3000Processor::getCabMicIrs(
    const std::string& blockId) const {
  CabRig cab;
  std::vector<uint8_t> own;
  {
    juce::ScopedLock lock(chainMutex);
    const ChainBlock* block = nullptr;
    for (const auto& l : lanes)
      for (const auto& b : l)
        if (b->id == blockId)
          block = b.get();
    if (!isCabinet(block))
      return {};
    cab = block->cab;
    if (const auto it = block->modelCache.find(block->activeModelId); it != block->modelCache.end())
      own = it->second;
  }
  return cab_blend::align(cab.decode(own));
}

// #############################
// REBUILD
// #############################

void TONE3000Processor::cabChanged(ChainBlock& block) {
  ++block.cab.revision;
  queueCabRebuild(block);
}

void TONE3000Processor::queueCabRebuild(ChainBlock& block) {
  if (block.cabRebuildQueued)
    return;
  block.cabRebuildQueued = true;
  loadingThreadPool.addJob(std::function<void()>([this, blockId = block.id] {
    juce::Thread::sleep(kRebuildDebounceMs);
    juce::ScopedLock lock(chainMutex);
    ChainBlock* live = findBlockById(blockId);
    if (live == nullptr)
      return;
    live->cabRebuildQueued = false;
    // A load under way brings the change in itself, or finds itself behind.
    if (isCabinet(live) && live->loaded && !live->modelLoading)
      queueActiveModelLoad(*live);
  }));
}

void TONE3000Processor::resolveCabIrs(const std::string& blockId, CabRig& cab) {
  for (size_t i = 1; i < cab.mics.size(); ++i) {
    const CabMic& mic = cab.mics[i];
    if (const auto it = cab.irs.find(mic.url); it != cab.irs.end()) {
      refreshLocalStashCopy(mic.url, *it->second);
      continue;
    }
    if (mic.fetching || mic.failed)
      continue;
    if (juce::URL(mic.url).isLocalFile()) {
      if (const auto ir = storeCabIr(blockId, mic.url, fetchModelFromUrl(mic.url)))
        cab.irs[mic.url] = ir;
      continue;
    }
    // From the network: the cabinet plays without it until it arrives.
    {
      juce::ScopedLock lock(chainMutex);
      if (ChainBlock* block = findBlockById(blockId))
        for (auto& live : block->cab.mics)
          if (live.url == mic.url)
            live.fetching = true;
    }
    loadingThreadPool.addJob(std::function<void()>([this, blockId, url = mic.url] {
      if (storeCabIr(blockId, url, fetchModelFromUrl(url)) == nullptr)
        return;
      juce::ScopedLock lock(chainMutex);
      if (ChainBlock* block = findBlockById(blockId))
        cabChanged(*block);
    }));
  }
}

CabIrBytes TONE3000Processor::storeCabIr(const std::string& blockId, const juce::String& url,
                                         std::vector<uint8_t> bytes) {
  CabIrBytes ir;
  if (cab_blend::decode(bytes))
    ir = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
  else
    juce::Logger::writeToLog("[Cabinet] No impulse response at " + url);

  juce::ScopedLock lock(chainMutex);
  if (ChainBlock* block = findBlockById(blockId)) {
    if (ir != nullptr)
      block->cab.irs[url] = ir;
    for (auto& mic : block->cab.mics)
      if (mic.url == url) {
        mic.fetching = false;
        mic.failed = ir == nullptr;
      }
    bumpChainRevision();
  }
  return ir;
}

// #############################
// STATE
// #############################

juce::ValueTree TONE3000Processor::cabToTree(const CabRig& cab) {
  juce::ValueTree tree("Mics");
  for (const auto& mic : cab.mics) {
    juce::ValueTree micTree("Mic");
    juce::DynamicObject::Ptr controls = new juce::DynamicObject();
    mic.mic.write(*controls);
    for (const auto& control : controls->getProperties())
      micTree.setProperty(control.name, control.value, nullptr);
    micTree.setProperty("name", mic.name, nullptr);
    micTree.setProperty("position", mic.position, nullptr);
    if (mic.toneJson.isNotEmpty())
      micTree.setProperty("toneJson", mic.toneJson, nullptr);
    tree.appendChild(micTree, nullptr);
  }
  return tree;
}

void TONE3000Processor::embedCabIrs(const CabRig& cab, juce::ValueTree tree) {
  for (int i = 1; i < tree.getNumChildren(); ++i)
    if (const auto ir = cab.irs.find(cab.mics[static_cast<size_t>(i)].url); ir != cab.irs.end())
      tree.getChild(i).setProperty(
          "data", juce::var(juce::MemoryBlock(ir->second->data(), ir->second->size())), nullptr);
}

CabRig TONE3000Processor::cabFromTree(const juce::ValueTree& tree) {
  CabRig cab;
  for (int i = 0; i < std::min(tree.getNumChildren(), cab_blend::kMaxMics); ++i) {
    const juce::ValueTree micTree = tree.getChild(i);
    CabMic mic;
    if (i > 0 && !setMicTone(mic, micTree.getProperty("toneJson").toString())) {
      juce::Logger::writeToLog("[Restore] A cabinet microphone without a file left out");
      continue;
    }
    for (const char* control : cab_blend::kMicControls)
      if (micTree.hasProperty(control))
        mic.mic.set(control, micTree.getProperty(control));
    mic.name = micTree.getProperty("name").toString();
    mic.position = micTree.getProperty("position").toString();
    if (const auto* data = micTree.getProperty("data").getBinaryData(); data != nullptr && i > 0) {
      const auto* bytes = static_cast<const uint8_t*>(data->getData());
      cab.irs[mic.url] =
          std::make_shared<const std::vector<uint8_t>>(bytes, bytes + data->getSize());
    }
    if (i == 0)
      cab.mics.front() = std::move(mic);
    else
      cab.mics.push_back(std::move(mic));
  }
  return cab;
}

juce::var TONE3000Processor::cabToVar(const CabRig& cab, const juce::var& ownTone, bool ownLoaded,
                                      bool ownLoading, bool ownFailed) {
  juce::Array<juce::var> mics;
  for (size_t i = 0; i < cab.mics.size(); ++i) {
    const CabMic& mic = cab.mics[i];
    const bool own = i == 0, here = cab.irs.count(mic.url) != 0;
    juce::DynamicObject::Ptr item = new juce::DynamicObject();
    item->setProperty("tone", own ? ownTone : mic.toneSummary);
    item->setProperty("loaded", own ? ownLoaded : here);
    item->setProperty("loading", own ? ownLoading : !here && !mic.failed);
    item->setProperty("failed", own ? ownFailed : mic.failed);
    item->setProperty("name", mic.name);
    item->setProperty("position", mic.position);
    mic.mic.write(*item);
    mics.add(juce::var(item.get()));
  }
  return mics;
}
