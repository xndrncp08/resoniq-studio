// Effect groups: a run of neighbouring blocks saved under a name, to drop
// into any chain later. The files are kept by a PresetManager of their own
// and hold the blocks the way a preset does, model bytes included.
#include "Processor.h"

namespace {

juce::var groupVar(const PresetManager::Info& info) {
  juce::DynamicObject::Ptr group = new juce::DynamicObject();
  group->setProperty("id", info.id);
  group->setProperty("name", info.name);
  return juce::var(group.get());
}

}  // namespace

juce::var TONE3000Processor::getGroups() const {
  juce::Array<juce::var> groups;
  for (const auto& info : groupStore.list())
    groups.add(groupVar(info));
  return groups;
}

juce::var TONE3000Processor::saveGroup(const juce::String& rawName, const std::string& firstBlockId,
                                       const std::string& lastBlockId) {
  const juce::String name = rawName.trim();
  if (name.isEmpty())
    return {};

  juce::ValueTree blocks("Blocks");
  {
    juce::ScopedLock lock(chainMutex);
    for (const auto& l : lanes) {
      int first = -1, last = -1;
      for (int i = 0; i < static_cast<int>(l.size()); ++i) {
        const std::string& id = l[static_cast<size_t>(i)]->id;
        first = id == firstBlockId ? i : first;
        last = id == lastBlockId ? i : last;
      }
      if (first >= 0 && last >= 0)
        serializeChainToTree(l, blocks, true, std::min(first, last), std::max(first, last));
    }
  }
  // Empty slots are not part of a sound.
  for (int i = blocks.getNumChildren(); --i >= 0;)
    if (blocks.getChild(i).getProperty("type").toString() == "insert")
      blocks.removeChild(i, nullptr);
  if (blocks.getNumChildren() == 0)
    return {};

  juce::ValueTree file(PresetManager::kPresetTag);
  file.setProperty("schemaVersion", 1, nullptr);
  file.appendChild(blocks, nullptr);
  const PresetManager::Info info = groupStore.save(name, file);
  return info.id.isEmpty() ? juce::var() : groupVar(info);
}

bool TONE3000Processor::insertGroup(const juce::String& groupId, const juce::String& side,
                                    int index) {
  juce::ValueTree blocks = groupStore.load(groupId).getChildWithName("Blocks");
  if (blocks.getNumChildren() == 0)
    return false;
  for (auto block : blocks)
    block.setProperty("id", juce::Uuid().toString(), nullptr);

  // One edit, however many blocks (see pasteChainBlock).
  ChainEditFade editFade(*this);
  juce::ScopedLock lock(chainMutex);
  Lane* target = editableLane(side);
  if (target == nullptr)
    return false;

  Lane landing;
  BlockPool none;
  reconcileChainFromTree(blocks, landing, none);
  const auto isSlot = [](const std::unique_ptr<ChainBlock>& b) {
    return b->type == ChainBlockType::INSERT;
  };
  landing.erase(std::remove_if(landing.begin(), landing.end(), isSlot), landing.end());
  if (landing.empty())
    return false;  // nothing in it this build knows

  pushChainHistory();
  index = juce::jlimit(0, static_cast<int>(target->size()), index);
  for (auto& block : landing) {
    if (index < static_cast<int>(target->size()) && isSlot((*target)[static_cast<size_t>(index)]))
      (*target)[static_cast<size_t>(index)] = std::move(block);
    else
      target->insert(target->begin() + index, std::move(block));
    ++index;
  }
  alignLaneLengths();
  refreshIrTailLength();
  bumpChainRevision();
  return true;
}
