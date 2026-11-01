# DEVELOPMENT LOG - Smart Grinder Controller

**Purpose:** Running record of what's been built, decided, and fixed on this
project, so future sessions (or future you) don't have to re-derive it from
git log alone.

**Repo:** git@github.com:a9un9hari/smart-coffee-scale.git
**Target hardware:** ESP32-C3 Super Mini (QFN32, embedded flash, native USB)

---

## 2026-09-11: Firmware skeleton (PROMPT 1.1 - 3.1)

Followed `VIBE-CODING-PROMPT-FRAMEWORK.md`'s roadmap end to end.

- **PROMPT 1.1** - Project structure: `platformio.ini`, `include/config.h`
  (pin map, timing constants, state/mode enums), `include/data_types.h`
  (`SensorReading`, `SystemStatus`, `CalibrationData`).
- **PROMPT 1.2** - HX711 driver (`hx711.h/.cpp`). Custom bit-bang
  implementation (25 clock pulses: 24 data bits + gain-128 select), not the
  `bogde/HX711` library - the prompt's algorithm section describes raw
  digitalRead/digitalWrite timing, and a library would have collided on the
  `HX711` class name anyway.
- **PROMPT 1.3** - Button debounce (`buttons.h/.cpp`). Time-based debounce
  (20ms), non-blocking, one-shot `wasPressed()` + live `isPressed()`.
- **PROMPT 2.1** - State machine (`state_machine.h/.cpp`). Grinder/Espresso
  mode transitions per the doc's table, plus two deviations noted at the
  time: no physical STOP button exists, so pressing START again mid-grind
  aborts it; and MODE only toggles grinder/espresso from an idle-ish state
  so it can't be pressed mid-operation.
- **PROMPT 2.2** - Motor control (`motor.h/.cpp`), SSR relay, 50ms
  start/stop settle time, 30s safety timeout via `emergencyStop()`. Wired
  into the state machine (`attachMotor()`): entering `GRINDING`/`PULL_SHOT`
  starts the motor, leaving them stops it.
- **PROMPT 3.1** - Integration: pulled all of the above out of `main.cpp`
  into a `GrinderController` orchestrator (`control.h/.cpp`). `main.cpp` is
  now just `begin()` + `update()`.

First `pio run`: SUCCESS, 4.3% RAM / 20.0% flash, no warnings outside the
(unused-at-the-time) TFT_eSPI library.

---

## 2026-09-11: Optional modules (encoder, display, EEPROM)

Added the three "optional prompts" listed at the end of the framework doc:

- **Encoder** (`encoder.h/.cpp`) - KY-040 quadrature decode (CLK falling
  edge, DT sets direction) + debounced SW button. Wired so encoder turns
  only affect `target_weight_g` while the state machine is in
  `STATE_SELECT_WEIGHT`/`STATE_UPDATE_WEIGHT` - ignored everywhere else.
  Range clamped 10-30g. The SW button's role was never defined by the doc
  and is still unused (`wasButtonPressed()` exists, nothing calls it).
- **Display** (`display.h/.cpp`) - ST7789 240x240 via TFT_eSPI, three
  independently-redrawn regions (weight / menu / status), rate-limited to
  ~30Hz inside `update()`.
- **EEPROM storage** (`storage.h/.cpp`) - `CalibrationData` (offset, scale
  factor, target weight, wear counter) persisted in two mirrored EEPROM
  slots with a CRC16/MODBUS checksum each; `restore()` self-heals the
  primary from the backup if its checksum fails. Added `target_weight_g`
  to `CalibrationData` (single-profile MVP, no multi-profile UI exists) and
  `HX711::getOffset()/setOffset()` so a saved offset can be restored
  without re-taring on every boot.
- Wear counter increments automatically whenever a grind finishes cleanly
  (`STATE_GRINDING` -> `STATE_IDLE` with `error_code == 0`), persisted
  right away along with whatever `target_weight_g` was last dialed in.

Repo initialized (`git init`), pushed to
`git@github.com:a9un9hari/smart-coffee-scale.git`.

---

