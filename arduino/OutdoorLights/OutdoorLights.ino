#include <FastLED.h>

/*
  =======================
  FastLED Outdoor Christmas Lights
  =======================
  Runs the same pattern on several LED strips at once. Every strip has its
  own data pin and its own LED count, and each pattern stretches itself to
  the length of the strip it is drawing on.

  --- HOW TO CHANGE THINGS (all at the bottom of this file) ---
  - Strips:   one ADD_STRIP(pin, ledCount, colorOrder, skippedLeds) line per strip in setup().
              skippedLeds = how many LEDs at the start stay off (0 = none).
  - Patterns: one line per pattern in the 'patterns' list.
  Put // in front of a line to switch that strip or pattern off.

  --- SHORT NOTES ---
  - ADD_STRIP:          one strip = pin, LED count, color order, LEDs to skip.
  - patterns list:      one pattern per line, Christmas ones first.
  - ledTest:            LED count check. White, every 25th LED green.
  - rgbTest:            color order check. Dark, then red, green, blue.
  - STARTUP_DELAY_MS:   all lights stay off this long at power-up.
  - STARTUP_CLEAR_LEDS: "off" is sent to this many LEDs per pin at power-up.

  --- CURRENT SETUP (two Arduinos, one per side of the house) ---
  Upload once per side. Switch on only that side's lines in setup() and
  set STARTUP_DELAY_MS for that side.
  Right side (PC power supply):
    STARTUP_DELAY_MS 0
    ADD_STRIP(2, 173, RBG, 0);   garage door
  Left side (power adapter):
    STARTUP_DELAY_MS 5500
    ADD_STRIP(2, 110, RBG, 10);  office window
    ADD_STRIP(3, 100, GRB, 0);   the 3 circular LED arches
  The 5500 is the start-up delay between the two sides: the PC power supply
  on the right side starts faster than the power adapter.
  Both sides use pin 2, so never switch on the right-side and left-side
  lines together.

  --- MEMORY ---
  Each LED uses 3 bytes of RAM and an Arduino Nano only has 2048 bytes.
  Keep the LED count of all strips together under about 400 (skipped LEDs
  count too). If the IDE
  prints "Low memory available" after a compile, remove some LEDs.

  --- PINS ---
  Avoid pins 0 and 1 on a Nano. They are the USB serial pins, so LEDs wired
  there flicker during every upload.
*/

// =======================
// Settings
// =======================

#define LED_TYPE           WS2811
#define BRIGHTNESS         255
#define FRAMES_PER_SECOND  120
#define PATTERN_SECONDS    20    // how long each pattern runs before the next one
#define PALETTE_SECONDS    20    // how often the palette-based patterns get new colors
#define STARTUP_DELAY_MS   0     // all lights stay off this long at power-up (1000 = 1 second); right side 0, left side 5500
#define HUE_STEP_MS        20    // how often the shared base color moves one step
#define STARTUP_CLEAR_LEDS 500   // LEDs switched off on every pin at power-up, even past the strip's count

// The part of a strip that the patterns draw on: everything after the
// skipped LEDs. ADD_STRIP links one of these into a list per strip.
struct PatternArea {
  CRGB*        leds;
  uint16_t     numLeds;
  PatternArea* next;
};
PatternArea* firstPatternArea = nullptr;

// Adds one LED strip. Use it only inside setup(), one line per strip.
//   dataPin     - the pin the strip's data wire is on
//   ledCount    - how many LEDs are on that pin in total
//   colorOrder  - GRB or RGB
//   skippedLeds - how many LEDs at the start stay off. Patterns start on the
//                 LED after them. Use 0 to light the whole strip.
#define ADD_STRIP(dataPin, ledCount, colorOrder, skippedLeds)                   \
  do {                                                                          \
    static_assert((ledCount) > 0, "ADD_STRIP: LED count must be at least 1");   \
    static_assert((skippedLeds) >= 0 && (skippedLeds) < (ledCount),             \
                  "ADD_STRIP: skipped LEDs must be 0 or more, and less than the LED count"); \
    static CRGB stripLeds[ledCount];                                            \
    static PatternArea patternArea = { stripLeds + (skippedLeds),               \
                                       (ledCount) - (skippedLeds),              \
                                       nullptr };                               \
    FastLED.addLeds<LED_TYPE, dataPin, colorOrder>(stripLeds, ledCount)         \
           .setCorrection(TypicalLEDStrip);                                     \
    patternArea.next = firstPatternArea;                                        \
    firstPatternArea = &patternArea;                                            \
  } while (0)

