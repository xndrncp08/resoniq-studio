#include "Exchange.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <map>

#include "studio/recording/Resampler.h"
#include "studio/recording/WavFile.h"

namespace t3k::ui::track {

namespace {

constexpr int kBlock = 1 << 15;
constexpr double kEdge = 0.005;  // seconds: a cut into what is on the track already

bool isPath(const juce::String& s) {
  return juce::File::isAbsolutePath(s) || s.startsWithIgnoreCase("file:") || s.contains("/Users/") || s.contains("\\Users\\") || s.contains("/home/");
}

void stripPaths(juce::var& v) {
  if (auto* object = v.getDynamicObject()) {
    auto& all = object->getProperties();
    for (int i = 0; i < all.size(); ++i) stripPaths(*all.getVarPointerAt(i));
  } else if (auto* array = v.getArray()) {
    for (auto& item : *array) stripPaths(item);
  } else if (v.isString() && isPath(v.toString())) {
    v = juce::String();
  }
}

struct Files {
  std::map<juce::String, resoniq::CapsuleAsset> byName;
  juce::File folder;
};

// Down the archived rig. A file belongs to the nearest tone around it.
void pack(juce::var& node, resoniq::CapsuleAsset owner, Files& files) {
  auto* object = node.getDynamicObject();
  if (object == nullptr) {
    if (auto* array = node.getArray())
      for (auto& item : *array) pack(item, owner, files);
    return;
  }
  if (const auto text = object->getProperty("toneJson").toString(); text.isNotEmpty()) {
    auto tone = juce::JSON::parse(text);
    owner.name = tone["title"].toString();
    owner.sourceId = tone["url"].toString();
    if (isPath(owner.sourceId)) owner.sourceId = {};
    // Files of this computer carry no licence, whatever they claim.
    owner.redistributable = !static_cast<bool>(tone["local"]) && static_cast<int>(tone["id"]) > 0 && mayBeShared(tone["license"].toString());
    stripPaths(tone);
    object->setProperty("toneJson", juce::JSON::toString(tone, true));
  }
  if (const auto file = object->getProperty("file").toString(); file.isNotEmpty() && object->getProperties().size() == 1) {
    auto asset = owner;
    asset.file = files.folder.getChildFile(file);
    if (asset.name.isEmpty()) asset.name = "A file with no name";
    if (!asset.file.existsAsFile()) asset.redistributable = false;
    // Used by two tones: the stricter licence counts.
    if (auto [it, isNew] = files.byName.try_emplace(file, asset); !isNew && !asset.redistributable) it->second = asset;
    return;
  }
  auto& all = object->getProperties();
  for (int i = 0; i < all.size(); ++i) {
    auto& value = *all.getVarPointerAt(i);
    if (value.isObject() || value.isArray()) pack(value, owner, files);
    else if (value.isString() && all.getName(i) != juce::Identifier("toneJson") && isPath(value.toString())) value = juce::String();
  }
}

}  // namespace

bool isAudio(const juce::File& file) { return file.hasFileExtension("wav;aif;aiff;flac;ogg;mp3;m4a;caf"); }

juce::Result importAudio(const juce::File& from, const juce::File& audioFolder, double sampleRate, resoniq::Take& take, const resoniq::Progress& progress) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(from));
  if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    return juce::Result::fail(from.getFileName() + " could not be read.");
  const auto name = from.getFileNameWithoutExtension();
  const auto target = audioFolder.getNonexistentChildFile(juce::File::createLegalFileName(name), ".wav");
  resoniq::rec::WavWriter out;
  if (const auto r = out.open(target, sampleRate, 2); r.failed()) return r;
  resoniq::rec::Resampler resampler(reader->sampleRate, sampleRate, 2);
  juce::AudioBuffer<float> block(2, kBlock);
  std::vector<std::vector<float>> converted(2);
  std::vector<float> interleaved;
  auto result = juce::Result::ok();
  const auto write = [&] {
    const auto n = converted[0].size();
    interleaved.resize(2 * n);
    for (std::size_t i = 0; i < n; ++i) {
      interleaved[2 * i] = converted[0][i];
      interleaved[2 * i + 1] = converted[1][i];
    }
    for (auto& c : converted) c.clear();
    if (n > 0 && !out.write(interleaved.data(), static_cast<std::int64_t>(n))) result = out.status();
  };
  for (juce::int64 at = 0; at < reader->lengthInSamples && result.wasOk(); at += kBlock) {
    const int n = static_cast<int>(std::min<juce::int64>(kBlock, reader->lengthInSamples - at));
    if (!reader->read(&block, 0, n, at, true, true)) result = juce::Result::fail(from.getFileName() + " could not be read to its end.");
    if (reader->numChannels == 1) block.copyFrom(1, 0, block, 0, 0, n);
    resampler.process(block.getArrayOfReadPointers(), n, converted);
    if (at + n >= reader->lengthInSamples) resampler.finish(converted);
    if (result.wasOk()) write();
    if (progress && !progress(static_cast<double>(at + n) / static_cast<double>(reader->lengthInSamples))) result = juce::Result::fail("Cancelled.");
  }
  const auto length = out.frames();
  if (!out.close() && result.wasOk()) result = out.status();
  if (result.failed()) {
    target.deleteFile();
    return result;
  }
  take = {};
  take.id = resoniq::newId();
  take.name = name;
  take.wet = {target.getFileName(), 0};
  take.length = length;
  return result;
}

bool placeAudio(resoniq::SessionData& d, const resoniq::Take& take, const juce::String& trackId, std::int64_t start) {
  const auto* on = resoniq::findTrack(d, trackId);
  auto id = trackId;
  if (on == nullptr || on->kind == resoniq::TrackKind::bus) id = resoniq::addTrack(d, resoniq::TrackKind::audio, take.name);
  return id.isNotEmpty() && resoniq::placeTakes(d, id, start, start + take.length, {take}, juce::roundToInt(kEdge * d.sampleRate)).isNotEmpty();
}

bool mayBeShared(const juce::String& licence) {
  // "cco" is how the catalog writes CC0.
  const auto plain = licence.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789");
  return plain == "cc0" || plain == "cco" || plain == "publicdomain" || plain == "ccby" || plain == "ccbysa" || plain == "ccby40" || plain == "ccbysa40";
}

Parcel parcelOf(const resoniq::SessionData& data, const juce::File& rigFiles) {
  Parcel parcel{data, {}};
  Files files{{}, rigFiles};
  for (auto& track : parcel.data.tracks)
    for (auto& clip : track.clips)
      for (auto& take : clip.takes) {
        if (!take.rig.isObject()) continue;
        take.rig = take.rig.clone();  // the session has the other one
        pack(take.rig, {}, files);
      }
  for (auto& [name, asset] : files.byName) parcel.assets.push_back(asset);
  return parcel;
}

juce::String listOf(const std::vector<resoniq::CapsuleAsset>& assets, int most) {
  juce::StringArray names;
  for (const auto& a : assets) names.addIfNotAlreadyThere(a.name);
  if (const int more = names.size() - most; more > 0) {
    names.removeRange(most, more);
    return names.joinIntoString(", ") + " and " + juce::String(more) + " more";
  }
  return names.size() < 2 ? names.joinIntoString({}) : names.joinIntoString(", ", 0, names.size() - 1) + " and " + names[names.size() - 1];
}

}  // namespace t3k::ui::track