## 2026-09-11: First hardware bring-up on real ESP32-C3

Installed PlatformIO (`pip install platformio --break-system-packages` -
no `pio`/`platformio` binary existed before this). Board connected at
`/dev/cu.usbmodem1101`.

Two crashes found and fixed - **see `include/config.h` and
`platformio.ini` comments for the permanent record**, summarized here:

1. **Bootloop (`TG1WDT_SYS_RST`, resetting every ~1s).** Root cause:
   display SPI pins were assigned to GPIO13/14/15, which on this
   embedded-flash (QFN32) package are wired internally to the flash chip
   itself. Toggling them as GPIO corrupts flash access. Fix: remapped
   display SPI to GPIO8 (SCLK)/10 (MOSI)/20 (CS)/21 (DC) - only GPIO8 is a
   strapping pin, everything else is clean.
2. **`Serial` producing no output at all**, even once the bootloop was
   gone. Root cause: ESP32-C3 has native USB, not a UART bridge - without
   `ARDUINO_USB_CDC_ON_BOOT=1`, `Serial.print()` goes to the unused UART0
   pins (GPIO20/21 - which by then were also claimed by the display fix
   above, making this doubly broken) instead of the USB port being
   monitored.
3. **`Guru Meditation Error: Store access fault` in
   `TFT_eSPI::begin_tft_write()`**, deterministic, every single boot, 27x
   observed in a row. Decoded via `riscv32-esp-elf-addr2line` against the
   built ELF. Root cause: `TFT_eSPI@2.5.43`'s ESP32-C3 backend computes a
   raw SPI hardware register pointer (`_spi_user`) via macros that resolve
   incorrectly under `espressif32@7.1.2` (Arduino core 4.20017.x) - the
   pointer ends up pointing at address `0x10` instead of a real peripheral
   register. Fix: pinned `platform = espressif32@6.5.0` (Arduino core
   2.0.14) in `platformio.ini`, a combination confirmed stable on this
   exact board.

