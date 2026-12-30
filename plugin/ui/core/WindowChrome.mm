#include "WindowChrome.h"

#import <AppKit/AppKit.h>

namespace t3k::ui {

void tintTitleBar(juce::ComponentPeer& peer, juce::Colour colour) {
  NSWindow* window = [(__bridge NSView*)peer.getNativeHandle() window];
  if (window == nil) return;
  window.titlebarAppearsTransparent = YES;
  window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  window.backgroundColor = [NSColor colorWithSRGBRed:colour.getFloatRed() green:colour.getFloatGreen() blue:colour.getFloatBlue() alpha:1.0];
}

bool reducedMotion() { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]; }

}  // namespace t3k::ui
