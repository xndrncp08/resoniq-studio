#include "Groups.h"

#include <algorithm>
#include <utility>

#include "widgets/Hardware.h"

namespace t3k::ui {

namespace {
juce::String gearKey(const juce::String& id) { return "studio.group." + id; }

juce::var gearOf(const std::vector<ChainItem>& items) {
  juce::Array<juce::var> list;
  for (const auto& item : items) {
    auto* gear = new juce::DynamicObject();
    if (item.fx) gear->setProperty("fx", item.fx->spec->id);
    gear->setProperty("title", item.tone.title);
    gear->setProperty("gear", item.tone.gear);
    gear->setProperty("format", item.tone.format);
    list.add(juce::var(gear));
  }
  return list;
}

std::vector<ChainItem> itemsOf(const juce::var& noted) {
  std::vector<ChainItem> items;
  if (const auto* list = noted.getArray())
    for (const auto& gear : *list) {
      ChainItem item;
      if (const auto kind = fxKindFromId(gear["fx"].toString())) item = hardware::itemFor(fxSpec(*kind));
      item.isInsert = false;
      item.tone.title = gear["title"].toString();
      item.tone.gear = gear["gear"].toString();
      item.tone.format = gear["format"].toString();
      items.push_back(std::move(item));
    }
  return items;
}
}  // namespace

Groups::Groups(Backend& backend, const ChainStore& chain, const ToneIdentity& identity, UiPrefs& prefs)
    : backend_(backend), chain_(chain), identity_(identity), prefs_(prefs) {}

Groups::~Groups() { finishRemoving(); }

void Groups::refresh() {
  all_.clear();
  const auto groups = backend_.getGroups();
  if (const auto* list = groups.getArray())
    for (const auto& group : *list) {
      const auto id = group["id"].toString();
      all_.push_back({id, group["name"].toString(), itemsOf(prefs_.getJson(gearKey(id)))});
    }
  if (std::none_of(all_.begin(), all_.end(), [&](const Group& g) { return g.id == leaving_; })) leaving_.clear();
  listeners_.call([](Listener& l) { l.groupsChanged(); });
}

juce::String Groups::freeName(const juce::String& name, const juce::String& exceptId) const {
  const auto groups = backend_.getGroups();
  const auto taken = [&](const juce::String& wanted) {
    const auto* list = groups.getArray();
    return list != nullptr && std::any_of(list->begin(), list->end(), [&](const juce::var& g) {
             return g["id"].toString() != exceptId && g["name"].toString().equalsIgnoreCase(wanted);
           });
  };
  auto free = name;
  for (int n = 2; taken(free); ++n) free = name + " " + juce::String(n);
  return free;
}

juce::String Groups::save(const juce::String& name, const std::string& first, const std::string& last) {
  if (name.trim().isEmpty()) return {};
  const auto saved = backend_.saveGroup(freeName(name.trim(), {}), first, last);
  const auto id = saved["id"].toString();
  if (id.isEmpty()) return {};
  std::vector<ChainItem> run;
  if (const auto side = chain_.state().sideOf(first)) {
    const auto& lane = chain_.state().lane(*side);
    const auto at = [&](const std::string& block) { return std::find_if(lane.begin(), lane.end(), [&](const ChainItem& i) { return i.blockId == block; }); };
    auto from = at(first), to = at(last);
    if (to < from) std::swap(from, to);
    for (; from != lane.end() && from <= to; ++from)
      if (from->isTone()) run.push_back(identity_.shown(*from));
  }
  prefs_.setJson(gearKey(id), gearOf(run));
  refresh();
  return saved["name"].toString();
}

bool Groups::rename(const juce::String& id, const juce::String& name) {
  if (name.trim().isEmpty() || !backend_.renameGroup(id, freeName(name.trim(), id))) return false;
  refresh();
  return true;
}

void Groups::remove(const juce::String& id) {
  finishRemoving();
  leaving_ = id;
  refresh();
}

void Groups::restore() {
  leaving_.clear();
  refresh();
}

void Groups::finishRemoving() {
  const auto id = std::exchange(leaving_, {});
  if (id.isEmpty() || !backend_.deleteGroup(id)) return;
  prefs_.remove(gearKey(id));
}

}  // namespace t3k::ui
