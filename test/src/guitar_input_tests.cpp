#include <gtest/gtest.h>

#include "GuitarInput.h"

using namespace t3k;

TEST(GuitarInputTest, TheGx1StartsOnItsDryChannel) {
  EXPECT_EQ(guitar_input::channel("GX-1", 4), 2);
  EXPECT_EQ(guitar_input::channel("GX-1 (2)", 4), 2);
  EXPECT_EQ(guitar_input::name("GX-1", 4, 0, "Input 1"), "Effects L");
  EXPECT_EQ(guitar_input::name("GX-1", 4, 2, "Input 3"), "Dry L");
}

TEST(GuitarInputTest, EverythingElseStartsOnItsFirst) {
  // The generic driver's GX-1 has two inputs, and which they are is not known.
  EXPECT_EQ(guitar_input::channel("GX-1", 2), 0);
  for (const char* other : {"GX-10", "GX-100", "Scarlett 2i2 USB", "MacBook Air Microphone", ""}) {
    EXPECT_EQ(guitar_input::channel(other, 4), 0) << other;
    EXPECT_EQ(guitar_input::name(other, 4, 2, "Input 3"), "Input 3") << other;
  }
}