// =======================
// Shared animation state
// =======================
// Every strip reads the same values, so all strips stay in step.

CRGBPalette16 currentPalette;
TBlendType    currentBlending = NOBLEND;
uint8_t       gHue = 0;          // rotating base color used by many patterns
uint32_t      gFrameNumber = 0;  // counts drawn frames; moving patterns derive their position from it
uint8_t       currentPatternIndex = 0;

// =======================
// Palettes
// =======================

const TProgmemPalette16 greenGrayBluePalette_p PROGMEM = {
  CRGB::Green, CRGB::Gray,  CRGB::Blue,  CRGB::Black,
  CRGB::Green, CRGB::Gray,  CRGB::Blue,  CRGB::Black,
  CRGB::Green, CRGB::Green, CRGB::Gray,  CRGB::Gray,
  CRGB::Blue,  CRGB::Blue,  CRGB::Black, CRGB::Black
};

void loadRainbowStripePalette() { currentPalette = RainbowStripeColors_p; }
void loadCloudPalette()         { currentPalette = CloudColors_p; }
void loadPartyPalette()         { currentPalette = PartyColors_p; }
void loadGreenGrayBluePalette() { currentPalette = greenGrayBluePalette_p; }

void loadBlackAndWhiteStripedPalette() {
  fill_solid(currentPalette, 16, CRGB::Black);
  currentPalette[0]  = CRGB::White;
  currentPalette[4]  = CRGB::White;
  currentPalette[8]  = CRGB::White;
  currentPalette[12] = CRGB::White;
}

void loadPurpleAndGreenPalette() {
  CRGB purple = CHSV(HUE_PURPLE, 255, 255);
  CRGB green  = CHSV(HUE_GREEN, 255, 255);
  CRGB black  = CRGB::Black;
  currentPalette = CRGBPalette16(
    green,  green,  black,  black,
    purple, purple, black,  black,
    green,  green,  black,  black,
    purple, purple, black,  black
  );
}

// A palette choice is a palette plus how its colors are blended.
struct PaletteChoice {
  void (*loadPalette)();
  TBlendType blending;
};

// Put // in front of a line to stop using that palette choice.
const PaletteChoice paletteChoices[] = {
  { loadRainbowStripePalette,        NOBLEND     },
  { loadRainbowStripePalette,        LINEARBLEND },
  { loadPurpleAndGreenPalette,       LINEARBLEND },
  { loadBlackAndWhiteStripedPalette, NOBLEND     },
  { loadBlackAndWhiteStripedPalette, LINEARBLEND },
  { loadCloudPalette,                LINEARBLEND },
  { loadPartyPalette,                LINEARBLEND },
  { loadGreenGrayBluePalette,        NOBLEND     },
  { loadGreenGrayBluePalette,        LINEARBLEND },
};
const uint8_t NUM_PALETTE_CHOICES = sizeof(paletteChoices) / sizeof(paletteChoices[0]);
static_assert(NUM_PALETTE_CHOICES > 0, "Keep at least one line in the 'paletteChoices' list");

void usePaletteChoice(uint8_t choiceIndex) {
  const PaletteChoice& choice = paletteChoices[choiceIndex % NUM_PALETTE_CHOICES];
  choice.loadPalette();
  currentBlending = choice.blending;
}

void useRandomPaletteChoice() {
  usePaletteChoice(random8(NUM_PALETTE_CHOICES));
}

// =======================
// Patterns
// =======================
// Every pattern draws ONE strip: 'leds' is that strip and 'numLeds' is its
// length. The main loop calls the active pattern once per strip, so a
// pattern must never assume a fixed LED count or keep its own position
// counter. Moving patterns take their position from gFrameNumber instead.

