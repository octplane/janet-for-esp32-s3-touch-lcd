# Janet on the Waveshare ESP32-S3-Touch-LCD-1.69

Firmware that runs a [Janet](https://janet-lang.org) interpreter on the board, with bindings to
the display, touch screen and board hardware. You write the UI in Janet, flash it with the
firmware, and change it live from a REPL on your computer.

## The hardware

| Part | Details |
|---|---|
| Chip | ESP32-S3, 2 cores at 240 MHz, Wi-Fi and Bluetooth LE |
| Memory | 16 MB flash, 8 MB PSRAM |
| Screen | 1.69" ST7789V2, 240×280, with CST816T capacitive touch |
| Sensors | QMI8658 6-axis IMU, PCF85063 real-time clock |
| Other | Li-ion charger, buzzer, BOOT and power buttons, USB-C |

## Setup

You need [Nix](https://nixos.org) with flakes and [direnv](https://direnv.net).

```sh
direnv allow
```

The first time takes several minutes: Nix downloads ESP-IDF v5.5.2 and the Xtensa toolchain,
and builds `janet-lsp`. After that, entering the folder loads everything. Without direnv, prefix
each command with `nix develop path:. -c`.

Connect the board with USB-C. It shows up as `/dev/cu.usbmodem*` on macOS. The commands below
use `/dev/cu.usbmodem20301`; set `ESPPORT` if yours is different, or pass `-p`.

## Daily workflow

1. Edit `janet/main.janet`. It runs at boot, and everything it defines stays available in the REPL.
2. Build and flash the firmware together with the files in `janet/`:

   ```sh
   idf.py -p /dev/cu.usbmodem20301 flash
   ```

3. Open a REPL on the running board:

   ```sh
   tools/repl.py                     # interactive; Ctrl-D to exit
   tools/repl.py janet/main.janet    # send a file first, then stay interactive
   ```

   `tools/repl.py` does not reset the board. Sending a file is the fast way to try changes
   without flashing. Errors scroll by quickly when you send a file, so read the output.

Only one program can use the serial port at a time. Close `tools/repl.py` or `idf.py monitor`
before you flash.

To see boot logs and crashes, use `idf.py -p /dev/cu.usbmodem20301 monitor` (`Ctrl-]` to exit).

### Samples

`samples/` holds small programs. They are not flashed: send one to the running board.

| Sample | Shows |
|---|---|
| `samples/button.janet` | A button with a tap counter (the default `main.janet`) |
| `samples/images.janet` | `janet/sample.png` at two sizes, one pulsing with a timer |
| `samples/gyro.janet` | A square that rolls when you tilt the board, with live sensor values |

```sh
tools/repl.py samples/gyro.janet
```

Each sample clears the screen first. Samples with a timer name it (`pulse`, `motion`), so you
can stop it with `(lv/timer-del motion)`. To run a sample at boot, copy it to `janet/main.janet`
and flash.

### If `main.janet` fails

The error is shown in red on the screen and printed on the serial port, and the REPL starts
anyway. Fix the file and send it again with `tools/repl.py janet/main.janet`, or flash again.

Keep `main.janet` returning. Touch handlers run only while the REPL waits for input, so a file
that loops forever blocks both the REPL and the UI.

## Janet API

In the REPL, `(doc lv/on)` shows the documentation of any binding. All of them are listed in
`.janet-lsp/startup.janet`.

| Area | Functions |
|---|---|
| Objects | `lv/screen` `lv/obj` `lv/label` `lv/button` `lv/image` `lv/del` `lv/clean` |
| Layout and style | `lv/set-text` `lv/center` `lv/align` `lv/pos` `lv/size` `lv/bg-color` `lv/text-color` |
| Images | `lv/set-src` `lv/image-scale` |
| Touch | `lv/on` (`:clicked` `:pressed` `:released` `:long-pressed` `:value-changed`), `lv/touch` |
| Timers | `lv/timer` `lv/timer-del` |
| Motion sensor | `imu/read` |
| Board | `esp/heap` `esp/millis` `esp/sleep` |

```janet
(def btn (lv/button))
(lv/size btn 140 60)
(lv/center btn)
(def label (lv/label btn))
(lv/set-text label "Tap me")
(lv/center label)
(lv/on btn :clicked (fn [] (lv/set-text label "Tapped")))
```

### Images

Put PNG, JPEG or BMP files in `janet/` and flash. `janet/sample.png` is an example.

```janet
(def img (lv/image))
(lv/set-src img "sample.png")   ; file name inside janet/, which is /spiffs on the board
(lv/image-scale img 2)
(lv/center img)
```

Decoded images are cached in PSRAM (2 MB), so each file is decoded once. SPIFFS has no folders
and file names are limited to 32 characters. Keep images at the screen size or smaller: a
240×280 image takes about 270 KB once decoded.

### Motion sensor and timers

`(imu/read)` returns `{:accel [x y z] :gyro [x y z] :temp c}`: acceleration in g (range ±8 g),
rotation in degrees per second (range ±512), temperature in °C. These are the sensor's own axes;
at rest, the axis that points up or down reads about ±1 g (gravity). At rest the gyro also shows
a small constant offset (a few °/s): average some readings at rest and subtract them if you need
precision.

To read it regularly, use a timer. Do not loop: a loop blocks the REPL and touch handlers.

```janet
(def lbl (lv/label))
(lv/center lbl)
(def t (lv/timer 100 (fn []
  (def {:accel [x y z]} (imu/read))
  (lv/set-text lbl (string/format "%.2f %.2f %.2f" x y z)))))
# later: (lv/timer-del t)
```

Timers run while the REPL waits for input, with a resolution of about 20 ms. A timer whose
handler raises an error is stopped, so it does not print the same error on every tick.

### Rules worth knowing


- Janet never deletes LVGL objects on its own. Use `(lv/del obj)`. Using a deleted object raises
  `lv/obj was deleted` instead of crashing.
- `(esp/sleep ms)` and long computations delay touch and timer handlers until they finish.
- `Ctrl-C` cannot interrupt code running on the board. If the board is stuck, press the power
  button or flash again.

## Editor support

`janet-lsp` is in the dev shell. Helix and other LSP editors get documentation, signatures,
completion and error checking for the board's `lv/`, `esp/` and `imu/` functions, from the stubs in
`.janet-lsp/startup.janet`. Start the editor from the project folder: `janet-lsp` reads that
file relative to the folder it starts in.

Helix needs this in `~/.config/helix/languages.toml`:

```toml
[[language]]
name = "janet"
language-servers = ["janet-lsp"]

[language-server.janet-lsp]
command = "janet-lsp"
args = ["--stdio"]
```

## Adding a binding

Bindings are in `main/lv_janet.c` (`lv/`, `esp/`) and `main/imu_janet.c` (`imu/`). For a new
group, add a C file with its own `<prefix>_cfuns` table and register function, call that from
`main/janet_task.c`, and add the file to `SRCS` and `binding_srcs` in `main/CMakeLists.txt`.

1. Write the C function. Check and convert all arguments **before** you take the LVGL lock:
   a Janet error leaves the function at once and would leave the lock held. Wrap the LVGL calls
   in `LOCKED(...)`.
2. Add an entry to the file's `<prefix>_cfuns` table. The docstring must start with the signature, then
   a blank line, then the description:

   ```c
   {"size", cfun_size, "(lv/size obj w h)\n\nSet the size in pixels."},
   ```

   Parameter names must be valid Janet symbols.
3. Build. The build regenerates `.janet-lsp/startup.janet` from these tables, so the editor
   knows the new function. Commit the regenerated file.

LVGL event and timer callbacks run in the LVGL task. They must only queue work for the Janet
task, like `on_event` and `on_timer` do.

## Repository layout

| Path | Contents |
|---|---|
| `janet/` | Janet files and images flashed to the SPIFFS `storage` partition, mounted at `/spiffs` |
| `main/main.cpp` | Starts the display and the Janet task |
| `main/janet_task.c` | Runs `main.janet`, then the REPL over USB |
| `main/lv_janet.c` | The `lv/` and `esp/` bindings |
| `main/imu_janet.c` | The `imu/` bindings (QMI8658 on the shared I2C bus) |
| `components/janet/` | Janet 1.43.1, generated by `tools/gen-janet.sh` with `janetconf.h` |
| `tools/repl.py` | REPL client for the computer |
| `tools/gen-lsp-stubs.py` | Generates `.janet-lsp/startup.janet` (runs during the build) |
| `tools/gen-janet.sh` | Regenerates `components/janet/janet.c` |
| `flake.nix`, `janet-lsp.nix` | Development environment |
| `partitions.csv` | Same layout as the factory firmware: 6 MB app, 5 MB SPIFFS |

## Maintenance

### Changing Janet's build options

Edit `components/janet/janetconf.h`, then run `tools/gen-janet.sh`. `janet.c` embeds Janet's
standard library compiled with these options, so they must match on the computer and the board.
To move to another Janet version, run `tools/gen-janet.sh v1.x.y` and update the version
numbers in `janetconf.h`.

### Clean build

```sh
rm -rf build sdkconfig managed_components
idf.py build
```

`sdkconfig` is generated from `sdkconfig.defaults`. Put lasting configuration changes in
`sdkconfig.defaults`; `idf.py menuconfig` changes only the current build.

### Restoring the factory firmware

`backup/factory-16MB.bin` is a full image of the flash as delivered (Waveshare's ESP-Brookesia
demo). It is not in version control.

```sh
uvx esptool -p /dev/cu.usbmodem20301 write-flash 0 backup/factory-16MB.bin
```

## Troubleshooting

| Problem | Fix |
|---|---|
| `port is busy` | Close `tools/repl.py` or `idf.py monitor`. `lsof /dev/cu.usbmodem*` shows what holds it. |
| The board does not answer when you flash | Hold BOOT, press the power button, release BOOT, then flash again. |
| `MissingKconfigError: LV_USE_FREETYPE` | The component manager is too old. `flake.nix` installs 2.5.2 into `.direnv/`; delete that folder and enter the shell again. |
| The editor reports unknown `lv/` symbols | Start the editor from the project folder, and build once so the stubs exist. |
