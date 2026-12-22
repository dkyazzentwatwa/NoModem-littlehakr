<div align="center">

# NoModem LittleHakr version

**A pocket LTE tower scanner for the M5 Cardputer ADV, built on NoModem.**

![board](https://img.shields.io/badge/board-M5_Cardputer_ADV-orange)
![chip](https://img.shields.io/badge/chip-ESP32--S3-blue)
![framework](https://img.shields.io/badge/ESP--IDF-6.1.1-blue)
![mode](https://img.shields.io/badge/default_build-receive_only-brightgreen)
![licence](https://img.shields.io/badge/licence-AGPL--3.0-lightgrey)

</div>

<div align="center">

<img src="docs/img/photo-vision.jpg" alt="Radio Vision waterfall on the Cardputer ADV" width="100%">
<br><sub><b>Radio Vision:</b> a live waterfall of 2.4 GHz (Wi-Fi and Bluetooth)</sub>

</div>

<table>
<tr>
<td width="50%" align="center"><img src="docs/img/photo-splash.jpg" alt="LittleHakr splash screen, receive only" width="100%"><br><sub><b>Splash screen</b></sub></td>
<td width="50%" align="center"><img src="docs/img/photo-menu.jpg" alt="LittleHakr main menu" width="100%"><br><sub><b>Main menu</b></sub></td>
</tr>
<tr>
<td width="50%" align="center"><img src="docs/img/photo-lock.jpg" alt="Lock screen with live signal from one cell tower, cell ID blurred" width="100%"><br><sub><b>Lock on a tower</b> (cell ID blurred)</sub></td>
<td width="50%" align="center"><img src="docs/img/photo-help.jpg" alt="Help screen listing the keys" width="100%"><br><sub><b>Keys</b></sub></td>
</tr>
</table>

> **This is a fork.** This is a modified version of
> [NoModem](https://github.com/jonathanmuller/NoModem) by its original author, which makes an ESP32-S3 do
> LTE (4G) in software. All the hard radio work is theirs. This fork adds a **screen-and-keyboard interface** for
> the Cardputer ADV, a **phone-friendly serial interface**, an **SD card session log**, and a **one-command build
> script**. The original README is kept in [docs/nomodem-original-readme.md](docs/nomodem-original-readme.md).

## What is this?

Your phone constantly listens to nearby cell towers. This project lets a tiny $5 chip listen too, and shows you
what it hears: which towers are around you, how strong each one is, and which network they belong to.

It **only listens** (in the default build). It does not connect to anything, send anything, or need a SIM card.

```
 LITTLEHAKR                        IDLE
 3 cells   xtal ok
    MHz   B  PCI  SNR bar   PLMN
>2115.0  B1  ###  9.5 ##...  --
 2125.0  B1  ###  4.6 #....  --
 2145.0  B1  ###  4.0 #....  --
```
<sub>The cell list on the Cardputer's screen (example values, with Hide IDs on).</sub>

## What is different from NoModem

| | NoModem (original) | LittleHakr (this fork) |
|---|---|---|
| Interface | Typed commands (`scan 1`) | Full-screen UI with menus, on the Cardputer's LCD and keyboard |
| Phone/PC | Serial shell | Same UI drawn in any USB serial terminal (Android works) |
| Saving results | Copy text from the console | **Save session to SD** as a CSV file |
| Filming | Hide values by hand | **Hide IDs** mode masks them on screen and in saved files |
| Crystal fix | Automatic only | Press `c` on a locked cell to correct it by hand |
| Building | `idf.py` in the right folder | `./hakr build`, `./hakr flash`, `./hakr term` |
| Lab transmit | Several settings spread around | One switch (`LITTLEHAKR_TX=1`), a separate firmware image |

Every other part (the radio, the LTE decoding, the crystal measurement) is NoModem's.

## What you need

- An **M5 Cardputer ADV** (other ESP32-S3 boards work through the terminal UI, see below).
- A USB-C **data** cable (charge-only cables will not work).
- A Mac or Linux computer to build and flash. It needs about 2 GB free for the toolchain.
- Optional: a **FAT-formatted microSD card** for saving sessions.

> **Know before you buy:** the Cardputer has a small built-in antenna made for Wi-Fi, not for cell towers.
> Expect to hear only the **strongest** towers, and put it near a window. It found 3 towers in testing, and a
> board with an antenna connector and a wide-band antenna will hear more.

## Quick start

```sh
./hakr setup          # once: downloads ESP-IDF 6.1.1 into ~/esp (takes a while)
./hakr build scan     # build the receive-only firmware
./hakr flash scan     # flash it (see "Put the Cardputer in flash mode" first)
```

**Put the Cardputer in flash mode:** unplug it, hold the **side button (G0)**, plug in USB-C, then let go.
After flashing, unplug and replug it to run the new firmware.

Prefer your phone or a PC terminal? `./hakr term` opens the same UI over USB (press `Ctrl-]` to quit).
On Android, use any USB serial terminal app with the board on a USB-C OTG cable.

## How to use it

1. **Splash screen** shows for 4 seconds (any key skips it). It says **RECEIVE ONLY** in green.
2. **Main menu:**

   | Menu item | What it does |
   |---|---|
   | Radio Vision (Wi-Fi/BT) | A live, colorful waterfall of everything on 2.4 GHz |
   | Signal Finder | A hot-and-cold meter with beeps, to hunt down a signal |
   | My Phone (uplink) | The waterfall on the frequencies your own phone transmits on |
   | Scan for towers | Pick a band, then it searches for towers (1 to 2 minutes for one band) |
   | Cell list | The towers found by the last scan |
   | Lock on selected cell | A live signal meter for one tower, updated every second |
   | Save session to SD | Writes the cell list to a CSV file on the SD card |
   | Self test | Checks the decoder with built-in test signals, no antenna needed |
   | Hide IDs | Turns on filming mode (see below) |
   | Help and keys | Shows the keys |

3. Press a number (`1`-`9`, or `0` for the tenth) to jump to an item, **Enter** to run it, and **Del** to go back.

### Keys

| Key | Action |
|---|---|
| `0`-`9`, arrows (Fn + `;` `,` `.` `/`), Enter | Move and choose |
| `Del` | Go back to the menu |
| `s` | Pick a band and scan |
| `l` | Lock on the highlighted cell |
| `w` | Save session to SD |
| `x` | Stop a scan or lock |
| `h` | Hide IDs on or off |
| `c` | (on the lock screen) set the crystal from this cell |
| `?` | Help |
| `b` | (waterfall) change band: 2.4 GHz, B2/25 uplink, B7/41 uplink |
| up / down | (waterfall, finder) more or less gain |
| Enter, `m` | (finder) lock onto the strongest channel, mute |

### Which band should I scan?

Bands are slices of radio spectrum that carriers use. The Cardputer's radio can reach these:

| Menu entry | Range (MHz) | Common for |
|---|---|---|
| B2/25 PCS | 1930-1990 | US carriers |
| B4/66 AWS | 2110-2200 | US carriers (usually the best first try) |
| B1 | 2110-2170 | Europe, Asia |
| B3 | 1840-1880 | Europe, Asia |
| B7/41 | 2620-2690 | Europe, some US |
| B30 | 2350-2360 | US |
| ALL | everything above | about 7 minutes |

## What the screen means

```
 LITTLEHAKR                        IDLE      <- status
 3 cells   xtal ok                           <- how many towers; is the crystal calibrated
    MHz   B  PCI  SNR bar   PLMN             <- column names
>2115.0  B1  415  9.5 ##...  --              <- one tower per line
```

| Word | Plain-English meaning |
|---|---|
| **MHz** | The frequency the tower is on. |
| **B** | The band (a named slice of spectrum). `B1` is band 1. |
| **PCI** | Physical Cell ID, a number (0-503) that tells neighbouring towers apart. Not a name. |
| **SNR** | Signal-to-noise ratio in decibels: how much louder the tower is than the background hiss. Higher is better. |
| **bar** | The SNR as a bar of five blocks. |
| **PLMN** | The network code: country code and carrier code, for example `310/260`. Shows `--` when the tower was heard but its details could not be read (a weak signal). |
| **TAC** | Tracking Area Code: the tower's region. Shown on the lock screen. |
| **cell** | The tower's ID inside its network. Shown on the lock screen. |
| **offset** | How far the tower's frequency is from what your chip expected, in Hz. A real tower sits within a few hundred Hz once the crystal is calibrated. |
| **xtal** | The chip's crystal clock. Cheap crystals are slightly off, so the scanner measures it. `xtal ok` means calibrated. `not measured` means no tower was strong enough to measure it. |

**Signal colours:** green is good (SNR 10 dB or more), yellow is usable (4 to 10), red is weak (under 4).
A red tower often shows no PLMN: it was detected but is too weak to read.

**Status (top right):** `STARTING` while the radio starts, `IDLE` when ready, `SCAN 40%` during a scan, `LOCK`
when watching one tower, `TEST` during a self test.

### The lock screen

Choose a tower and press `l` for a live meter: the current SNR with a bar, the signal level, the frequency
offset, and a one-line history of the last 40 seconds (taller marks mean a stronger signal). Use it to find the best
spot for the device: move it around and watch the bar. If the offset is large and the same on a strong,
steady tower, the crystal may need fixing: press `c` to correct it.

### Hide IDs (filming mode)

Cell numbers, area codes and operator codes can point to where you are. Turn on **Hide IDs** before you post a
screen recording or photo. It masks the PCI as `###` and the network, area and cell codes as `*`. It also masks
them in saved CSV files.

## Radio Vision, Signal Finder and My Phone

These three show **energy on the air, never content**. Nothing is decoded: no names, no messages, no data.

- **Radio Vision:** frequency runs left to right (2400 to 2484 MHz), time falls downward. Black is quiet, then
  blue, green, yellow, red and white as it gets stronger. Try a speed test on your phone over 2.4 GHz Wi-Fi, a
  Bluetooth speaker, or a running microwave oven.
- **Signal Finder:** a percentage and bar that rise as you get closer to the strongest transmitter, with beeps
  that speed up. Press **Enter** to lock onto that channel. If it reads very high everywhere, press **down** to
  lower the gain. For a game, hide a phone running a hotspot and a video stream, then find it.
- **My Phone:** the waterfall on two cellular uplink bands (1850-1915 and 2500-2570 MHz). It lights up only if
  your phone happens to use one of those bands, and many phones will not. Other uplink bands are out of the
  radio's reach. Turn off Wi-Fi on the phone and start an upload to try it.

## Saving a session

Choose **Save session to SD** (or press `w` in the cell list). The card must be **FAT-formatted**. The file goes
to `/hakr/scan001.csv`, then `scan002.csv`, and so on. Open it in any spreadsheet.

Columns: `khz, band, pci, snr_db, signal_db, cfo_hz, prb, ports, plmn, tac, cell_id, duplex`.

The first lines (starting with `#`) record the uptime, which band you scanned and the crystal value.
Stop a scan before saving.

## What has been tested

| Works on a real Cardputer ADV | Not tested yet |
|---|---|
| Screen, keyboard, scan, lock meter, Radio Vision, Signal Finder with beeps | Saving to the SD card |
| Finding cells in the US AWS band | The lab (transmit) image |
| Terminal UI over USB | Android phone terminal |
| Crystal key (`c`) | The self test result on this board |
| | My Phone picking up a phone's uplink |

If you try something that is not tested, please [open an issue](../../issues) and say what happened.

## Troubleshooting

- **Stuck on `STARTING`:** the radio did not start. The bottom line says why. If it says `-12`, memory was
  too fragmented. Update to the latest build.
- **No cells found:** go near a window, try other bands, and run **Self test**. If the test passes, the board is
  fine and there is just no tower in reach.
- **`pll_cal exceeds 2` message during a scan:** a harmless log line from the chip's radio code. It disappears when the scan ends.
- **Cell shows `--` for PLMN:** weak signal, or a 20 MHz tower (the decoder only reads operator details for
  10 MHz towers with 2 antenna ports).
- **Screen upside down or shifted:** change `HAKR_LCD_MADCTL`, `HAKR_LCD_XOFF` or `HAKR_LCD_YOFF` in
  `idf.py menuconfig` (the `hakr` menu).
- **Board not found on USB:** use a data cable; re-enter flash mode (hold G0 while plugging in).

## Lab image: transmitting (advanced, lab only)

The default build is receive-only, and its build **fails** if any transmit code is linked in. A separate
**lab image** exists for people with a controlled test setup:

```sh
./hakr build lab      # sets LITTLEHAKR_TX=1
./hakr flash lab
```

> **The lab image transmits when attached.** Use it only in a shielded or cabled setup, with a test cell you are
> authorized to use and permission to transmit on its frequencies. Transmitting on carrier frequencies without
> permission is illegal almost everywhere and can disturb real phones. Never use it with a public tower. The
> Cardputer has no antenna connector, so a cabled lab needs an antenna modification or a shielded box.

Your lab's cell settings and SoftSIM go in `private/` (never publish them: they hold your SIM keys). Details are
in [docs/hakr.md](docs/hakr.md) and [docs/getting-started.md](docs/getting-started.md).

## Please be responsible

- **Listening** to the broadcast part of LTE is allowed in many countries, but the rules differ and are unclear
  in some places (including parts of the US). **Check your local rules.**
- A scan shows where you are. **Hide IDs** before you share anything.
- This is a hobby scanner. It is **not** a "Stingray detector" and it does not prove that anything is spying
  on you. It lists the towers it can hear.
- It does not give you free mobile service.

## More documentation

- [LittleHakr details](docs/hakr.md): images, building, lab image.
- [Getting started](docs/getting-started.md) (from NoModem): hardware, crystal, troubleshooting.
- [How it works](docs/how-it-works.md) (from NoModem): the LTE parts.
- [Original NoModem README](docs/nomodem-original-readme.md): the project this is built on.

## Licence and credits

**GNU AGPL-3.0** ([LICENSE](LICENSE)). Use it, change it and share it, but keep the credits and publish the source of
anything you build on it, even if it is only used over a network.

Thanks to the NoModem author, who did the hard part of making an ESP32-S3 speak LTE. NoModem itself uses parts of
[srsRAN 4G](https://github.com/srsran/srsRAN_4G) (AGPL-3.0), [ESPARGOS esp-sdr](https://github.com/ESPARGOS/esp-sdr)
(GPL-3.0-or-later) and [esp-sdr-zephyr](https://github.com/cyber-murmel/esp-sdr-zephyr). Keyboard decoding follows
M5Stack's MIT-licensed M5Cardputer library. See [third_party/README.md](third_party/README.md) and each file's
SPDX header.
