#include "studio/recording/RigTimeline.h"

#include <algorithm>
#include <set>

#include "studio/recording/SafeFile.h"

namespace resoniq {

namespace {

constexpr int kNewestKept = 20;

bool isNumber(const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

bool sameValue(const juce::var& a, const juce::var& b) {
  if (isNumber(a) && isNumber(b)) return juce::exactlyEqual(static_cast<double>(a), static_cast<double>(b));
  return a.hasSameTypeAs(b) && a == b;
}

// What to call an entry of a list.
juce::String nameOf(const juce::var& entry, int index) {
  for (const char* key : {"name", "type", "id"})
    if (const auto name = entry[key]; name.isString() && name.toString().isNotEmpty()) return name.toString();
  return "#" + juce::String(index + 1);
}

int indexOfId(const juce::Array<juce::var>& entries, const juce::var& id) {
  for (int i = 0; i < entries.size(); ++i)
    if (sameValue(entries.getReference(i)["id"], id)) return i;
  return -1;
}

bool allHaveIds(const juce::Array<juce::var>& entries) {
  for (int i = 0; i < entries.size(); ++i) {
    const auto id = entries.getReference(i)["id"];
    if (id.isVoid() || indexOfId(entries, id) != i) return false;
  }
  return true;
}

using Kind = RigChange::Kind;

void compare(const juce::String& where, const juce::var& a, const juce::var& b, std::vector<RigChange>& out);

void compareLists(const juce::String& where, const juce::Array<juce::var>& a, const juce::Array<juce::var>& b, std::vector<RigChange>& out) {
  const auto inside = [&](const juce::var& entry, int i) { return (where.isEmpty() ? juce::String() : where + " > ") + nameOf(entry, i); };
  if (!allHaveIds(a) || !allHaveIds(b)) {
    for (int i = 0; i < std::max(a.size(), b.size()); ++i) {
      if (i >= b.size()) out.push_back({Kind::removed, inside(a[i], i), a[i], {}});
      else if (i >= a.size()) out.push_back({Kind::added, inside(b[i], i), {}, b[i]});
      else compare(inside(b[i], i), a[i], b[i], out);
    }
    return;
  }
  std::vector<int> was;  // the places in `a` of what is in both, in the order of `b`
  for (int i = 0; i < a.size(); ++i)
    if (indexOfId(b, a[i]["id"]) < 0) out.push_back({Kind::removed, inside(a[i], i), a[i], {}});
  for (int i = 0; i < b.size(); ++i) {
    const int old = indexOfId(a, b[i]["id"]);
    if (old < 0) {
      out.push_back({Kind::added, inside(b[i], i), {}, b[i]});
      continue;
    }
    compare(inside(b[i], i), a[old], b[i], out);
    was.push_back(old);
  }
  // Those outside the longest run that kept its order are the ones that moved.
  std::vector<std::size_t> longest(was.size(), 1), from(was.size());
  std::size_t last = 0;
  for (std::size_t i = 0; i < was.size(); ++i) {
    from[i] = i;
    for (std::size_t j = 0; j < i; ++j)
      if (was[j] < was[i] && longest[j] + 1 > longest[i]) {
        longest[i] = longest[j] + 1;
        from[i] = j;
      }
    if (longest[i] > longest[last]) last = i;
  }
  std::set<int> kept;
  if (!was.empty())
    for (std::size_t i = last;; i = from[i]) {
      kept.insert(was[i]);
      if (from[i] == i) break;
    }
  for (const int old : was)
    if (kept.count(old) == 0) {
      const int now = indexOfId(b, a[old]["id"]);
      out.push_back({Kind::moved, inside(b[now], now), old + 1, now + 1});
    }
}

void compare(const juce::String& where, const juce::var& a, const juce::var& b, std::vector<RigChange>& out) {
  if (a.isArray() && b.isArray()) return compareLists(where, *a.getArray(), *b.getArray(), out);
  const auto *x = a.getDynamicObject(), *y = b.getDynamicObject();
  if (x == nullptr || y == nullptr) {
    if (a.isArray() || b.isArray() || x != nullptr || y != nullptr || !sameValue(a, b)) out.push_back({Kind::changed, where, a, b});
    return;
  }
  const auto inside = [&](const juce::Identifier& key) { return (where.isEmpty() ? juce::String() : where + " > ") + key.toString(); };
  for (const auto& [key, value] : x->getProperties()) {
    if (y->hasProperty(key)) compare(inside(key), value, y->getProperty(key), out);
    else out.push_back({Kind::removed, inside(key), value, {}});
  }
  for (const auto& [key, value] : y->getProperties())
    if (!x->hasProperty(key)) out.push_back({Kind::added, inside(key), {}, value});
}

juce::String shown(const juce::var& v) {
  if (v.isVoid()) return "nothing";
  if (v.isBool()) return v ? "on" : "off";
  if (v.isDouble()) return juce::String(juce::roundToInt(static_cast<double>(v) * 1000.0) / 1000.0);
  if (v.isObject() || v.isArray()) return nameOf(v, 0).startsWithChar('#') ? juce::String("other settings") : nameOf(v, 0);
  const auto text = v.toString();
  return text.length() > 60 ? text.substring(0, 57) + "..." : text;
}

}  // namespace

std::vector<RigChange> compareRigs(const juce::var& before, const juce::var& after) {
  std::vector<RigChange> changes;
  compare({}, before, after, changes);
  return changes;
}

juce::String RigChange::text() const {
  const auto what = where.isEmpty() ? juce::String("Rig") : where;
  switch (kind) {
    case Kind::added: return what + (after.isObject() ? juce::String(" added") : ": " + shown(after) + " (new)");
    case Kind::removed: return what + " removed";
    case Kind::moved: return what + " moved from place " + before.toString() + " to " + after.toString();
    case Kind::changed: break;
  }
  return what + ": " + shown(before) + " to " + shown(after);
}

juce::Result RigTimeline::open(const juce::File& file, std::unique_ptr<RigTimeline>& out) {
  auto timeline = std::make_unique<RigTimeline>();
  timeline->file = file;
  if (file.exists()) {
    juce::var json;
    if (const auto read = rec::readJson(file, json); read.failed()) return read;
    if (static_cast<int>(json["version"]) > kVersion)
      return juce::Result::fail("This rig history was made with a newer version of Studio.");
    const auto* versions = json["versions"].getArray();
    if (versions == nullptr) return juce::Result::fail(file.getFileName() + " is not a rig history.");
    timeline->extra = json.getDynamicObject()->getProperties();
    timeline->extra.remove("version");
    timeline->extra.remove("versions");
    for (const auto& entry : *versions) {
      const auto* object = entry.getDynamicObject();
      RigVersion v;
      v.id = entry["id"].toString();
      if (object == nullptr || v.id.isEmpty() || timeline->find(v.id) != nullptr || !isNumber(entry["time"]) || !object->hasProperty("rig"))
        return juce::Result::fail(file.getFileName() + " is damaged: one of its versions cannot be read.");
      v.time = juce::Time(static_cast<juce::int64>(entry["time"]));
      v.label = entry["label"].toString();
      v.note = entry["note"].toString();
      v.rig = entry["rig"];
      v.extra = object->getProperties();
      for (const char* known : {"id", "time", "label", "note", "rig"}) v.extra.remove(known);
      timeline->list.push_back(std::move(v));
    }
  }
  out = std::move(timeline);
  return juce::Result::ok();
}

juce::Result RigTimeline::save() const {
  juce::Array<juce::var> versions;
  for (const auto& v : list) {
    auto* object = new juce::DynamicObject();
    versions.add(object);
    object->setProperty("id", v.id);
    object->setProperty("time", v.time.toMilliseconds());
    object->setProperty("label", v.label);
    object->setProperty("note", v.note);
    object->setProperty("rig", v.rig);
    for (const auto& [key, value] : v.extra) object->setProperty(key, value);
  }
  auto* root = new juce::DynamicObject();
  const juce::var json(root);
  root->setProperty("version", kVersion);
  root->setProperty("versions", versions);
  for (const auto& [key, value] : extra) root->setProperty(key, value);
  return rec::writeAtomically(file, rec::toJson(json));
}

const RigVersion* RigTimeline::find(const juce::String& id) const noexcept {
  const auto found = std::find_if(list.begin(), list.end(), [&](const auto& v) { return v.id == id; });
  return found == list.end() ? nullptr : &*found;
}

juce::String RigTimeline::add(const juce::var& rig, const juce::String& label, const juce::String& note, juce::Time now) {
  if (!list.empty() && compareRigs(list.back().rig, rig).empty()) {
    auto& latest = list.back();
    // A second name for the same rig is a version of its own: the first stays.
    if (label.isEmpty() || label == latest.label || latest.label.isEmpty()) {
      if (label.isNotEmpty()) latest.label = label;
      if (note.isNotEmpty()) latest.note = note;
      return latest.id;
    }
  }
  list.push_back({juce::Uuid().toString(), now, label, note, rig.clone(), {}});
  const auto id = list.back().id;
  prune(now);
  return id;
}

bool RigTimeline::rename(const juce::String& id, const juce::String& label, const juce::String& note) {
  for (auto& v : list)
    if (v.id == id) {
      v.label = label;
      v.note = note;
      return true;
    }
  return false;
}

bool RigTimeline::remove(const juce::String& id) {
  return std::erase_if(list, [&](const auto& v) { return v.id == id; }) > 0;
}

juce::var RigTimeline::restore(const juce::String& id, const juce::var& inUse, juce::Time now) {
  const auto* version = find(id);
  if (version == nullptr) return {};
  const auto rig = version->rig.clone();  // first: adding may thin out this very version
  add(inUse, {}, {}, now);
  return rig;
}

void RigTimeline::prune(juce::Time now) {
  constexpr juce::int64 kHour = 3600 * 1000, kDay = 24 * kHour;
  int newest = 0;
  // Each step is made of whole smaller steps, so what stays now is also what
  // stays later. Going backwards, the first one met is the last of its step.
  std::set<std::pair<juce::int64, juce::int64>> seen;
  for (std::size_t i = list.size(); i-- > 0;) {
    if (list[i].label.isNotEmpty() || newest++ < kNewestKept) continue;
    const auto time = list[i].time.toMilliseconds(), age = now.toMilliseconds() - time;
    const auto step = age < kDay ? kHour : age < 30 * kDay ? kDay : 7 * kDay;
    if (!seen.insert({step, time / step}).second) list.erase(list.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

}  // namespace resoniq
