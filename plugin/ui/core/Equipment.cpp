#include "Equipment.h"

#include <algorithm>
#include <cmath>

#include "Bitmap.h"
#include "UiBinaryData.h"

#include <limits>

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

namespace {
// The render `w` device px wide (and `h` tall, or its own shape for 0).
const juce::Image* fetch(const juce::String& name, int w, int h) {
  Hold cache;
  auto& entries = cache->entries;
  auto it = std::find_if(entries.begin(), entries.end(), [&](const auto& e) { return e.width == w && e.height == h && e.name == name; });
  if (it == entries.end() && cache->moving) {
    const auto off = [&](const Cache::Entry& e) { return e.name == name ? std::abs(e.width - w) : std::numeric_limits<int>::max(); };
    const auto near = std::min_element(entries.begin(), entries.end(), [&](const auto& a, const auto& b) { return off(a) < off(b); });
    if (near != entries.end() && near->name == name) it = near;
  }
  if (it == entries.end()) {
    auto image = decode(name);
    if (!image.isValid()) return nullptr;
    const int requestedHeight = h;
    if (h == 0) h = juce::roundToInt(static_cast<float>(w) * image.getHeight() / image.getWidth());
    if (image.getWidth() > w) image = bitmap::cover(image, w, std::max(1, h), 1.0f);
    if (entries.size() >= kMaxEntries)
      entries.erase(std::min_element(entries.begin(), entries.end(),
                                     [](const auto& a, const auto& b) { return a.lastUse < b.lastUse; }));
    entries.push_back({name, w, requestedHeight, std::move(image)});
    it = std::prev(entries.end());
  }
  it->lastUse = ++cache->uses;
  return &it->image;
}
}  // namespace

void draw(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> box, float opacity) {
  if (box.isEmpty() || opacity <= 0.0f) return;
  const float scale = bitmap::pixelScale(g);
  const auto* image = fetch(name, std::max(1, static_cast<int>(std::ceil(box.getWidth() * scale))),
                            std::max(1, juce::roundToInt(box.getHeight() * scale)));
  if (image == nullptr) return;
  g.setOpacity(opacity);
  g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
  g.drawImage(*image, box, juce::RectanglePlacement::stretchToFit);
}

void tile(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, float height) {
  static std::map<juce::String, float> aspects;  // of the pictures, which finish.py may have trimmed
  auto& aspect = aspects[name];
  if (aspect == 0.0f)
    if (const auto image = decode(name); image.isValid()) aspect = static_cast<float>(image.getWidth()) / image.getHeight();
  if (aspect == 0.0f || area.isEmpty()) return;
  const float scale = bitmap::pixelScale(g);
  // Whole device pixels, so that neighbours meet without a seam.
  const float w = std::max(1.0f, std::round(height * aspect * scale)) / scale;
  const auto* image = fetch(name, juce::roundToInt(w * scale), 0);
  if (image == nullptr) return;
  juce::Graphics::ScopedSaveState state(g);
  g.reduceClipRegion(area.getSmallestIntegerContainer());
  const auto clip = g.getClipBounds().toFloat();
  g.setOpacity(1.0f);
  for (float y = area.getY(); y < area.getBottom(); y += height)
    for (float x = area.getX(); x < area.getRight(); x += w)
      if (const juce::Rectangle<float> box(x, y, w, height); box.intersects(clip))
        g.drawImage(*image, box, juce::RectanglePlacement::stretchToFit);
}

}  // namespace t3k::ui::equipment
