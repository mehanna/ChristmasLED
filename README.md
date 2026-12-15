# FastLED

To add the FastLED library on Arduino IDE, go to Tools > Library Manager and search for "FastLED".


# stk500-recv error 

For Arduino Nano: If you get an stk500-recv error while programming, go to Tools > Processor and switch to ATmega328P (Old Bootloader).


# Sketches

- `arduino/working` - one strip on pin 2 (Christmas tree).
- `arduino/ChristmasTree/ChristmasTree_WithTheStar` - tree strip plus the star strip.
- `arduino/OutdoorLights` - the same pattern on several pins, each with its own LED count.
- `arduino/LightHouse` - the Christmas village: one strip on pin 2 through 6 houses and a tree. The notes at the top of the sketch say how to change the houses, the colors and the timing.

## OutdoorLights

Everything you normally change is at the bottom of `OutdoorLights.ino`:

- Strips: one `ADD_STRIP(pin, ledCount, colorOrder, skippedLeds);` line per strip in `setup()`. `skippedLeds` is how many LEDs at the start of the strip stay off (0 for none).
- Patterns: one line per pattern in the `patterns` list. `ledTest` is a wiring check: white with every 25th LED green. `rgbTest` is a color order check: dark, then red, green, blue.

Put `//` in front of a line to switch that strip or pattern off.

The current setup uses two Arduinos, one per side of the house. Each side's `ADD_STRIP` lines and `STARTUP_DELAY_MS` value are written in the notes at the top of the sketch.

On a Nano keep the LED count of all strips together under about 400, and avoid pins 0 and 1 (USB serial).


# 3D designs

`3d-designs` holds the 3D-printable Christmas parts (STL files, sizes in mm).

| File | Size (x, y, z) |
| --- | --- |
| `stocking_hanger_v1.stl` | 121 x 94 x 20 |
| `stocking_hanger_v2.stl` | 121 x 94 x 20 |
| `stocking_hanger_v3.stl` | 125 x 198 x 25 |
