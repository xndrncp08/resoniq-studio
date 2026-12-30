// The shape of every recording in the session: the loudest sample of each
// short stretch, read off the disk on a thread of its own and kept.
//
// A recording that is still being written is read again and again until
// release() or a new session; what is there so far can be drawn at any time.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace t3k::ui::track {

class Waveforms : private juce::Thread, private juce::AsyncUpdater {
public:
  static constexpr int kStep = 64;  // samples to a peak

  class Shape {
  public:
    // The loudest sample from `start` to `end`, 0 outside the file or where it
    // has not been read yet. Any thread.
    float peak(std::int64_t start, std::int64_t end) const;
    std::int64_t length() const { return length_.load(); }  // samples read so far
    bool isWhole() const { return whole_.load(); }

  private:
    friend class Waveforms;
    static constexpr int kCoarse = 32;  // peaks to a coarse one
    void add(const std::vector<float>& peaks, std::int64_t length);

    juce::CriticalSection lock_;
    std::vector<float> fine_, coarse_;
    std::atomic<std::int64_t> length_{0};
    std::atomic<bool> whole_{false}, growing_{false};
  };

  Waveforms();
  ~Waveforms() override;

  // Never null. Starts to read the file the first time it is asked for.
  std::shared_ptr<const Shape> get(const juce::File&, bool growing = false);
  // Forgets the files that `keep` does not hold.
  void keepOnly(const juce::Array<juce::File>& keep);

  std::function<void()> onRead;  // message thread: there is more to draw

private:
  void run() override;
  bool read(const juce::File&, Shape&);  // true if there was more in it
  void handleAsyncUpdate() override {
    if (onRead) onRead();
  }

  juce::CriticalSection lock_;
  std::map<juce::String, std::shared_ptr<Shape>> shapes_;
};

}  // namespace t3k::ui::track