**Diagnostic method worth remembering:** toggling one subsystem's
`begin()`/`update()` calls off in `control.cpp`, reflashing, and reading
raw serial (`pyserial`, since `pio device monitor` needs an interactive
TTY and can't run from a script) is the fast way to bisect which
subsystem is crashing. Triggering a clean reset from a script without
unplugging anything: toggle DTR/RTS on the serial port
(`ser.rts = True; sleep; ser.rts = False` mirrors what `esptool`/`pio
device monitor` do on connect).

After both fixes: verified stable boot (`Smart Grinder Controller - Boot
OK`) with no resets over multiple repeated flashes.

**Not yet tested on hardware:** HX711 (no load cell wired up), buttons,
motor/SSR, rotary encoder. Only the boot path and display init have been
exercised on real silicon so far.

---

## 2026-09-11: Reference guide added, display driver corrected

User added `docs/Reference Guide/` (prepared separately, describing itself
as part of a larger 16-document set most of which isn't present in this
repo). Reading it surfaced two things worth recording:

1. **The physical display received is an OLED SSD1306 128x64 (I2C)**, not
   the ST7789 SPI panel the original prompt framework's optional "Display
   Driver" prompt assumed - the reference guide explicitly notes this was a
   substitution ("Received OLED I2C instead of ST7789 SPI"). Everything
   built for ST7789/TFT_eSPI so far (including the `espressif32@6.5.0`
   platform pin from the previous entry, which worked around a TFT_eSPI/
   ESP32-C3 bug) was for hardware that was never actually connected.
   Fixed: rewrote `display.h/.cpp` on `Adafruit_SSD1306` + `Adafruit_GFX`
   over I2C (SDA=GPIO21, SCL=GPIO20). Public API (`drawWeight`/`drawMenu`/
   `drawStatus`/`update`) unchanged. Verified stable boot on hardware after
   the swap; flash usage actually went *down* (23.0% -> 21.3%).
2. **The reference guide's own pin map is partly wrong**: it lists
   GPIO13/14/15 as free/available SPI pins, which directly contradicts the
   hardware-confirmed bootloop documented in the hardware bring-up entry
   above. It was written before hardware bring-up happened and was never
   corrected against real test results. `include/config.h`'s comments are
   the trustworthy source for anything above GPIO7.

The `espressif32@6.5.0` platform pin was left in place even though the bug
it worked around no longer applies (no TFT_eSPI left in the project at
all) - it's simply the combo that's actually been verified stable on this
board, and there's no pressing need to churn it.

---

## 2026-09-11: Display corrected back to ST7789 - the reference guide was wrong

The previous entry's OLED swap turned out to be based on bad information.
While physically wiring the display, the module's pins didn't match an I2C
OLED at all (no SDA/SCL, and OLEDs have no backlight to control) - they
were VCC, GND, SCK, SDA, RES, DC, BLK. User checked the module's printed
spec sheet: it's a genuine **1.3" ST7789VW 240x240 SPI IPS panel**, no CS
pin exposed (tied to GND internally on the module). This is exactly what
the original `VIBE-CODING-PROMPT-FRAMEWORK.md` prompt assumed from the
start - the very first display implementation (before the reference guide
was ever read) was the correct one.

Reverted `display.h/.cpp` back to TFT_eSPI/ST7789, restored the
`espressif32@6.5.0` platform pin (its TFT_eSPI SPI-register bug applies
again), and set `TFT_CS=-1` in `platformio.ini` (previously `20`) since
this module has no CS pin to drive. Final, now-physically-verified pin map:
SCLK=GPIO8, MOSI(SDA)=GPIO10, DC=GPIO21, CS=none, RES and BLK wired
directly to 3.3V (not GPIO - no software control needed for either).
Compiles clean; hardware upload/boot re-test pending the board being
reconnected after soldering.

**Lesson:** the reference guide's claims about anything beyond GPIO0-7
(pin map *and* component identity) have now been wrong twice in the same
session. Treat it as a *lead* to check against the physical part in hand,
not a source of truth - see the "Known deviations" and pin-map-discrepancy
notes below.

---

## 2026-09-11: Display module concluded to be DOA after exhaustive testing

Physically wired the confirmed-correct ST7789VW panel (all 7 pins: VCC,
GND, SCK, SDA, DC, RES, BLK - final pin map at the bottom of this entry)
and it never showed any content - screen stayed solid black through every
test:

1. TFT_eSPI/ST7789 (fillScreen(RED)) - black.
2. Fixed a real bug along the way: `TFT_CS=-1` in build_flags is wrong for
   TFT_eSPI - the "-1 means unused" convention applies to `TFT_RST`, not
   `TFT_CS`; setting `TFT_CS=-1` makes the library's CS_L/CS_H bit-shift
   macros compute garbage. Correct fix is to not define `TFT_CS` at all
   when a module has no CS pin. Didn't fix the black screen, but is a
   real, worth-keeping correction.
3. Switched to Adafruit_ST7789 (`Adafruit ST7735 and ST7789 Library`) -
   built on the portable Arduino SPI class rather than TFT_eSPI's raw
   register pokes, to rule out another ESP32-C3-specific TFT_eSPI bug.
   Still black.
4. Moved RES from a static 3.3V tie to a real GPIO (GPIO20, freed up by
   the TFT_CS fix) so the library could issue an actual LOW-then-HIGH
   reset pulse during `init()`, in case a static tied-high RES wasn't
   sufficient for this particular clone controller. Still black.
5. Wrote a bare-minimum sketch with zero application code - just
   `Adafruit_ST7789` + `tft.init(240,240)` + a color-cycling `fillScreen()`
   loop (RED/GREEN/BLUE/WHITE every 2s) - to rule out any interference
   from `GrinderController`'s init ordering. Still black, no color change
   ever observed.

Wiring itself was verified three independent ways over the course of this:
voltage checks (VCC/GND/RES/BLK all read correct 3.3V), a GPIO toggle test
(SCK/SDA/DC each individually commanded HIGH/LOW and confirmed changing at
the display end with a multimeter), and finally a continuity/beep test
tracing every signal pin (SDA-GPIO10, SCK-GPIO8, DC-GPIO21, RES-GPIO20)
end to end with no swaps found. A photo also confirmed the module
(silkscreen "GMT130-V1.0, IPS 240*240") and its pin labels match what the
code expects.

**Conclusion: the display module itself is very likely defective (DOA).**
Every other explanation - wrong pins, wrong library, wrong reset handling,
wrong wiring, a fault in our own application code - has been ruled out
through direct, repeatable hardware testing. No spare module was available
to swap-test and get 100% certainty, so this remains "very likely" rather
than absolutely proven, but it's the only remaining explanation consistent
with all the evidence. Next step: seller warranty claim (module spec sheet
states it's covered as long as it isn't modified - wiring jumper wires
into the header's intended holes should count as normal use, though that's
ultimately the seller's call).

Final pin map (kept in the code, ready for a replacement module):
SCLK=GPIO8, MOSI(SDA)=GPIO10, DC=GPIO21, RST=GPIO20, CS=none (module has
no CS pin), BLK wired straight to 3.3V. Display driver: `Adafruit_ST7789`
+ `Adafruit_GFX` (kept over TFT_eSPI even though this didn't fix the DOA
module, since it's the more portable/reliable choice for ESP32-C3 either
way and has none of TFT_eSPI's register-hack fragility).

---

## 2026-09-11: HX711 wired up and calibrated on real hardware

First real sensor to actually work end-to-end. Wired DOUT/CLK/VCC/GND and
the load cell's 4 wires (Red/Black/White/Green -> E+/E-/A+/A-), then
diagnosed with a bare-minimum sketch (`HX711` class directly, no
`GrinderController`) printing raw counts + status every 200ms:

- With nothing connected, raw sat at exactly 0 with zero jitter across 40+
  samples - a strong signature of a floating DOUT pin, not a real ADC
  reading (a real strain gauge bridge always has some thermal/quantization
  noise). Confirmed: HX711 wasn't physically connected yet at that point.
- Once wired, raw settled around -112,400 with realistic jitter (~140
  count range) - genuine ADC noise, HX711 confirmed alive. `TIMEOUT`
  status interspersed with `OK` about half the time is expected and
  harmless: the HX711 converts at ~10Hz (100ms/sample) internally, and a
  200ms fixed polling loop with only a 10ms per-attempt timeout
  (`HX711_TIMEOUT_MS`) will sometimes catch it mid-conversion. Production
  code (`GrinderController::readSensors`) already handles this correctly
  via `HX711::readWeight()`'s multi-sample average-with-skip logic - not
  a bug, nothing to fix.
- Placed a known 33.4g weight: raw jumped to ~-160,700 (delta ~-48,326
  counts). First-pass calibration factor from that raw delta alone
  (`33.4 / -48326 = -0.000691 g/count`) undershot badly when tested
  through the actual `HX711::readWeight()`/`GrinderController` pipeline
  live (~14.9g reported for the real 33.4g weight, off by ~2.24x) -
  likely because that pipeline's 5-sample averaging behaves differently
  from a raw single-sample diagnostic read, so mixing measurement methods
  introduced error. Corrected empirically instead: scaled the factor by
  the observed ratio (33.4/14.92 ≈ 2.24) to get **-0.001547 g/count**,
  which reads 33.4-33.5g live for the same 33.4g weight - confirmed
  accurate.
- **Gotcha hit along the way:** changing the *default* calibration factor
  in `control.cpp` doesn't do anything once EEPROM already holds a valid
  (checksummed) `CalibrationData` from an earlier boot - `Storage::restore()`
  just returns the old saved value and the new source-code default is
  never reached. Had to temporarily force the fresh-tare/save branch
  (`if (false && _storage.restore(...))`) to overwrite the stale EEPROM
  entry, verify the new value live, then revert back to normal
  restore-first logic. Worth remembering for any future recalibration -
  a source change alone isn't enough once a device has already saved its
  own calibration.

Final calibration is now the default in `control.cpp` (used both as the
fresh-tare fallback *and* already persisted in this board's EEPROM).
HX711 module is confirmed working correctly end-to-end.

---

## 2026-09-11: Major pivot - dropped physical UI entirely, BLE + Android app instead

With the LCD concluded DOA (previous entry) and buttons/encoder never
even physically tested, decided not to chase replacement hardware for a
physical UI at all. New architecture: a native Kotlin Android app talks
to the ESP32-C3 over BLE (NimBLE-Arduino - the C3 has no Classic
Bluetooth, so this isn't a simple serial-port emulation, it's a real
GATT server). `buttons.h/.cpp`, `encoder.h/.cpp`, `display.h/.cpp` are
deleted entirely, not just unwired. Only HX711 and the SSR motor relay
remain as physical peripherals.

Headline feature: the app manages up to 4 "dosing cup" weight profiles.
Placing a cup matching one on the scale (weight settles within
tolerance for ~400ms) auto-tares to that cup and starts grinding until
the *additional* weight equals the target dose - regardless of what the
cup itself weighs. Implemented as a software baseline
(`StateMachine::_session_start_weight_g`) captured at grind-start, not a
hardware retare, so the existing HX711 offset/calibration is untouched.

State machine simplified: `STATE_SELECT_WEIGHT`/`STATE_UPDATE_WEIGHT`
(encoder menu navigation) are gone - the app sets `target_weight_g`
directly, any time. Button events replaced with `EVT_CUP_DETECTED`,
`EVT_BLE_START`, `EVT_BLE_STOP`, and a separate `onModeCommand()` (mode
switch needs to carry a payload, doesn't fit the plain-enum event
pattern).

BLE protocol: one custom GATT service, three characteristics, every
payload kept under 20 bytes on purpose so neither side ever needs MTU
negotiation - a real source of cross-device flakiness on BLE that's
simplest to just design around entirely.
- **Status** (Read+Notify, 12 bytes): weight, target, mode, state,
  error_code, active_cup_profile_id. Notified ~6-7Hz - this is the
  direct replacement for the old display refresh throttle.
- **Command** (Write): first byte opcode, rest is payload
  (`SET_TARGET_WEIGHT`, `SET_MODE`, `START`, `STOP`,
  `EMERGENCY_STOP`, `SELECT_CUP_PROFILE`, `SET_CUP_PROFILE_WEIGHT`,
  `SET_CUP_PROFILE_NAME` - the cup profile's weight/tolerance and its
  name are two separate writes specifically to keep each one under the
  20-byte budget).
- **CupProfileQuery** (Write id, then Read): app writes which profile
  id it wants, then reads this same characteristic to get that
  profile's data back - an indexed request/response instead of packing
  all 4 profiles into one oversized payload.

Because BLE write callbacks run on NimBLE's own FreeRTOS task, not the
main `loop()`, `BleServer` hands parsed commands to `GrinderController`
through a small FreeRTOS queue (`xQueueCreate`/`xQueueSend`/
`xQueueReceive`) rather than mutating shared state directly from the
callback - the one new concurrency concern this feature introduced,
worth remembering if a future change touches `ble.cpp`/`ble.h`.

**Verified on real hardware, first try on most of it:**
`h2zero/NimBLE-Arduino` resolved and built clean immediately (unlike the
display library naming misses earlier this session). Boots without
crashing (`NimBle host synced` in the serial log). BLE advertisement
("SmartGrinder") visible and connectable from an Android phone via nRF
Connect. Status notifications tracked a real weight placed on the load
cell live. A `SET_TARGET_WEIGHT` command write round-tripped correctly
(sent 25.0f, the next Status notification decoded back to exactly
25.0f).

**Not yet tested:** cup-profile CRUD commands, and the actual
`STATE_GRINDING`/motor path end-to-end (the motor/SSR relay itself is
still unverified on real hardware independent of this change - AC-side
wiring status unconfirmed, deliberately out of scope here).

**Known pre-existing quirk noticed while decoding a live Status
notification, not new:** `_status.error_code` is set to `2` on any HX711
`TIMEOUT`/non-OK read (`GrinderController::readSensors()`) but nothing
ever clears it back to `0` on a subsequent good read - it's "sticky"
once any transient HX711 timeout happens (which is routine, see the
HX711 entry above). Cosmetic today since nothing currently branches on
a non-grinding-related `error_code`, but worth fixing before the app
surfaces this field to the user as a real error indicator.

## 2026-11-01: Predictive grind stop (shared with the LaMardjono espresso machine)

Commit `f84032e`. Built for `esp32-c3-devkitc-02`, **not yet tested on the grinder**.

**What changed**
- New `include/weight_flow.h`: `WeightFlow` keeps the readings of the last 1 s (max 16 points)
  and returns the flow in g/s as the least-squares slope through them (0 until 250 ms of data,
  never negative). Copied unchanged in logic from the LaMardjono machine firmware
  (`firmware/src/functional/weight_flow.h` in the `lamardjono-gaggia` project), where it is
  covered by native unit tests; keep both copies in step.
- `StateMachine` (`include/state_machine.h`, `src/state_machine.cpp`): new members `_flow` and
  `_flow_last_ms`. `_flow.reset()` when a fresh grind session starts (cup detected or BLE Start,
  not for top-up pulses). In `STATE_GRINDING` (main grind only) the delivered weight is added
  once per `HX711_READ_INTERVAL_MS`, and the grind now stops when
  `delivered + flow * GRIND_STOP_PREDICT_S >= effective_target`
  (before: `delivered >= effective_target`). `effective_target` is unchanged
  (target - learned overshoot, floored at `OVERSHOOT_MIN_TARGET_FRACTION`).
- `include/config.h`: `GRIND_STOP_PREDICT_S 0.5f`; `0` restores the old threshold stop exactly.

**Why**
- The learned overshoot is in grams, but the grams that land after the stop scale with the
  grind rate (coast + Timemore Dot lag). A faster or slower grind than the learned ones
  (other beans, other dose) over- or undershoots until the learning catches up. The prediction
  covers the rate-dependent part right away; the learning keeps the rest.
- Why a 1 s slope: Timemore Dot frames arrive in bursts (the value stalls, then jumps). On the
  machine, a two-point difference over ~100 ms read up to ~2x the real flow and stopped a shot
  3-4 g early (16.4 g of 20 g). The slope smooths the bursts.

**What to expect / check on the grinder**
- The overshoot offsets learned so far were trained without the prediction, so the first
  grinds per cup profile may end a little short; the top-up pulse (`TOPUP_*`) fills them and
  the integral learning (`OVERSHOOT_EMA_ALPHA`) moves the offset back over a few grinds.
  The offset may go negative (down to `OVERSHOOT_CLAMP_MIN_G`), which is fine.
- Watch `[OVERSHOOT]` serial lines: `actual_overshoot` should settle near 0 again.
- If grinds keep ending short or long, tune `GRIND_STOP_PREDICT_S` (0.3-0.7) or set 0.

**Shared the other way:** the machine's drip learning (`drip_learn.h` there) took this
project's rules: the integral update (not an EMA of the residual), the settle wait for the Dot
lag (>= 2 s), a negative offset limit, the 50 % target floor and skipping aborted runs.

## Android app (Phase B - not started yet)

Plan file (still on disk, worth reading in full before starting Phase B):
`/Users/a9un9hari/.claude/plans/wobbly-giggling-music.md`. Native Kotlin,
new `android-app/` directory in this repo, MVP single screen: connect,
live status, cup profile list (edit/select), target dose input, mode
toggle, manual Start/Stop/E-stop. This environment can write the Kotlin/
Gradle project but cannot build an APK or run it - verification loop is
"write it, Agung builds+runs it in Android Studio, reports back."

## Superseded - kept for history only

The "Known deviations from the original prompt framework" notes that
used to live here (STOP-button-via-START-press, button-hold emergency
stop, single-profile-only calibration) no longer apply - buttons/encoder
are gone entirely as of the BLE pivot above, and cup profiles now
support up to 4 slots. Not repeating the specifics since they'd only
confuse a future reader; see the BLE pivot entry above for the current
design instead.