// FastLED's built-in rainbow generator
void rainbow(CRGB* leds, uint16_t numLeds) {
  fill_rainbow(leds, numLeds, gHue, 7);
}

// Adds a random white sparkle now and then
void addGlitter(CRGB* leds, uint16_t numLeds, fract8 chanceOfGlitter) {
  if (random8() < chanceOfGlitter) {
    leds[random16(numLeds)] += CRGB::White;
  }
}

// Rainbow plus random sparkly glitter
void rainbowWithGlitter(CRGB* leds, uint16_t numLeds) {
  rainbow(leds, numLeds);
  addGlitter(leds, numLeds, 80);
}

// Random colored speckles that blink in and fade smoothly
void confetti(CRGB* leds, uint16_t numLeds) {
  fadeToBlackBy(leds, numLeds, 10);
  leds[random16(numLeds)] += CHSV(gHue + random8(64), 200, 255);
}

// A colored dot sweeping back and forth, with fading trails
void sinelon(CRGB* leds, uint16_t numLeds) {
  fadeToBlackBy(leds, numLeds, 20);
  uint16_t dotPosition = beatsin16(13, 0, numLeds - 1);
  leds[dotPosition] += CHSV(gHue, 255, 192);
}

// Eight colored dots, weaving in and out of sync with each other
void juggle(CRGB* leds, uint16_t numLeds) {
  const uint8_t numDots = 8;
  fadeToBlackBy(leds, numLeds, 20);
  uint8_t dotHue = 0;
  for (uint8_t dot = 0; dot < numDots; dot++) {
    leds[beatsin16(dot + 7, 0, numLeds - 1)] |= CHSV(dotHue, 200, 255);
    dotHue += 32;
  }
}

// Colored stripes pulsing at a fixed beats-per-minute
void bpm(CRGB* leds, uint16_t numLeds) {
  const uint8_t beatsPerMinute = 62;
  uint8_t beat = beatsin8(beatsPerMinute, 64, 255);
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = ColorFromPalette(PartyColors_p, gHue + (i * 2), beat - gHue + (i * 10));
  }
}

// The current palette scrolling along the strip
void paletteCycle(CRGB* leds, uint16_t numLeds) {
  uint8_t colorIndex = (uint8_t)gFrameNumber;
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = ColorFromPalette(currentPalette, colorIndex, 255, currentBlending);
    colorIndex += 3;
  }
}

// A tight rainbow that chases along the strip
void rainbowChase(CRGB* leds, uint16_t numLeds) {
  uint8_t startHue = (uint8_t)gFrameNumber;
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = CHSV((startHue + i * 8) % 255, 255, 255);
  }
}

// One lit pixel bouncing end to end, changing color at every turn
void colorWipe(CRGB* leds, uint16_t numLeds) {
  static const CRGB wipeColors[] = { CRGB::Green, CRGB::White, CRGB::Red };
  const uint8_t numWipeColors = sizeof(wipeColors) / sizeof(wipeColors[0]);

  uint32_t sweepNumber = gFrameNumber / numLeds;
  uint16_t stepInSweep = gFrameNumber % numLeds;
  bool movingForward = (sweepNumber % 2 == 0);
  uint16_t pixelPosition = movingForward ? stepInSweep : (numLeds - 1 - stepInSweep);

  fill_solid(leds, numLeds, CRGB::Black);
  leds[pixelPosition] = wipeColors[sweepNumber % numWipeColors];
}

// Three slow waves added together to shift a rainbow back and forth
void colorWaves(CRGB* leds, uint16_t numLeds) {
  uint16_t waveSum = beatsin8(9, 0, 255) + beatsin8(7, 0, 255) + beatsin8(5, 0, 255);
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = CHSV((waveSum + i * 8) % 255, 255, 255);
  }
}

// A short rainbow meteor running along the strip with a fading tail
void meteorRain(CRGB* leds, uint16_t numLeds) {
  const uint8_t meteorLength = 10;
  fadeToBlackBy(leds, numLeds, 64);
  uint16_t headPosition = gFrameNumber % numLeds;
  uint8_t baseHue = (uint8_t)(gFrameNumber * 2);
  for (uint8_t i = 0; i < meteorLength; i++) {
    leds[(headPosition + i) % numLeds] = CHSV(baseHue + i * 16, 255, 255);
  }
}

