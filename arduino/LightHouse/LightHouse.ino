#include <FastLED.h>

/*
  =======================
  Light House
  =======================
  Lights the Christmas village: one LED strip runs through 6 houses and a tree.
  Every house has its own Christmas color. Every 20 seconds one house changes
  color: it dims out, then comes back in a color that no other house has at
  that moment. The houses take turns in a random order: every house changes
  once, then a new random round starts. No house changes twice in a row.
  A house picks a color it has not shown yet when it can, so over time every
  house goes through all the colors.
  The Christmas tree is one white shell, so it shows one color at a time and
  moves through green, red, white and blue. All other LEDs are off.

  --- THE VILLAGE (numbered from right to left, with the colors at power-up) ---
    1. house, far right  12 LEDs  blue
    2. house              6 LEDs  orange
    3. house              6 LEDs  yellow
    4. Christmas tree     6 LEDs  green, red, white, blue, one after another
    5. house              5 LEDs  green
    6. house              5 LEDs  snow white
    7. house, far left    6 LEDs  aqua
  The Nano sits on the left, so the strip starts at number 7 and ends at number 1.

  --- HARDWARE ---
  Arduino Nano (old bootloader), LED data wire on pin D2.
  LEDs: BTF-LIGHTING WS2812B strip (5V, color order GRB). The data wire goes
  into the strip end marked DIN, with the arrows pointing away from the Nano.

  --- HOW TO CHANGE THINGS ---
  - Sections: one line per house in the 'colorSections' list below:
              how many LEDs, the starting color, the effect, and whether it
              changes color. The first line is the house next to the Nano.
              The total LED count is worked out from the list.
  - House colors: CHANGES_COLOR sections change color, KEEPS_COLOR sections
              never do. The colors they pick from are in the 'houseColors'
              list. Keep more colors in it than there are houses, or no
              house can change.
              HOUSE_CHANGE_EVERY_MS = time from one change to the next.
              HOUSE_CHANGE_FADE_MS  = how long a house takes to dim out and
                                      come back in its new color.
  - Effects:  solidColor = the whole section in its color.
              changingTreeColors = the whole section in one color of the
              'treeColors' list, moving on to the next color every
              TREE_COLOR_MS. TREE_FADE_MS = how long each change takes.
  - New color: add one line next to the other colors (red, green, blue numbers).
  - If the colors come out wrong (for example red where green should be),
    change COLOR_ORDER. Common ones are GRB, RGB and RBG.
  - Brightness: BRIGHTNESS is at full. What really holds the lights back is
    MAX_POWER_MILLIAMPS: the village picks the brightest level that never
    goes over it, and then stays at that level.
    400 is for a strip fed through the Nano from USB. If the strip has its own
    5V power supply (2 A or more), set it to 2000 for full brightness.
*/

// =======================
// Settings
// =======================

#define DATA_PIN         2
#define LED_TYPE         WS2812B
#define COLOR_ORDER      GRB
#define BRIGHTNESS       255   // 0 = off, 255 = full power
#define STARTUP_DELAY_MS 1000  // lets the power supply settle before driving LEDs
#define FRAME_MS         10    // the colors are worked out and sent again this often
#define HOUSE_CHANGE_EVERY_MS 20000 // one house changes color this often
#define HOUSE_CHANGE_FADE_MS  1600  // the house takes this long to dim out and come back in its new color
#define RANDOM_SEED_PIN  A0    // an unconnected analog pin; its noise makes the picks different at every power-up
#define TREE_COLOR_MS    3000  // the tree moves on to its next color this often; smaller = faster
#define TREE_FADE_MS     1000  // the tree takes this long to dim out and come back in the next color
#define STARTUP_CLEAR_LEDS 300 // LEDs switched off at power-up, so LEDs past the village keep no old color
#define POWER_SUPPLY_VOLTS 5
#define MAX_POWER_MILLIAMPS 400  // the lights never draw more than this; 400 is safe for USB power

// =======================
// WHAT SHOWS: color sections
// =======================
// One line per section: { how many LEDs, starting color, effect, color role }.

// An effect paints one section. It gets the section's LEDs, how many there are,
// and the section's color.
typedef void (*SectionEffect)(CRGB* sectionLeds, uint8_t ledCount, CRGB sectionColor);

