// Which stretch of the song is on screen, and the grid drawn over it. Zooming
// here has nothing to do with the zoom of the window.
//
// x is in points from the left edge of the lanes; positions are samples at the
// session's rate.
#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>

#include "studio/Transport.h"

namespace t3k::ui::track {

class Timeline {
public:
  // shortcut: no closer than one peak of Waveforms to a point; draw from the
  // samples themselves if anyone needs to edit finer than that.
  static constexpr double kClosest = 64.0;
  static constexpr int kLead = 16;  // room before the first bar, past the slant of the heads

  void setWidth(int width);
  void setTempo(resoniq::Tempo tempo, double sampleRate);
  // Where the last clip stops: as far as there is anything to look at.
  void setEnd(std::int64_t end) { end_ = end; }

  int width() const { return width_; }
  double sampleRate() const { return rate_; }
  double samplesPerPoint() const { return scale_; }
  double x(double position) const { return (position - left_) / scale_; }
  std::int64_t at(double x) const { return static_cast<std::int64_t>(std::llround(left_ + x * scale_)); }
  std::int64_t left() const { return at(0); }
  std::int64_t right() const { return at(width_); }

  void zoomBy(double factor, double aroundX);  // over 1 is closer
  void scrollBy(double points);
  void show(std::int64_t start, std::int64_t end);  // the whole of it
  void showAll();
  // Turns the page when `position` has left it. True if it did.
  bool follow(std::int64_t position);

  double beat() const { return tempo_.samplesPerBeat(rate_); }
  double bar() const { return beat() * tempo_.beatsPerBar; }
  int beatsPerBar() const { return tempo_.beatsPerBar; }
  // The finest lines with `apart` points between them: a power of two of bars
  // or of a beat.
  double step(double apart) const;
  double snapStep() const { return step(9.0); }
  std::int64_t snapped(std::int64_t position) const;

  // "3.2", or "3" on the bar.
  juce::String label(double position) const;

private:
  void place(double left);

  resoniq::Tempo tempo_;
  double rate_ = 48000.0, left_ = 0.0, scale_ = 800.0;
  std::int64_t end_ = 0;
  int width_ = 0;
};

}  // namespace t3k::ui::track
