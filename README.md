# tetris-esp

Tetris for the **LilyGo T-Display-S3** (ESP32-S3 + ST7789V 170×320), built
with ESP-IDF v5.4.1 and LVGL 8.3.6. Renders in portrait orientation with
the USB-C connector facing down.

## Hardware

- **LilyGo T-Display-S3** — ST7789V driven over an 8-bit i80 parallel bus.
- **Buttons**: GPIO 0 (`BOOT`) and GPIO 14 (user side button).

## Layout (170 × 320, portrait)

```
+--------+--------+
|        | NEXT   |
| BOARD  | [piece]|
| 120x240|        |
| 10x20  | HOLD   |
| @12px  | [piece]|
|        |        |
+--------+--------+
| SCORE | LVL | LN|
+-----------------+
```

## Controls (two-button: DAS + chord)

| Gesture | Action |
|---------|--------|
| BOOT (GPIO 0) tap | Move left |
| BOOT held alone | Move left + auto-repeat (DAS: 200 ms initial delay, 60 ms repeat) |
| IO14 tap | Move right |
| IO14 held alone | Move right + auto-repeat (DAS) |
| Both buttons tapped together (within 60 ms) | Rotate CW |
| Both buttons held together (≥250 ms) | Hard drop |

`soft drop` and `hold piece` are intentionally not bound. After Game Over,
a hard drop (both held) starts a new game.

## Build / flash

```bash
. $HOME/esp/v5.4.1/esp-idf/export.sh
idf.py set-target esp32s3        # only needed once
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

The serial port appears as `/dev/cu.usbmodemXXXX` on macOS once the board
is connected over USB-C. Exit `monitor` with `Ctrl+]`.

## Project layout

```
.
├── CMakeLists.txt
├── partitions.csv          # 16 MB flash, 3 MB app partition
├── sdkconfig.defaults      # esp32s3, OPI-PSRAM, FreeRTOS 1 kHz, LVGL 16-bit swap
├── components/
│   └── lvgl_setup/         # ST7789V i80 init + LVGL bring-up + display mutex
└── main/
    ├── main.c              # app_main: wires lvgl_setup, input, game task
    ├── tetris.{c,h}        # pure-C game core (SRS-style rotations, gravity, scoring)
    ├── tetris_render.{c,h} # LVGL canvases + labels for board / previews / stats
    └── input.{c,h}         # polled debounced state machine for two GPIO buttons
```

## Tuning

- **Display orientation**: `esp_lcd_panel_mirror(panel, false, false)` in
  `components/lvgl_setup/lvgl_setup.c`. Flip either axis if the image is
  rotated or mirrored.
- **Input timing**: `DEBOUNCE_MS`, `COMBO_WINDOW_MS`, `DAS_INITIAL_MS`,
  `DAS_INTERVAL_MS`, `COMBO_LONG_MS` in `main/input.c`.
- **Gameplay speed**: `tetris_gravity_ms()` lookup table in `main/tetris.c`.