enum ColorRole : uint8_t {
  KEEPS_COLOR,    // the section never changes its color
  CHANGES_COLOR,  // the section can be picked to change to another house color
};

struct ColorSection {
  uint8_t       ledCount;
  CRGB          color;     // the color at power-up
  SectionEffect effect;
  ColorRole     colorRole;
};

// Colors (red, green, blue numbers).
constexpr CRGB red       = CRGB(255, 0, 0);    // tree only
constexpr CRGB green     = CRGB(0, 255, 0);    // CRGB::Green is only half-bright
constexpr CRGB yellow    = CRGB(255, 220, 0);
constexpr CRGB orange    = CRGB(255, 100, 0);  // lower the middle number and it turns red
constexpr CRGB snowWhite = CRGB(255, 255, 255);
constexpr CRGB aqua      = CRGB(0, 255, 255);
constexpr CRGB blue      = CRGB(0, 0, 255);
constexpr CRGB pink      = CRGB(255, 0, 130);

// The colors the houses pick from when they change. No two houses ever have
// the same one, so keep the colors here easy to tell apart (two greens or two
// blues look like the same color through the white houses; purple looked the
// same as pink). No red: no house should be red.
constexpr CRGB houseColors[] = { blue, aqua, green, yellow, orange, snowWhite, pink };
constexpr uint8_t NUM_HOUSE_COLORS = sizeof(houseColors) / sizeof(houseColors[0]);

// The tree shows these colors one after another, then starts again.
constexpr CRGB treeColors[] = { green, red, snowWhite, blue };
constexpr uint8_t NUM_TREE_COLORS = sizeof(treeColors) / sizeof(treeColors[0]);

// How far a change that takes 'changeLengthMs' has come after 'msIntoChange':
// 0 = just started, 255 = finished.
uint8_t changeAmountAfter(uint32_t msIntoChange, uint32_t changeLengthMs) {
  const uint8_t changeFinished = 255;
  if (changeLengthMs == 0 || msIntoChange >= changeLengthMs) {
    return changeFinished;
  }
  return (msIntoChange * changeFinished) / changeLengthMs;
}

// A color at a dimmer level: 255 = the color as it is, 0 = dark.
// Plain arithmetic on purpose: FastLED's blend() gave wrong, wrapped-around
// values on the Nano (measured on the board), which showed as flicker.
CRGB dimmedColor(CRGB color, uint8_t level) {
  const uint16_t fullLevel = 255;
  return CRGB((color.r * (uint16_t)level) / fullLevel,
              (color.g * (uint16_t)level) / fullLevel,
              (color.b * (uint16_t)level) / fullLevel);
}

// A color change that never shows a mix of the two colors: the old color dims
// out to dark, then the new color comes up. 'changeAmount' is 0 for the old
// color and 255 for the new one.
CRGB dimOutDimIn(CRGB oldColor, CRGB newColor, uint8_t changeAmount) {
  const uint8_t halfWay = 128;
  const bool isDimmingOut = changeAmount < halfWay;
  // Full (255) at both ends of the change, dark (close to 0) in the middle.
  // The level moves at an even speed on purpose: these LEDs have only a few
  // very dim levels, and lingering on them shows as stepping.
  const uint8_t level = isDimmingOut ? 255 - changeAmount * 2 : (changeAmount - halfWay) * 2 + 1;
  return dimmedColor(isDimmingOut ? oldColor : newColor, level);
}

// Effect: the whole section in its own color.
void solidColor(CRGB* sectionLeds, uint8_t ledCount, CRGB sectionColor) {
  fill_solid(sectionLeds, ledCount, sectionColor);
}

// Effect: the whole section in one of the 'treeColors', moving on to the next
// one every TREE_COLOR_MS. The section's own color is not used.
void changingTreeColors(CRGB* sectionLeds, uint8_t ledCount, CRGB /* sectionColor */) {
  const uint32_t now = millis();
  const uint8_t colorNow = (now / TREE_COLOR_MS) % NUM_TREE_COLORS;
  const uint8_t colorNext = (colorNow + 1) % NUM_TREE_COLORS;
  const uint32_t msIntoColor = now % TREE_COLOR_MS;
  const uint32_t changeStartsAtMs = TREE_COLOR_MS - TREE_FADE_MS;  // the change fills the end of each color's time

  CRGB shownColor = treeColors[colorNow];
  if (msIntoColor >= changeStartsAtMs) {
    const uint8_t changeAmount = changeAmountAfter(msIntoColor - changeStartsAtMs, TREE_FADE_MS);
    shownColor = dimOutDimIn(treeColors[colorNow], treeColors[colorNext], changeAmount);
  }
  fill_solid(sectionLeds, ledCount, shownColor);
}

