#include "RigArchive.h"

#include "AppData.h"

namespace t3k::rig_archive {

namespace {
const juce::Identifier kNode("node"), kParts("parts"), kFile("file");
}

juce::File defaultStore() { return appdata::root().getChildFile("RigFiles"); }

juce::var fromTree(const juce::ValueTree& tree, const juce::File& store, juce::String& error) {
  auto node = std::make_unique<juce::DynamicObject>();
  node->setProperty(kNode, tree.getType().toString());
  for (int i = 0; i < tree.getNumProperties(); ++i) {
    const auto name = tree.getPropertyName(i);
    const auto& value = tree.getProperty(name);
    jassert(name != kNode && name != kParts);
    const auto* bytes = value.getBinaryData();
    if (bytes == nullptr) {
      node->setProperty(name, value);
      continue;
    }
    const auto kept = appdata::contentName(bytes->getData(), bytes->getSize());
    const auto file = store.getChildFile(kept);
    if (file.getSize() != static_cast<juce::int64>(bytes->getSize()) &&
        !(store.createDirectory() && file.replaceWithData(bytes->getData(), bytes->getSize()))) {
      error = "Could not write " + file.getFullPathName();
      return {};
    }
    auto reference = std::make_unique<juce::DynamicObject>();
    reference->setProperty(kFile, kept);
    node->setProperty(name, reference.release());
  }
  juce::Array<juce::var> parts;
  for (const auto& child : tree) {
    parts.add(fromTree(child, store, error));
    if (error.isNotEmpty()) return {};
  }
  if (!parts.isEmpty()) node->setProperty(kParts, parts);
  return node.release();
}

juce::ValueTree toTree(const juce::var& rig, const juce::File& store, juce::StringArray* missing) {
  const auto* node = rig.getDynamicObject();
  const auto type = node != nullptr ? node->getProperty(kNode).toString() : juce::String();
  if (!juce::Identifier::isValidIdentifier(type)) return {};
  juce::ValueTree tree{juce::Identifier(type)};
  for (const auto& [name, value] : node->getProperties()) {
    if (name == kNode || name == kParts) continue;
    if (!value.isObject()) {
      tree.setProperty(name, value, nullptr);
      continue;
    }
    // The name comes from a file that may be someone else's: only ever a file
    // directly in the store.
    const auto kept = value[kFile].toString();
    juce::MemoryBlock bytes;
    if (kept.isNotEmpty() && kept.containsOnly("0123456789abcdef-") && store.getChildFile(kept).loadFileAsData(bytes))
      tree.setProperty(name, juce::var(std::move(bytes)), nullptr);
    else if (missing != nullptr)
      missing->add(kept);
  }
  if (const auto* parts = node->getProperty(kParts).getArray())
    for (const auto& part : *parts)
      if (const auto child = toTree(part, store, missing); child.isValid()) tree.appendChild(child, nullptr);
  return tree;
}

}  // namespace t3k::rig_archive