// Random bursts in the current palette colors that fade out
void paletteFireworks(CRGB* leds, uint16_t numLeds) {
  const uint8_t chanceOfBurst = 40;
  fadeToBlackBy(leds, numLeds, 18);
  if (random8() < chanceOfBurst) {
    uint16_t burstPosition = random16(numLeds);
    leds[burstPosition] = ColorFromPalette(currentPalette, random8(), 255, currentBlending);
    if (burstPosition > 0)           leds[burstPosition - 1] += leds[burstPosition];
    if (burstPosition < numLeds - 1) leds[burstPosition + 1] += leds[burstPosition];
  }
}

// Wide rainbow bands drifting along the strip
void movingRainbowBands(CRGB* leds, uint16_t numLeds) {
  const uint8_t slowdown = 4;    // bigger = slower drift
  const uint8_t bandScale = 30;  // bigger = narrower bands
  uint8_t timeOffset = millis() / slowdown;
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = CHSV(sin8(i * bandScale + timeOffset), 255, 255);
  }
}

// The current palette swaying back and forth
void paletteBlendWaves(CRGB* leds, uint16_t numLeds) {
  uint8_t wave = beatsin8(7, 0, 255);
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = ColorFromPalette(currentPalette, wave + i * 8, 255, currentBlending);
  }
}

// Four rainbow dots sweeping at different speeds, with fading trails
void sinelonRainbow(CRGB* leds, uint16_t numLeds) {
  const uint8_t numExtraDots = 3;
  fadeToBlackBy(leds, numLeds, 20);
  leds[beatsin16(13, 0, numLeds - 1)] = CHSV(gHue, 255, 255);
  for (uint8_t dot = 0; dot < numExtraDots; dot++) {
    leds[beatsin16(7 + dot * 2, 0, numLeds - 1)] = CHSV(gHue + dot * 85, 255, 255);
  }
}

// -----------------------
// Christmas patterns
// -----------------------

// Colors shared by the Christmas patterns. Add a color here and every
// pattern that uses the list picks it up.
const CRGB festiveColors[] = {
  CRGB::Red,
  CRGB::Green,
  CRGB(255, 150, 0),  // gold
  CRGB::Blue,
  CRGB::White,
};
const uint8_t NUM_FESTIVE_COLORS = sizeof(festiveColors) / sizeof(festiveColors[0]);
static_assert(NUM_FESTIVE_COLORS > 0, "Keep at least one color in 'festiveColors'");

// Red and white stripes scrolling along the strip
void candyCane(CRGB* leds, uint16_t numLeds) {
  const uint8_t stripeWidth = 6;
  const uint8_t framesPerStep = 4;  // bigger = slower scroll
  const uint8_t repeatLength = 2 * stripeWidth;
  uint8_t scrollOffset = (gFrameNumber / framesPerStep) % repeatLength;
  for (uint16_t i = 0; i < numLeds; i++) {
    bool isRedStripe = ((i + scrollOffset) / stripeWidth) % 2 == 0;
    leds[i] = isRedStripe ? CRGB::Red : CRGB::White;
  }
}

// Old-fashioned colored bulbs with gaps between them, slowly swapping colors
void classicBulbs(CRGB* leds, uint16_t numLeds) {
  const uint8_t bulbSpacing = 3;      // one lit LED, then dark LEDs up to the next bulb
  const uint16_t msPerColorStep = 400;
  uint8_t colorStep = (millis() / msPerColorStep) % NUM_FESTIVE_COLORS;
  for (uint16_t i = 0; i < numLeds; i++) {
    bool isBulb = (i % bulbSpacing == 0);
    leds[i] = isBulb ? festiveColors[(i / bulbSpacing + colorStep) % NUM_FESTIVE_COLORS]
                     : CRGB(CRGB::Black);
  }
}

