#include "Processor.h"
#include "RigGenetics.h"

// #############################
// TONE GENETICS
// #############################
//
// A table of variations bred from the rig's settings (RigGenetics.h), each
// one a scene of the same blocks. Trying one applies it the way selecting a
// scene does, so nothing reloads and every change glides.
//
// An audition is not part of the rig: saves and undo steps made meanwhile
// hold the settings it stands in for, and leaving it puts those back. Hand
// edits made while one plays belong to that variation. Keeping one writes it
// into a scene with its lineage, as one undo step; selecting a scene, a
// morph and any restore end the audition.

juce::ValueTree TONE3000Processor::variationParent(int parent, juce::String& name) const {
  if (parent == kParentLive)
    parent = auditioning < 0 ? activeScene : kParentVariation + auditioning;
  if (parent >= 0 && parent < kNumScenes) {
    name = "scene:" + juce::String(parent);
    if (parent != activeScene)
      return scenes[static_cast<size_t>(parent)];
    return auditioning < 0 ? captureScene() : variationOriginal;
  }
  const int index = parent - kParentVariation;
  if (index < 0 || index >= static_cast<int>(variations.size()))
    return {};
  const auto& [settings, lineage] = variations[static_cast<size_t>(index)];
  name = "variation:" + lineage["seed"].toString() + "." + lineage["index"].toString() + "@" +
         juce::String(static_cast<double>(lineage["amount"]), 2);
  return index == auditioning ? captureScene() : settings;
}

bool TONE3000Processor::generateVariations(const VariationRequest& request) {
  if (request.count < 1 || request.count > kMaxVariations || !std::isfinite(request.amount))
    return false;
  const ControlHold hold(*this);
  const juce::ScopedLock lock(chainMutex);
  if (morph)
    return false;  // a blend is no scene's: leave the morph first
  juce::String nameA, nameB;
  const auto parentA = variationParent(request.parentA, nameA);
  const auto parentB =
      request.parentB == kParentNone ? parentA : variationParent(request.parentB, nameB);
  if (!parentA.isValid() || !parentB.isValid())
    return false;

  std::vector<Gene> genes;
  std::vector<std::pair<int, const ChainBlock*>> owners;  // of each gene: its place in parentA
  for (int i = 0; i < parentA.getNumChildren(); ++i) {
    const auto settings = parentA.getChild(i);
    const auto id = settings.getProperty("id").toString();
    const auto type = settings.getProperty("type");
    const ChainBlock* block = findBlockById(id.toStdString());
    if (block == nullptr || block->type != chainBlockTypeFromString(type.toString()))
      continue;
    auto other = parentB.getChildWithProperty("id", settings.getProperty("id"));
    if (other.getProperty("type") != type)
      other = settings;
    const bool blockLocked = std::find(request.lockedBlocks.begin(), request.lockedBlocks.end(),
                                       block->id) != request.lockedBlocks.end();
    for (const auto control : block_controls::of(*block)) {
      Gene gene{i, control, block_controls::spec(*block, control)};
      if (control.kind == BlockControl::Kind::Fx) {
        const auto& param = fxSpec(block->fxKind).params[static_cast<size_t>(control.index)];
        gene.param = param.id;
        gene.unit = param.unit;
      }
      gene.isAmp = block->type == ChainBlockType::NAM;
      gene.a = block_controls::get(settings, *block, control);
      gene.b = block_controls::get(other, *block, control);
      const auto group = RigGenetics::groupOf(control);
      gene.locked = blockLocked || (group == RigGenetics::Group::Gains && request.lockGains) ||
                    (group == RigGenetics::Group::Eq && request.lockEq) ||
                    (group == RigGenetics::Group::Effects && request.lockEffects);
      genes.push_back(gene);
      owners.emplace_back(i, block);
    }
  }
  if (genes.empty())
    return false;

  const float amount = juce::jlimit(0.0f, 1.0f, request.amount);
  const RigGenetics genetics(genes);
  std::vector<Variation> bred;
  for (int n = 0; n < request.count; ++n) {
    const auto child = genetics.breed(static_cast<juce::uint32>(request.seed), n, amount);
    Variation variation{parentA.createCopy(), juce::ValueTree("Lineage")};
    for (size_t i = 0; i < genes.size(); ++i)
      if (child[i] != genes[i].a) {
        auto settings = variation.settings.getChild(owners[i].first);
        block_controls::set(settings, *owners[i].second, genes[i].control, child[i]);
      }
    variation.lineage.setProperty("seed", request.seed, nullptr);
    variation.lineage.setProperty("index", n, nullptr);
    variation.lineage.setProperty("amount", amount, nullptr);
    variation.lineage.setProperty("parentA", nameA, nullptr);
    variation.lineage.setProperty("parentB", nameB, nullptr);
    bred.push_back(std::move(variation));
  }
  leaveVariation();
  variations = std::move(bred);
  bumpChainRevision();
  return true;
}

