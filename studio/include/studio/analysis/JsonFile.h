// Saved analysis data: JSON with a version. A damaged file is reported and
// left alone, and a crash while writing leaves the old one whole.
#pragma once

#include <juce_core/juce_core.h>

namespace resoniq {

inline juce::Result readJson(const juce::File& file, juce::var& out) {
  if (!file.existsAsFile()) return juce::Result::fail("There is no file at " + file.getFullPathName());
  juce::var parsed;
  const auto result = juce::JSON::parse(file.loadFileAsString(), parsed);
  if (result.failed()) return juce::Result::fail(file.getFileName() + " is damaged: " + result.getErrorMessage());
  if (!parsed.isObject() || !parsed.hasProperty("version")) return juce::Result::fail(file.getFileName() + " is not a Studio file");
  out = parsed;
  return juce::Result::ok();
}

inline juce::Result writeJson(const juce::File& file, const juce::var& data) {
  if (const auto folder = file.getParentDirectory().createDirectory(); folder.failed()) return folder;
  // Goes through a temporary file that then replaces the old one.
  if (file.replaceWithText(juce::JSON::toString(data))) return juce::Result::ok();
  return juce::Result::fail("Could not write " + file.getFullPathName());
}

// A copy that can be changed without changing the original, keeping fields
// this version does not know.
inline juce::var editable(const juce::var& object) {
  return object.isObject() ? object.clone() : juce::var(new juce::DynamicObject());
}

}  // namespace resoniq