// Every LED fades in and out on its own schedule, like twinkling string lights
void christmasTwinkle(CRGB* leds, uint16_t numLeds) {
  const uint8_t numTwinkleSpeeds = 3;
  // One clock position per speed, worked out once per strip instead of once per LED
  uint8_t clockBySpeed[numTwinkleSpeeds];
  uint32_t baseClock = millis() / 4;
  for (uint8_t speed = 0; speed < numTwinkleSpeeds; speed++) {
    clockBySpeed[speed] = (uint8_t)((baseClock * (speed + 2)) >> 2);
  }

  for (uint16_t i = 0; i < numLeds; i++) {
    // A fixed scrambled number per LED decides its color, speed, and start time
    uint16_t ledSeed = i * 2053u + 13849u;
    ledSeed ^= ledSeed >> 7;
    uint8_t startOffset = ledSeed & 0xFF;
    uint8_t seedHigh = ledSeed >> 8;

    uint8_t wave = cubicwave8(clockBySpeed[seedHigh % numTwinkleSpeeds] + startOffset);
    uint8_t aboveHalf = qsub8(wave, 128);          // dark for half of every cycle
    uint8_t brightness = qadd8(aboveHalf, aboveHalf);

    CRGB color = festiveColors[(seedHigh / numTwinkleSpeeds) % NUM_FESTIVE_COLORS];
    leds[i] = color.nscale8(brightness);
  }
}

// Icy blue background with bright white sparkles that melt back into it
void snowSparkle(CRGB* leds, uint16_t numLeds) {
  const CRGB frostColor = CRGB(8, 12, 40);
  const uint8_t meltSpeed = 48;       // bigger = sparkles fade faster
  const uint8_t chanceOfSparkle = 110;
  const uint8_t ledsPerSparkleTry = 64;

  for (uint16_t i = 0; i < numLeds; i++) {
    nblend(leds[i], frostColor, meltSpeed);
  }
  uint8_t sparkleTries = 1 + numLeds / ledsPerSparkleTry;  // longer strips get more sparkles
  for (uint8_t attempt = 0; attempt < sparkleTries; attempt++) {
    if (random8() < chanceOfSparkle) {
      leds[random16(numLeds)] = CRGB::White;
    }
  }
}

// Snowflakes drifting along the strip at different speeds, with soft tails
void snowfall(CRGB* leds, uint16_t numLeds) {
  const uint8_t numFlakes = 6;
  const uint8_t slowdown = 8;  // bigger = slower flakes
  const CRGB flakeColor = CRGB(200, 220, 255);

  fadeToBlackBy(leds, numLeds, 40);
  for (uint8_t flake = 0; flake < numFlakes; flake++) {
    uint32_t distanceTravelled = gFrameNumber * (uint32_t)(flake + 2) / slowdown;
    uint16_t startPosition = (uint32_t)flake * numLeds / numFlakes;
    leds[(distanceTravelled + startPosition) % numLeds] = flakeColor;
  }
}

// Alternating groups of red and green that slowly trade places
void redGreenFade(CRGB* leds, uint16_t numLeds) {
  const uint8_t groupSize = 3;
  const uint8_t fadesPerMinute = 10;
  uint8_t fadeAmount = beatsin8(fadesPerMinute, 0, 255);
  CRGB evenGroupColor = blend(CRGB(CRGB::Red), CRGB(CRGB::Green), fadeAmount);
  CRGB oddGroupColor  = blend(CRGB(CRGB::Green), CRGB(CRGB::Red), fadeAmount);
  for (uint16_t i = 0; i < numLeds; i++) {
    bool isEvenGroup = (i / groupSize) % 2 == 0;
    leds[i] = isEvenGroup ? evenGroupColor : oddGroupColor;
  }
}

// Flickering fireplace glow in reds, oranges, and yellows
void fireGlow(CRGB* leds, uint16_t numLeds) {
  const uint8_t flameScale = 40;  // bigger = smaller flames
  const uint8_t cooling = 30;     // bigger = more dark red, less yellow
  uint16_t flicker = millis() / 3;
  for (uint16_t i = 0; i < numLeds; i++) {
    uint8_t heat = qsub8(inoise8(i * flameScale, flicker), cooling);
    leds[i] = HeatColor(heat);
  }
}

