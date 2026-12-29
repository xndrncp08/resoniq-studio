// Layout helpers and platform flags shared by every view. Where things go in
// the window is core/Workspace.h.
#pragma once

#include <cmath>

#include <juce_core/system/juce_TargetPlatform.h>

namespace t3k::ui::design {

// Pixel snapping the way Blink does it: half away from zero, so a control
// centred at 10.5 lands on 11. juce::roundToInt rounds half to even (10.5
// gives 10), which is one pixel off for every odd centring gap.
inline int snap(float v) { return static_cast<int>(std::lround(v)); }

// Platform flags, known at compile time. kCoarsePointer is a touch
// platform (no hover, ever); it fixes the hint copy and seeds
// Services::pointer, which on a desktop build follows the input that
// arrives instead (a Windows or Linux tablet). T3K_UI_COARSE_POINTER
// overrides it for a touch build on a desktop.
#if JUCE_IOS
inline constexpr bool kIos = true;
#else
inline constexpr bool kIos = false;
#endif

#if defined(T3K_UI_COARSE_POINTER)
inline constexpr bool kCoarsePointer = T3K_UI_COARSE_POINTER;
#elif JUCE_IOS || JUCE_ANDROID
inline constexpr bool kCoarsePointer = true;
#else
inline constexpr bool kCoarsePointer = false;
#endif

#if JUCE_MAC || JUCE_IOS
inline constexpr bool kAppleModifierGlyphs = true;
#else
inline constexpr bool kAppleModifierGlyphs = false;
#endif

}  // namespace t3k::ui::design
