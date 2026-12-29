#include "Equipment.h"

#include <algorithm>
#include <cmath>

#include "Bitmap.h"
#include "UiBinaryData.h"

namespace t3k::ui::equipment {

namespace {

constexpr size_t kMaxEntries = 96;

// Binary data by its file name, whatever symbol the generator gave it.
juce::MemoryInputStream* resource(const juce::String& file) {
  for (int i = 0; i < UiBinaryData::namedResourceListSize; ++i)
    if (file == UiBinaryData::originalFilenames[i]) {
      int size = 0;
      const char* data = UiBinaryData::getNamedResource(UiBinaryData::namedResourceList[i], size);
      return new juce::MemoryInputStream(data, static_cast<size_t>(size), false);
    }
  return nullptr;
}

juce::Image decode(const juce::String& name) {
  const std::unique_ptr<juce::MemoryInputStream> in(resource(name + ".webp"));
  if (in == nullptr) return {};
  auto image = juce::ImageFileFormat::loadFrom(*in);
  jassert(image.isValid());
  return image;
}

juce::Point<float> point(const juce::var& v) {
  return {static_cast<float>(v[0]), static_cast<float>(v[1])};
}

void readShots(std::map<juce::String, Shot>& shots) {
  const std::unique_ptr<juce::MemoryInputStream> in(resource("equipment.json"));
  if (in == nullptr) return;
  const auto json = juce::JSON::parse(in->readEntireStreamAsString());
  const auto* all = json.getDynamicObject();
  if (all == nullptr) return;
  for (const auto& entry : all->getProperties()) {
    const auto& v = entry.value;
    Shot s;
    s.sizeCm = point(v["cm"]);
    if (const auto* list = v["knobs"].getArray())
      for (const auto& k : *list) s.knobs.push_back(point(k));
    if (const auto* list = v["speakers"].getArray())
      for (const auto& k : *list) s.speakers.push_back(point(k));
    if (v.hasProperty("lamp")) s.lamp = point(v["lamp"]);
    if (v.hasProperty("stomp")) s.stomp = point(v["stomp"]);
    if (v.hasProperty("pivot")) s.pivot = point(v["pivot"]);
    s.raw = v;
    shots.emplace(entry.name.toString(), std::move(s));
  }
}

}  // namespace

const Shot* shot(const juce::String& name) {
  Hold cache;
  if (cache->shots.empty()) readShots(cache->shots);
  const auto it = cache->shots.find(name);
  return it != cache->shots.end() ? &it->second : nullptr;
}

bool exists(const juce::String& name) {
  const std::unique_ptr<juce::MemoryInputStream> in(resource(name + ".webp"));
  return in != nullptr;
}

juce::Rectangle<float> fit(const juce::String& name, juce::Rectangle<float> area, juce::Justification just) {
  const auto* s = shot(name);
  if (s == nullptr) return {};
  const float h = std::min(area.getHeight(), area.getWidth() / s->aspect());
  return just.appliedToRectangle(juce::Rectangle<float>(h * s->aspect(), h), area);
}

void draw(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> box, float opacity) {
  if (box.isEmpty() || opacity <= 0.0f) return;
  Hold cache;
  const float scale = bitmap::pixelScale(g);
  const int w = std::max(1, static_cast<int>(std::ceil(box.getWidth() * scale)));
  auto& entries = cache->entries;
  auto it = std::find_if(entries.begin(), entries.end(), [&](const auto& e) { return e.width == w && e.name == name; });
  if (it == entries.end()) {
    auto image = decode(name);
    if (!image.isValid()) return;
    if (image.getWidth() > w)
      image = bitmap::cover(image, w, std::max(1, juce::roundToInt(box.getHeight() * scale)), 1.0f);
    if (entries.size() >= kMaxEntries)
      entries.erase(std::min_element(entries.begin(), entries.end(),
                                     [](const auto& a, const auto& b) { return a.lastUse < b.lastUse; }));
    entries.push_back({name, w, std::move(image)});
    it = std::prev(entries.end());
  }
  it->lastUse = ++cache->uses;
  g.setOpacity(opacity);
  g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
  g.drawImage(it->image, box, juce::RectanglePlacement::stretchToFit);
}

}  // namespace t3k::ui::equipment