// In strip order: the first line is next to the Nano (far left of the village).
constexpr ColorSection colorSections[] = {
  { 6,  aqua,      solidColor,         CHANGES_COLOR },  // 7. house, far left
  { 5,  snowWhite, solidColor,         CHANGES_COLOR },  // 6. house
  { 5,  green,     solidColor,         CHANGES_COLOR },  // 5. house
  { 6,  green,     changingTreeColors, KEEPS_COLOR },    // 4. Christmas tree: shows the 'treeColors', not this green
  { 6,  yellow,    solidColor,         CHANGES_COLOR },  // 3. house
  { 6,  orange,    solidColor,         CHANGES_COLOR },  // 2. house
  { 12, blue,      solidColor,         CHANGES_COLOR },  // 1. house, far right
};
constexpr uint8_t NUM_COLOR_SECTIONS = sizeof(colorSections) / sizeof(colorSections[0]);

// Adds up the LEDs of the first 'sectionCount' sections.
constexpr uint16_t totalLedCount(const ColorSection* sections, uint8_t sectionCount) {
  return sectionCount == 0
           ? 0
           : sections[sectionCount - 1].ledCount + totalLedCount(sections, sectionCount - 1);
}

constexpr uint16_t NUM_LEDS = totalLedCount(colorSections, NUM_COLOR_SECTIONS);
static_assert(NUM_LEDS > 0, "colorSections needs at least one section with LEDs");
static_assert(STARTUP_CLEAR_LEDS > NUM_LEDS, "STARTUP_CLEAR_LEDS must be larger than the village's LED count");

static_assert(TREE_FADE_MS > 0 && TREE_FADE_MS < TREE_COLOR_MS, "TREE_FADE_MS must be more than 0 and shorter than TREE_COLOR_MS");
static_assert(HOUSE_CHANGE_FADE_MS > 0, "HOUSE_CHANGE_FADE_MS must be more than 0");
static_assert(HOUSE_CHANGE_FADE_MS < HOUSE_CHANGE_EVERY_MS, "HOUSE_CHANGE_FADE_MS must be shorter than HOUSE_CHANGE_EVERY_MS");

CRGB leds[NUM_LEDS];

// =======================
// House color change
// =======================

CRGB sectionColors[NUM_COLOR_SECTIONS];  // each section's color right now

// The sections marked CHANGES_COLOR, in the order they take their turn this round.
uint8_t changingSections[NUM_COLOR_SECTIONS];
uint8_t numChangingSections = 0;
uint8_t nextTurnInRound = 0;  // place in 'changingSections' of the next one to change; past the end = start a new round

// Per section: which house colors it has shown on its current trip through the
// colors. One bit per color in 'houseColors'.
uint16_t houseColorsShown[NUM_COLOR_SECTIONS];
static_assert(NUM_HOUSE_COLORS <= 16, "'houseColorsShown' has room for at most 16 house colors");

uint16_t houseColorBit(uint8_t colorIndex) {
  return (uint16_t)1 << colorIndex;
}

// Notes that a section has shown this color, if it is one of the house colors.
void noteColorShown(uint8_t sectionIndex, CRGB color) {
  for (uint8_t colorIndex = 0; colorIndex < NUM_HOUSE_COLORS; colorIndex++) {
    if (houseColors[colorIndex] == color) {
      houseColorsShown[sectionIndex] |= houseColorBit(colorIndex);
    }
  }
}

struct ColorChange {
  bool     isChanging;    // true while a section is changing color
  uint8_t  section;       // the section that is changing
  CRGB     newColor;      // the color it is changing to
  uint32_t startedAtMs;   // when the latest change started
  uint8_t  changeAmount;  // 0 = still the old color, 255 = fully the new color
};
ColorChange colorChange = { false, 0, CRGB(0, 0, 0), 0, 0 };

