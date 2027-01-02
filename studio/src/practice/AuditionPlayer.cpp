#include "studio/practice/AuditionPlayer.h"

namespace resoniq {

namespace {
constexpr int kEdge = 240;  // samples faded at both ends, so the turn does not click
}

void AuditionPlayer::setVoices(std::vector<Voice> voices) {
  auto next = std::make_unique<Set>();
  if (voices.size() > kMostVoices) voices.resize(kMostVoices);
  std::erase_if(voices, [](const Voice& v) { return v.audio == nullptr || v.audio->getNumChannels() < 1; });
  next->length = voices.empty() ? 0 : std::numeric_limits<int>::max();
  for (const auto& v : voices) next->length = std::min(next->length, v.audio->getNumSamples());
  next->voices = std::move(voices);
  next->serial = sent.load() + 1;
  if (next->length <= 0) playing.store(false);
  place.store(0.0);
  const int serial = next->serial;
  sets.send(std::move(next));
  sent.store(serial);
}

void AuditionPlayer::process(float* const* out, int numChannels, int numSamples) noexcept {
  const bool stale = sent.load() != (set != nullptr ? set->serial : 0);
  if (stale && loudness.value == 0.0f) {
    set = sets.receive();
    gains.fill({0.0f});
    at = 0;
  }
  const float wanted = !stale && playing.load() ? 1.0f : 0.0f;
  if (set == nullptr || set->length <= 0 || (wanted == 0.0f && loudness.value == 0.0f)) {
    loudness.value = 0.0f;
    return;
  }
  const int voice = chosen.load();
  for (int i = 0; i < numSamples; ++i) {
    const float edge = practice::fadeCurve(std::min(1.0f, static_cast<float>(std::min(at, set->length - 1 - at)) / kEdge));
    const float level = loudness.next(wanted, rate) * edge;
    float left = 0.0f, right = 0.0f;
    for (std::size_t v = 0; v < set->voices.size(); ++v) {
      const auto& audio = *set->voices[v].audio;
      const float gain = gains[v].next(static_cast<int>(v) == voice ? set->voices[v].gain : 0.0f, rate) * level;
      if (gain == 0.0f) continue;
      left += gain * audio.getSample(0, at);
      right += gain * audio.getSample(audio.getNumChannels() > 1 ? 1 : 0, at);
    }
    practice::addFrame(out, numChannels, i, left, right);
    if (++at >= set->length) at = 0;
  }
  if (!stale) place.store(static_cast<double>(at) / set->length);
}

}  // namespace resoniq
