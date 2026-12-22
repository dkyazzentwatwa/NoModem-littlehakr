# LittleHakr

A full-screen UI for the NoModem cell scanner, for the **M5 Cardputer ADV** (LCD + keyboard) and for any
**USB serial terminal** (an Android phone with USB-C OTG works). No Wi-Fi, no web server: one USB cable.

```sh
./hakr setup          # once: installs ESP-IDF 6.1.1 under ~/esp
./hakr run scan       # build, flash, open the terminal UI
```

Two firmware images, one UI (`apps/hakr`):

| Image | Build | Radio | For |
|---|---|---|---|
| **scan** (default) | `./hakr build scan` | receive only; the build fails if transmit code gets linked | demos, filming, scanning |
| **lab** | `./hakr build lab` (`LITTLEHAKR_TX=1`) | **transmits** when attached | your cabled, shielded lab and a test cell you may use |

They are separate images because the any-cell scanner decoders and the sign-in decoders cannot share one
(`LTE_PHY_ANY_CELL` in `components/lte_phy`). Both store the board's crystal value in NVS, so one scan calibrates
the lab image too.

## Flashing the Cardputer ADV

Hold the side button (G0), plug in USB-C (or tap reset), release, then `./hakr flash scan`. Replug to run.
The console is the native USB port; the UI draws on the LCD and on the terminal at the same time.

## Screens and keys (LCD keyboard and terminal)

A 4 s splash, then the **main menu** (Radio Vision, Signal Finder, My Phone, scan, cell list, lock, save to SD, self
test, hide IDs, help). `1`-`9` and `0` jump to an
item, Enter runs it, **Del** goes back to the menu from every screen.

| Key | Action |
|---|---|
| `s` | pick a band, scan (`1`-`7` or arrows + Enter) |
| `l` / Enter | lock the selected cell: live SNR meter and history |
| `c` | (lock screen) set the crystal from this cell's offset, then rescan |
| `w` | save the cell list to `/hakr/scanNNN.csv` on the SD card |
| `x` | stop a scan or lock |
| `h` | hide cell IDs (PCI, TAC, cell ID, operator) on screen and in saved files |
| `q` | plain `lte>` shell (terminal only); `ui` returns |
| `W` | terminal width: 40, 52 or 64 columns |
| `?` | help |
| `b` | waterfall: 2.4 GHz, B2/25 uplink, B7/41 uplink |
| up / down | waterfall and finder: receive gain |
| Enter / `m` | finder: lock the strongest channel / mute |

Radio Vision, Signal Finder and My Phone are receive only (`hakr_sweep.c`): energy per frequency, nothing decoded.
They reuse the idle scanner's buffers. The speaker (ES8311, `hakr_audio.c`) is started only on the finder screen.

On the Cardputer, arrows are Fn + `;` `,` `.` `/` (up, left, down, right); Fn + `` ` `` is Esc, Del is Backspace.
The terminal wants a screen of 40-64 columns and 22 rows; `Ctrl-]` quits `./hakr term`.

The SD card is mounted only while a save runs (the S3 has no PSRAM). Pins: CS G12, MOSI G14, CLK G40, MISO G39.

## Lab image

```sh
export LITTLEHAKR_TX=1   # ./hakr build lab does this for you
./hakr run lab
```

Cell settings come from `private/lab_cell/sdkconfig.cell` (the example cell when it is missing; see
[Getting started](getting-started.md#your-cell)). One switch replaces the gates of the example apps
(`LTE_SOCKETS_LAB`, `MHZ20_LAB`, the `i-am-cabled` argument); `radio_guard.ld` stays, it protects the radio's RAM.
Load the SoftSIM from the plain shell: `q`, then `softsim load <n>` and the hex line, then `ui`; `a` attaches and detaches.

**The radio transmits when attached.** Cabled or shielded setup, a test cell you are authorized to use, and permission
to transmit on its frequencies. The Cardputer ADV has a PCB antenna and no connector: a cabled lab needs antenna
rework or a shielded box.

## What is hardware-tested

On a Cardputer ADV: LCD, keyboard, scan, lock meter, the `c` crystal key, the terminal UI over USB, Radio Vision and Signal Finder
with the speaker.
Not yet: My Phone picking up a phone's uplink, saving to the SD card, the lab image, an Android phone terminal.
