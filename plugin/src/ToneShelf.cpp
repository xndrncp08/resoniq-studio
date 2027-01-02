#include "ToneShelf.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <map>
#include <set>

#include "AppData.h"
#include "ChainDomain.h"
#include "NAM/get_dsp.h"
#include "NamEngine.h"
#include "PresetManager.h"
#include "Processor.h"
#include "json.hpp"

namespace {

using Held = ToneShelf::Held;

constexpr juce::int64 kMostBytes = 50 * 1024 * 1024;  // as for a dropped file
constexpr double kLongestCabinet = 1.0;               // seconds; a longer response is a room
constexpr int kMostFiles = 2000;                      // shortcut: of one folder, raise it when someone's library is larger

// `tone` with the capture `modelId` first, which is the one the engine loads.
juce::String withFirst(const juce::var& tone, int modelId, const juce::String& name) {
  auto copy = tone.isObject() ? tone.clone() : juce::var(new juce::DynamicObject());
  juce::var first;
  juce::Array<juce::var> models;
  if (const auto* all = tone["models"].getArray())
    for (const auto& m : *all) {
      if (static_cast<int>(m["id"]) == modelId) first = m;
      else models.add(m);
    }
  if (!first.isObject()) {
    first = new juce::DynamicObject();
    first.getDynamicObject()->setProperty("id", modelId);
    first.getDynamicObject()->setProperty("name", name);
  }
  models.insert(0, first);
  copy.getDynamicObject()->setProperty("models", models);
  return juce::JSON::toString(copy, true);
}

// Goes through every capture the blocks of a saved chain hold, however deep the
// lanes lie, until `visit` says that is enough.
bool eachCapture(const juce::ValueTree& tree, const std::function<bool(const Held&, const juce::var&, const juce::MemoryBlock&)>& visit) {
  if (tree.hasType("ChainBlock")) {
    const auto type = tree["type"].toString();
    const bool cabinet = type.equalsIgnoreCase("ir");
    if (cabinet || type.equalsIgnoreCase("nam")) {
      const auto tone = juce::JSON::parse(tree["toneJson"].toString());
      for (const auto& kept : tree.getChildWithName("ModelCache")) {
        const auto* bytes = kept["data"].getBinaryData();
        if (bytes == nullptr || bytes->isEmpty()) continue;
        Held held;
        held.id = t3k::appdata::contentName(bytes->getData(), bytes->getSize());
        held.cabinet = cabinet;
        held.modelId = kept["modelId"];
        held.title = tone["title"].toString();
        held.gear = tone["gear"].toString();
        if (const auto* models = tone["models"].getArray())
          for (const auto& m : *models)
            if (static_cast<int>(m["id"]) == held.modelId) held.capture = m["name"].toString();
        if (held.title.isEmpty()) held.title = held.capture;
        if (held.title.isNotEmpty() && !visit(held, tone, *bytes)) return false;
      }
    }
  }
  for (const auto& child : tree)
    if (!eachCapture(child, visit)) return false;
  return true;
}

class Shelf : public ToneShelf {
public:
  Shelf(const PresetManager& presets, std::function<juce::ValueTree()> rig) : presets_(presets), rigNow_(std::move(rig)) { formats_.registerBasicFormats(); }

  void look() override { rig_ = rigNow_(); }

  std::vector<Held> list(const juce::StringArray& folders, const std::atomic<bool>& stop) override {
    std::vector<Held> all;
    std::set<juce::String> known;
    const auto add = [&](const std::vector<Held>& found, const juce::String& place) {
      for (auto held : found)
        if (known.insert(held.id).second) {
          held.place = place;
          all.push_back(std::move(held));
        }
    };
    add(in(rig_), {});
    for (const auto& info : presets_.list()) {
      if (stop) return {};
      const auto file = presets_.fileForId(info.id);
      add(remembered(file, [&] { return in(presets_.load(info.id), file); }), info.name);
    }
    for (const auto& path : folders) {
      const juce::File folder(path);
      int left = kMostFiles;
      for (const auto& entry : juce::RangedDirectoryIterator(folder, true)) {
        if (stop) return {};
        const auto file = entry.getFile();
        const bool wav = file.hasFileExtension("wav");
        if ((!wav && !file.hasFileExtension("nam")) || entry.getFileSize() > kMostBytes) continue;
        if (left-- == 0) break;
        add(remembered(file, [&] { return alone(file, wav); }), folder.getFileName());
      }
    }
    return all;
  }

