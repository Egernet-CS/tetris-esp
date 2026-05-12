# Notes for Claude

Project context for future Claude Code sessions. Pair this with the README
for end-user facing info; this file captures decisions and constraints that
are not obvious from the code alone.

## Toolchain

- **ESP-IDF v5.4.1** at `$HOME/esp/v5.4.1/esp-idf` (other versions exist at
  `$HOME/esp/v5.3.2` and `$HOME/esp/v5.5.1` — do not switch without asking).
- Always `source $HOME/esp/v5.4.1/esp-idf/export.sh` before running
  `idf.py …`.
- Target chip: `esp32s3`. Do not run `idf.py set-target` unless rebuilding
  from a clean state.
- Serial port on macOS: typically `/dev/cu.usbmodem1101`.

## Board specifics

- **LilyGo T-Display-S3** (ST7789V, 170×320 native portrait). The panel
  exposes a 35-px x-gap in RAM (`esp_lcd_panel_set_gap(panel, 35, 0)`).
- Two physical buttons: `BOOT` on GPIO 0, side button on GPIO 14. Both are
  active-low with internal pull-ups. No external debouncing — handled in
  software in `main/input.c`.
- 8 MB OPI PSRAM and 16 MB flash. Defaults in `sdkconfig.defaults` already
  enable OPI PSRAM at 80 MHz.
- USB-CDC/JTAG is the default flash path; no external USB-UART chip.

## Architecture

- Display init lives in **`components/lvgl_setup/`**. It owns the LVGL
  mutex (`bsp_display_lock` / `bsp_display_unlock`) and spawns the LVGL
  timer task on core 1. Anything that touches LVGL objects from another
  task must take the lock.
- `main/tetris.c` is **pure C** with no LVGL or FreeRTOS dependency on
  purpose, so it can be unit-tested or replaced. Pieces are 4×4 bitmasks
  in SRS-canonical orientation; rotation uses simple wall-kicks (not the
  full SRS kick table).
- `main/tetris_render.c` draws into three LVGL canvases (board, NEXT,
  HOLD) sharing a small palette plus a "ghost" colour. Heavy redraws are
  rate-limited to ~30 fps in `main/main.c::game_task`.
- `main/input.c` polls both GPIOs every 5 ms; events go into a 16-slot
  FreeRTOS queue. `game_task` drains all pending events each iteration
  before stepping gravity.

## Display orientation

The display is configured for **portrait** (170 wide × 320 tall) with USB
pointing down:

```c
esp_lcd_panel_swap_xy(panel, false);
esp_lcd_panel_mirror(panel, false, false);
esp_lcd_panel_set_gap(panel, 35, 0);
```

The previous landscape config (kept in git history) used `swap_xy(true)`,
`mirror(false, true)`, `set_gap(0, 35)`. If the orientation is ever
flipped again, both calls must change together.

## Control mapping (intentional)

| Action | Trigger |
|--------|---------|
| Move left | BOOT tap (or held alone — DAS auto-repeats) |
| Move right | IO14 tap (or held alone — DAS auto-repeats) |
| Rotate CW | Both tapped together (within 60 ms) |
| Hard drop | Both held together (≥250 ms) |

This is the **second** input model — the original used short/long/double
tap on each button (six gestures). That broke when spamming taps for
quick horizontal movement registered as double-tap. The current model:

- Auto-repeat (DAS) handles fast lateral movement without spam-tapping.
- Rotate and hard drop use chord gestures (both buttons), keeping them
  out of the way of normal left/right play.
- `hold piece` and discrete `soft drop` were dropped — they were less
  important than reliable lateral motion. The tetris core still supports
  them via `TETRIS_INPUT_HOLD` and `TETRIS_INPUT_SOFT_DROP`, so they can
  be re-bound later if needed.

Combo detection adds ~60 ms input latency to single taps (we wait
COMBO_WINDOW_MS before emitting in case the other button joins). If
this becomes a problem, shrink `COMBO_WINDOW_MS` — but it also makes
the rotate chord harder to hit cleanly.

## Build artifacts

`build/`, `managed_components/`, `.cache/`, `sdkconfig` and
`sdkconfig.old` are ignored. **`dependencies.lock` is committed** to pin
LVGL and other managed dependencies. If you bump LVGL or change
`main/idf_component.yml`, regenerate the lock file with `idf.py reconfigure`.

## Things to avoid

- Don't introduce LVGL calls outside the LVGL task without taking
  `bsp_display_lock` — the example code in `T-Display-S3-esp-idf-master`
  is what was stripped down to seed this project; don't reintroduce its
  demo widgets.
- Don't add the CST816 touch driver back unless the user asks: this is a
  no-touch build (the example's `USE_TOUCH_DISPLAY` was 0 to begin with).
- Don't bump ESP-IDF without confirming — the `esp_lcd` API changed
  field names (`rgb_endian` → `rgb_ele_order`) between v5.0 and v5.4 and
  may shift again in v5.5+.