// Puts every section on its starting color and lists the sections that change color.
void resetSectionColors() {
  numChangingSections = 0;
  for (uint8_t sectionIndex = 0; sectionIndex < NUM_COLOR_SECTIONS; sectionIndex++) {
    sectionColors[sectionIndex] = colorSections[sectionIndex].color;
    houseColorsShown[sectionIndex] = 0;
    noteColorShown(sectionIndex, sectionColors[sectionIndex]);
    if (colorSections[sectionIndex].colorRole == CHANGES_COLOR) {
      changingSections[numChangingSections] = sectionIndex;
      numChangingSections++;
    }
  }
  nextTurnInRound = numChangingSections;  // the first change starts a fresh, shuffled round
}

void swapTurns(uint8_t firstTurn, uint8_t secondTurn) {
  const uint8_t firstSection = changingSections[firstTurn];
  changingSections[firstTurn] = changingSections[secondTurn];
  changingSections[secondTurn] = firstSection;
}

// Puts the color-changing sections in a new random order for the next round.
// Needs at least one color-changing section.
void shuffleRound() {
  const uint8_t lastTurn = numChangingSections - 1;
  const uint8_t sectionThatChangedLast = changingSections[lastTurn];
  for (uint8_t turn = lastTurn; turn > 0; turn--) {
    swapTurns(turn, random(turn + 1));  // every section left gets an equal chance at this turn
  }
  // The section that closed the last round must not open this one:
  // that would be the same house changing twice in a row.
  const uint8_t firstTurn = 0;
  if (numChangingSections > 1 && changingSections[firstTurn] == sectionThatChangedLast) {
    const uint8_t laterTurn = 1 + random(lastTurn);
    swapTurns(firstTurn, laterTurn);
  }
}

// True when one of the color-changing sections has this color right now.
bool isHouseColorInUse(CRGB color) {
  for (uint8_t pick = 0; pick < numChangingSections; pick++) {
    if (sectionColors[changingSections[pick]] == color) {
      return true;
    }
  }
  return false;
}

// A section can change to a house color when no house has it right now and the
// section has not shown it yet on its current trip through the colors.
bool canChangeTo(uint8_t sectionIndex, uint8_t colorIndex) {
  const bool alreadyShown = (houseColorsShown[sectionIndex] & houseColorBit(colorIndex)) != 0;
  return !alreadyShown && !isHouseColorInUse(houseColors[colorIndex]);
}

uint8_t countColorsToChangeTo(uint8_t sectionIndex) {
  uint8_t choiceCount = 0;
  for (uint8_t colorIndex = 0; colorIndex < NUM_HOUSE_COLORS; colorIndex++) {
    if (canChangeTo(sectionIndex, colorIndex)) {
      choiceCount++;
    }
  }
  return choiceCount;
}

// Picks, at random, the next color for a section.
// Returns false when every house color is in use by a house.
bool pickNextHouseColor(uint8_t sectionIndex, CRGB& pickedColor) {
  if (countColorsToChangeTo(sectionIndex) == 0) {
    // The section has shown every color that is free right now:
    // it starts a new trip through the colors from the color it has.
    houseColorsShown[sectionIndex] = 0;
    noteColorShown(sectionIndex, sectionColors[sectionIndex]);
  }
  const uint8_t choiceCount = countColorsToChangeTo(sectionIndex);
  if (choiceCount == 0) {
    return false;
  }
  uint8_t choicesToSkip = random(choiceCount);
  for (uint8_t colorIndex = 0; colorIndex < NUM_HOUSE_COLORS; colorIndex++) {
    if (!canChangeTo(sectionIndex, colorIndex)) {
      continue;
    }
    if (choicesToSkip == 0) {
      pickedColor = houseColors[colorIndex];
      return true;
    }
    choicesToSkip--;
  }
  return false;  // not reached: the loop above always finds the counted color
}

// Starts the color change of the section whose turn it is, with a new color for it.
void startColorChange(uint32_t now) {
  colorChange.startedAtMs = now;  // also restarts the wait when nothing can change
  if (numChangingSections == 0) {
    return;
  }
  if (nextTurnInRound >= numChangingSections) {
    shuffleRound();
    nextTurnInRound = 0;
  }
  const uint8_t sectionWhoseTurnItIs = changingSections[nextTurnInRound];
  CRGB newColor;
  if (!pickNextHouseColor(sectionWhoseTurnItIs, newColor)) {
    return;  // no free color: the section keeps its turn for the next try
  }
  nextTurnInRound++;
  colorChange.section = sectionWhoseTurnItIs;
  colorChange.newColor = newColor;
  colorChange.changeAmount = 0;
  colorChange.isChanging = true;
}

