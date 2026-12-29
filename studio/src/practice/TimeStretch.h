// Reads a recording at any speed and pitch. Runs on the player's own thread.
//
// First the source is resampled, which changes pitch and duration together
// and also converts the file's rate to the device's. Then the duration is put
// right in the time domain: the resampled sound plays on untouched until it is
// ahead of or behind its place, and then jumps to a spot that continues the
// waveform (after WSOLA: Verhelst and Hermans, 1993). It waits for a steady
// spot and avoids any jump that would repeat, skip or blur an attack.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace resoniq {

class TimeStretch {
public:
  // Fills both channels with source frames from `start` on. Asked for frames
  // outside the recording, it must write silence.
  using Reader = std::function<void(std::int64_t start, int count, float* left, float* right)>;

  // rateRatio: file rate / device rate.
  void prepare(double deviceRate, Reader);
  void configure(double speed, double semitones, double rateRatio);

  void start(double sourceFrame);  // from silence
  void jump(double sourceFrame);   // a short crossfade from where it was going
  void render(float* left, float* right, int frames);

private:
  // A stretch of a long signal, moved along as it is needed.
  struct Window {
    std::vector<float> left, right;
    std::int64_t begin{0};
    int filled{0};
    void need(std::int64_t from, std::int64_t to, int keepBehind, const Reader& produce);
    const float* l(std::int64_t at) const { return left.data() + (at - begin); }
    const float* r(std::int64_t at) const { return right.data() + (at - begin); }
  };

  void resample(std::int64_t start, int count, float* left, float* right);
  void needOutput(std::int64_t from, std::int64_t to);
  void plain(float* left, float* right, int frames);
  void spliceTo(std::int64_t position, int length);
  void considerSplice();
  double target() const { return origin + static_cast<double>(rendered) * stretch; }

  Reader reader;
  double sampleRate{48000.0};
  double ratio{1.0};    // source frames per resampled frame
  double stretch{1.0};  // resampled frames per output frame
  std::vector<float> kernel;
  double kernelScale{1.0}, kernelReach{0.0};  // table steps per source frame; source frames either side
  Window source, output;  // `output` holds resampled frames, before the stretch

  double origin{0.0};         // resampled frame of the first rendered one
  std::int64_t rendered{0};   // since then
  std::int64_t next{0};       // resampled frame that plays next
  int untilCheck{0};
  std::vector<float> tailLeft, tailRight;  // the sound being left, during a splice
  int spliceLength{0}, spliceDone{0};
  float spliceSimilarity{1.0f};
  std::vector<float> guide, energy;
  std::vector<bool> attack;
};

}  // namespace resoniq