// Slow northern-lights glow in greens, blues, and purples with dark gaps
void aurora(CRGB* leds, uint16_t numLeds) {
  const uint8_t firstHue = 90;    // green
  const uint8_t hueRange = 120;   // reaches through blue into purple
  const uint8_t darkCutoff = 70;  // bigger = more dark gaps
  uint16_t drift = millis() / 12;
  for (uint16_t i = 0; i < numLeds; i++) {
    uint8_t hue = firstHue + scale8(inoise8(i * 18, drift), hueRange);
    uint8_t aboveCutoff = qsub8(inoise8(i * 30 + 5000, drift * 2), darkCutoff);
    leds[i] = CHSV(hue, 255, qadd8(aboveCutoff, aboveCutoff));
  }
}

// The strip fills up with one Christmas color after another
void festiveFill(CRGB* leds, uint16_t numLeds) {
  uint32_t fillNumber = gFrameNumber / numLeds;
  uint16_t lastFilledLed = gFrameNumber % numLeds;
  CRGB fillColor     = festiveColors[fillNumber % NUM_FESTIVE_COLORS];
  CRGB previousColor = festiveColors[(fillNumber + NUM_FESTIVE_COLORS - 1) % NUM_FESTIVE_COLORS];
  for (uint16_t i = 0; i < numLeds; i++) {
    leds[i] = (i <= lastFilledLed) ? fillColor : previousColor;
  }
}

// Colored rings spreading out from random spots, like drops in water
void ripple(CRGB* leds, uint16_t numLeds) {
  const uint8_t framesPerRipple = 48;
  const uint8_t dimmingPerFrame = 255 / framesPerRipple;
  const uint16_t scatterMultiplier = 40503;  // spreads ripple numbers across the strip
  const uint8_t hueStepPerRipple = 67;

  fadeToBlackBy(leds, numLeds, 30);
  // The ripple number decides the center and color, so every frame of one ripple agrees
  uint32_t rippleNumber = gFrameNumber / framesPerRipple;
  uint8_t radius = gFrameNumber % framesPerRipple;
  uint16_t center = (uint16_t)(rippleNumber * scatterMultiplier) % numLeds;
  CHSV ringColor((uint8_t)(rippleNumber * hueStepPerRipple), 255, 255 - radius * dimmingPerFrame);

  if ((uint32_t)center + radius < numLeds) leds[center + radius] = ringColor;
  if (center >= radius)                    leds[center - radius] = ringColor;
}

// -----------------------
// Test pattern
// -----------------------

// Wiring and LED-count check. Every LED goes off, then every LED up to the
// strip's LED count goes on white, with every 25th LED green so the length
// is easy to count (green = LED 25, 50, 75, ...). It repeats over and over.
// At power-up the sketch has already sent "off" to STARTUP_CLEAR_LEDS LEDs, so:
// - dark LEDs after the lit block -> the count in ADD_STRIP is too low
// - lit block reaches the very end -> the count is right, or too high
void ledTest(CRGB* leds, uint16_t numLeds) {
  const uint16_t offMilliseconds = 1000;
  const uint16_t onMilliseconds = 3000;
  const uint8_t markerSpacing = 25;            // every 25th LED gets the marker color
  const CRGB testColor = CRGB(128, 128, 128);  // half-bright white; use CRGB::White for full power
  const CRGB markerColor = CRGB(0, 200, 0);    // green

  uint16_t timeInCycle = millis() % ((uint32_t)offMilliseconds + onMilliseconds);
  bool isOnPhase = (timeInCycle >= offMilliseconds);
  if (!isOnPhase) {
    fill_solid(leds, numLeds, CRGB::Black);
    return;
  }
  for (uint16_t i = 0; i < numLeds; i++) {
    uint16_t ledNumber = i + 1;  // counting from 1, the way you count LEDs by hand
    leds[i] = (ledNumber % markerSpacing == 0) ? markerColor : testColor;
  }
}

