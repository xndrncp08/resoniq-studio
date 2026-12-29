// Sample-rate conversion for files: a windowed sinc evaluated exactly at every
// output sample. Flat to 0.9 of the lower rate's half, and more than 100 dB
// down from there on up, so nothing folds back. Not for the audio thread.
#pragma once

#include <vector>

namespace resoniq::rec {

class Resampler {
public:
  Resampler(double fromRate, double toRate, int numChannels);

  // Takes n samples per channel and appends what they complete to `out`, which
  // has one vector per channel. There is no delay to make up for.
  void process(const float* const* in, int n, std::vector<std::vector<float>>& out);
  // After the last input: appends the rest.
  void finish(std::vector<std::vector<float>>& out);

  static long long lengthAfter(long long frames, double fromRate, double toRate);

private:
  int up{1}, down{1};  // the rates' ratio in lowest terms
  int half{0}, taps{0};
  std::vector<float> filters;  // `taps` for each of `up` positions between two input samples
  std::vector<std::vector<float>> history;
  long long historyStart{0};  // input sample that history[c][0] holds
  long long taken{0}, made{0};
};

}  // namespace resoniq::rec
