// A map of captures, or of cabinet IRs, by how they measure. Keep one atlas
// for each kind: an IR has no drive to compare. Message thread or a worker,
// one at a time.
#pragma once

#include "studio/analysis/CaptureFeatures.h"
#include "studio/analysis/JsonFile.h"

#include <map>

namespace resoniq {

class ToneAtlas {
public:
  // `id` is the hash of the file's content, so a renamed or moved file is
  // still known. Adding one item never touches the measurements of another.
  void add(const juce::String& id, const juce::String& name, const CaptureFeatures& features);
  void remove(const juce::String& id) { items.erase(id); }
  // False when the item must be measured, or measured again after an update.
  bool contains(const juce::String& id) const;
  const CaptureFeatures* find(const juce::String& id) const;
  int size() const noexcept { return static_cast<int>(items.size()); }

  struct Axis {
    juce::String low, high;  // what lies at either end, "darker, full lows"
    float share{0.0f};       // of all the variety in the library, 0..1
  };
  struct Place { juce::String id, name; float x{0.0f}, y{0.0f}; };
  struct Map { Axis x, y; std::vector<Place> places; };
  // One unit of x or y is one clearly audible difference. The same items
  // give the same map, in whatever order they were added.
  Map map() const;

  struct Neighbour { juce::String id, name, reason; float distance{0.0f}; };
  std::vector<Neighbour> nearest(const juce::String& id, int count) const;

  juce::Result save(const juce::File& file) const;
  juce::Result load(const juce::File& file);  // on failure the atlas stays as it was

private:
  using Vector = std::array<double, CaptureFeatures::kCount>;
  struct Item {
    juce::String name;
    CaptureFeatures features;
    juce::var saved;  // as read, with any fields a newer version added
  };
  static Vector scaled(const CaptureFeatures& features);
  Vector average() const;

  std::map<juce::String, Item> items;  // sorted, so every sum runs in the same order
  juce::var root;
};

}  // namespace resoniq