// The change is over: the section now owns its new color.
void finishColorChange() {
  sectionColors[colorChange.section] = colorChange.newColor;
  noteColorShown(colorChange.section, colorChange.newColor);
  colorChange.isChanging = false;
}

// Moves the change along: starts one every HOUSE_CHANGE_EVERY_MS and takes
// HOUSE_CHANGE_FADE_MS over it.
void updateColorChange(uint32_t now) {
  const uint32_t msSinceChangeStart = now - colorChange.startedAtMs;  // stays right when millis() wraps around
  if (colorChange.isChanging) {
    if (msSinceChangeStart >= HOUSE_CHANGE_FADE_MS) {
      finishColorChange();
    } else {
      colorChange.changeAmount = changeAmountAfter(msSinceChangeStart, HOUSE_CHANGE_FADE_MS);
    }
  } else if (msSinceChangeStart >= HOUSE_CHANGE_EVERY_MS) {
    startColorChange(now);
  }
}

// The color a section shows right now: its own color, or, while it is changing,
// its old color dimming out and then its new color coming up.
CRGB shownSectionColor(uint8_t sectionIndex) {
  if (colorChange.isChanging && sectionIndex == colorChange.section) {
    return dimOutDimIn(sectionColors[sectionIndex], colorChange.newColor, colorChange.changeAmount);
  }
  return sectionColors[sectionIndex];
}

// =======================
// Drawing
// =======================

// Paints every section onto the strip, one after another from the first LED.
// 'leds' is sized from the same list, so the sections always fit exactly.
void drawColorSections() {
  uint16_t nextLed = 0;
  for (uint8_t sectionIndex = 0; sectionIndex < NUM_COLOR_SECTIONS; sectionIndex++) {
    const ColorSection& section = colorSections[sectionIndex];
    // A line with no effect written in it shows its plain color.
    const SectionEffect effect = (section.effect != nullptr) ? section.effect : solidColor;
    effect(&leds[nextLed], section.ledCount, shownSectionColor(sectionIndex));
    nextLed += section.ledCount;
  }
}

// =======================
// Steady brightness
// =======================
// FastLED keeps the power under MAX_POWER_MILLIAMPS by dimming the whole strip,
// frame by frame. Left alone, that makes every house brighter whenever another
// one dims out. So the village remembers the lowest brightness any frame has
// needed so far and stays there: it only ever steps down, never back up.

uint8_t steadyBrightness = BRIGHTNESS;

void holdBrightnessSteady() {
  const uint8_t brightnessThisFrameAllows = calculate_max_brightness_for_power_vmA(
    leds, NUM_LEDS, BRIGHTNESS, POWER_SUPPLY_VOLTS, MAX_POWER_MILLIAMPS);
  if (brightnessThisFrameAllows < steadyBrightness) {
    steadyBrightness = brightnessThisFrameAllows;
    FastLED.setBrightness(steadyBrightness);
  }
}

void setup() {
  delay(STARTUP_DELAY_MS);
  CLEDController& strip = FastLED.addLeds<LED_TYPE, DATA_PIN, COLOR_ORDER>(leds, NUM_LEDS);

  // LEDs past the village never get new data from loop(), so switch them off once here.
  const uint8_t offBrightness = 0;
  strip.showColor(CRGB::Black, STARTUP_CLEAR_LEDS, offBrightness);

  FastLED.setBrightness(BRIGHTNESS);
  // FastLED normally flickers each LED very fast to fake in-between brightness
  // levels. At this sketch's frame rate that shows as flicker in the fades.
  FastLED.setDither(DISABLE_DITHER);
  FastLED.setMaxPowerInVoltsAndMilliamps(POWER_SUPPLY_VOLTS, MAX_POWER_MILLIAMPS);

  randomSeed(analogRead(RANDOM_SEED_PIN));
  resetSectionColors();
  colorChange.startedAtMs = millis();  // the first change comes HOUSE_CHANGE_EVERY_MS from now
}

void loop() {
  updateColorChange(millis());
  drawColorSections();
  holdBrightnessSteady();
  FastLED.show();
  delay(FRAME_MS);
}