void TONE3000Processor::leaveVariation() {
  if (auditioning < 0)
    return;
  variations[static_cast<size_t>(auditioning)].settings = captureScene();
  applyScene(variationOriginal);
  auditioning = -1;
  variationOriginal = {};
  bumpChainRevision();
}

bool TONE3000Processor::auditionVariation(int index) {
  const ControlHold hold(*this);
  const juce::ScopedLock lock(chainMutex);
  if (index < -1 || index >= static_cast<int>(variations.size()) || morph)
    return false;
  if (index == auditioning)
    return true;
  if (index < 0) {
    leaveVariation();
    return true;
  }
  (auditioning < 0 ? variationOriginal
                   : variations[static_cast<size_t>(auditioning)].settings) = captureScene();
  applyScene(variations[static_cast<size_t>(index)].settings);
  auditioning = index;
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::keepVariation(int index, int scene) {
  const ControlHold hold(*this);
  const juce::ScopedLock lock(chainMutex);
  if (index < 0 || index >= static_cast<int>(variations.size()) || scene < 0 ||
      scene >= kNumScenes || morph)
    return false;
  pushChainHistory();
  if (auditioning >= 0)
    variations[static_cast<size_t>(auditioning)].settings = captureScene();
  const auto& [settings, lineage] = variations[static_cast<size_t>(index)];
  if (scene == activeScene) {
    if (index != auditioning)
      applyScene(settings);
    auditioning = -1;
    variationOriginal = {};
  } else {
    scenes[static_cast<size_t>(scene)] = settings.createCopy();
  }
  sceneLineage[static_cast<size_t>(scene)] = lineage.createCopy();
  bumpChainRevision();
  return true;
}

void TONE3000Processor::discardVariations() {
  const ControlHold hold(*this);
  const juce::ScopedLock lock(chainMutex);
  if (variations.empty())
    return;
  leaveVariation();
  variations.clear();
  bumpChainRevision();
}

juce::var TONE3000Processor::lineageVar(const juce::ValueTree& lineage) {
  if (!lineage.isValid())
    return {};
  juce::DynamicObject::Ptr item = new juce::DynamicObject();
  item->setProperty("seed", static_cast<int>(lineage["seed"]));
  item->setProperty("index", static_cast<int>(lineage["index"]));
  item->setProperty("amount", static_cast<double>(lineage["amount"]));
  item->setProperty("parentA", lineage["parentA"].toString());
  item->setProperty("parentB", lineage["parentB"].toString());
  return juce::var(item.get());
}

// A variation of blocks that are all gone (another preset, say) is of no use.
void TONE3000Processor::forgetAudition() {
  auditioning = -1;
  variationOriginal = {};
  std::erase_if(variations, [this](const Variation& variation) {
    return std::none_of(variation.settings.begin(), variation.settings.end(),
                        [this](const juce::ValueTree& block) {
                          return findBlockById(block.getProperty("id").toString().toStdString()) !=
                                 nullptr;
                        });
  });
}