// Color order check. Every LED goes dark, then red, then green, then blue,
// over and over. The dark step shows where the sequence starts.
// If the colors come out wrong: set the color order in ADD_STRIP to RGB, run
// this test, and note the three colors you see after the dark step. Their
// first letters are the color order to use (green, red, blue -> GRB).
void rgbTest(CRGB* leds, uint16_t numLeds) {
  const uint16_t millisecondsPerStep = 2000;
  const CRGB fullGreen = CRGB(0, 255, 0);  // CRGB::Green is only half-bright
  const CRGB testSteps[] = { CRGB::Black, CRGB::Red, fullGreen, CRGB::Blue };
  const uint8_t testStepCount = sizeof(testSteps) / sizeof(testSteps[0]);

  uint8_t stepIndex = (millis() / millisecondsPerStep) % testStepCount;
  fill_solid(leds, numLeds, testSteps[stepIndex]);
}

// =======================
// WHAT RUNS: patterns
// =======================
// One line per pattern. Put // in front of a line to switch it off.
// To add a pattern, write its function above and add one line here.

typedef void (*PatternFn)(CRGB* leds, uint16_t numLeds);

const PatternFn patterns[] = {
  //rgbTest,              // color order check: dark, red, green, blue; put // in front once the colors are right
  //ledTest,            // wiring and LED-count check; put // in front once the strips are verified
  //Christmas patterns
  candyCane,
  //classicBulbs,
  //christmasTwinkle,
  snowSparkle,
  snowfall,
  redGreenFade,
  fireGlow,
  aurora,
  festiveFill,
  ripple,
  //Original patterns
  rainbow,
  rainbowWithGlitter,
  confetti,
  sinelon,
  juggle,
  bpm,
  paletteCycle,
  rainbowChase,
  colorWipe,
  colorWaves,
  meteorRain,
  paletteFireworks,
  movingRainbowBands,
  paletteBlendWaves,
  sinelonRainbow,
};
const uint8_t NUM_PATTERNS = sizeof(patterns) / sizeof(patterns[0]);
static_assert(NUM_PATTERNS > 0, "Keep at least one line in the 'patterns' list");

// =======================
// WHAT RUNS: strips
// =======================

// Sends "off" to STARTUP_CLEAR_LEDS LEDs on every strip pin. The patterns only
// ever send data to a strip's configured count, so without this any LEDs past
// that count keep showing whatever an earlier sketch left on them.
// It needs no extra memory: FastLED repeats the one color down the wire.
void switchOffAllPhysicalLeds() {
  const uint8_t offBrightness = 0;
  for (int stripIndex = 0; stripIndex < FastLED.count(); stripIndex++) {
    FastLED[stripIndex].showColor(CRGB::Black, STARTUP_CLEAR_LEDS, offBrightness);
  }
}

void setup() {
  // One line per strip: ADD_STRIP(data pin, LED count, color order, LEDs to skip at the start)
  // Put // in front of a line to switch that strip off.
  ADD_STRIP(2, 173, RBG, 0);     // right side: garage door
  
  //ADD_STRIP(2, 110, RBG, 10);  // left side: office window
  //ADD_STRIP(3, 100, GRB, 0);   // left side: the 3 circular LED arches

  // Everything below must stay after the ADD_STRIP lines.
  switchOffAllPhysicalLeds();  // all lights go dark right away
  delay(STARTUP_DELAY_MS);     // all lights wait here, switched off
  switchOffAllPhysicalLeds();  // again, in case the strip's power came on after the first "off"
  FastLED.setBrightness(BRIGHTNESS);
  usePaletteChoice(0);
}

// =======================
// Main loop
// =======================

// Draws the active pattern on every strip, each at its own length.
// Skipped LEDs are never touched, so they stay off.
void drawActivePatternOnAllStrips() {
  const PatternFn drawPattern = patterns[currentPatternIndex];
  for (const PatternArea* area = firstPatternArea; area != nullptr; area = area->next) {
    drawPattern(area->leds, area->numLeds);
  }
}

void loop() {
  drawActivePatternOnAllStrips();
  FastLED.show();
  FastLED.delay(1000 / FRAMES_PER_SECOND);
  gFrameNumber++;

  EVERY_N_MILLISECONDS(HUE_STEP_MS) { gHue++; }
  EVERY_N_SECONDS(PATTERN_SECONDS)  { currentPatternIndex = (currentPatternIndex + 1) % NUM_PATTERNS; }
  EVERY_N_SECONDS(PALETTE_SECONDS)  { useRandomPaletteChoice(); }
}