  Contents open(const Held& held) override {
    Contents contents;
    if (held.file != juce::File() && !held.file.hasFileExtension(PresetManager::kFileExtension)) {
      // A file may have been replaced since Atlas indexed it.
      juce::FileInputStream in(held.file);
      juce::MemoryOutputStream bytes;
      if (!in.openedOk() || bytes.writeFromInputStream(in, kMostBytes + 1) <= 0 ||
          t3k::appdata::contentName(bytes.getData(), bytes.getDataSize()) != held.id) return {};
      juce::String error;
      contents.tone = TONE3000Processor::localTone(held.file, bytes, error);
      if (error.isEmpty()) take(contents, bytes.getMemoryBlock());
      return contents;
    }
    const auto from = held.file == juce::File() ? rig_ : t3k::presetfile::read(held.file);
    eachCapture(from, [&](const Held& found, const juce::var& tone, const juce::MemoryBlock& bytes) {
      if (found.id != held.id) return true;
      contents.tone = withFirst(tone, found.modelId, found.capture);
      take(contents, bytes);
      return false;
    });
    return contents;
  }

  resoniq::CaptureFeatures measure(const Held& held, const Contents& contents, const std::atomic<bool>& stop) override {
    resoniq::CaptureFeatures features;
    if (contents.bytes.empty()) {
      features.problem = "It is not where it was.";
      return features;
    }
    if (held.cabinet) {
      juce::AudioBuffer<float> response;
      double rate = 0;
      if (read(contents.bytes.data(), contents.bytes.size(), response, rate)) return resoniq::measureIr(response.getReadPointer(0), response.getNumSamples(), rate);
      features.problem = "It could not be read.";
      return features;
    }
    try {
      std::vector<std::unique_ptr<nam::DSP>> one;
      one.push_back(nam::get_dsp(nlohmann::json::parse(contents.bytes.begin(), contents.bytes.end())));
      NamEngine engine(std::move(one), 1);
      // As good as it can sound, whatever size the rig runs it at.
      engine.setSlimmableSize(1.0);
      engine.prepare(NamEngine::kMaxInstanceBlockSize);
      return resoniq::measureCapture(
          [&](float* samples, int count) {
            if (stop) return;  // the rest runs through in no time, and nobody looks at it
            juce::AudioBuffer<float> block(&samples, 1, count);
            engine.process(block);
          },
          kChainBaseSampleRate, NamEngine::kMaxInstanceBlockSize);
    } catch (const std::exception& e) {
      juce::Logger::writeToLog("[Shelf] " + held.title + ": " + e.what());
      features.problem = "It could not be read.";
      return features;
    }
  }

private:
  static void take(Contents& contents, const juce::MemoryBlock& bytes) {
    contents.bytes.assign(bytes.begin(), bytes.end());
  }

  bool read(const void* data, size_t size, juce::AudioBuffer<float>& into, double& rate) {
    const std::unique_ptr<juce::AudioFormatReader> reader(formats_.createReaderFor(std::make_unique<juce::MemoryInputStream>(data, size, false)));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0 || static_cast<double>(reader->lengthInSamples) > kLongestCabinet * reader->sampleRate) return false;
    into.setSize(1, static_cast<int>(reader->lengthInSamples));
    rate = reader->sampleRate;
    return reader->read(&into, 0, into.getNumSamples(), 0, true, false);
  }

  std::vector<Held> in(const juce::ValueTree& tree, const juce::File& file = {}) {
    std::vector<Held> found;
    eachCapture(tree, [&](Held held, const juce::var&, const juce::MemoryBlock& bytes) {
      juce::AudioBuffer<float> response;
      double rate = 0;
      if (held.cabinet && !read(bytes.getData(), bytes.getSize(), response, rate)) return true;
      held.file = file;
      found.push_back(std::move(held));
      return true;
    });
    return found;
  }

  std::vector<Held> alone(const juce::File& file, bool wav) {
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.isEmpty()) return {};
    juce::AudioBuffer<float> response;
    double rate = 0;
    if (wav && !read(bytes.getData(), bytes.getSize(), response, rate)) return {};
    Held held;
    held.id = t3k::appdata::contentName(bytes.getData(), bytes.getSize());
    held.cabinet = wav;
    held.title = file.getFileNameWithoutExtension();
    held.modelId = TONE3000Processor::localModelId(bytes.getData(), bytes.getSize());
    held.file = file;
    return {held};
  }

  template <typename Read>
  const std::vector<Held>& remembered(const juce::File& file, Read&& read) {
    auto& entry = read_[file.getFullPathName()];
    const auto stamp = std::pair{file.getLastModificationTime().toMilliseconds(), file.getSize()};
    if (entry.first != stamp || stamp.second == 0) entry = {stamp, read()};
    return entry.second;
  }

  const PresetManager presets_;  // its own: the app's is the message thread's
  const std::function<juce::ValueTree()> rigNow_;
  juce::ValueTree rig_;
  juce::AudioFormatManager formats_;
  std::map<juce::String, std::pair<std::pair<juce::int64, juce::int64>, std::vector<Held>>> read_;
};

}  // namespace

std::unique_ptr<ToneShelf> makeToneShelf(const PresetManager& presets, std::function<juce::ValueTree()> rig) {
  return std::make_unique<Shelf>(presets, std::move(rig));
}
