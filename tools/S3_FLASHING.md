# Hosyond / LCDWIKI ES3C35P — Arduino IDE flashing

Target: integrated 3.5-inch ESP32-S3 N16R8 board, 320x480 ST77922 QSPI panel,
capacitive touch at I2C 0x55, SDMMC slot. This is NOT the external ST7796U module
or the old 4-inch CYD. Confirm the PCB model is ES3C35P / ES3C35P-NS before use;
send a rear photo if its markings differ. The Amazon listing title says
240x320 but its detailed specification says 320x480.

## Before upload

- Preserve any factory firmware you need using the vendor's recovery procedure.
  Upload replaces the installed application. Do not select Erase All Flash for
  routine uploads; existing settings should not be erased unnecessarily.
- Install **esp32 by Espressif Systems** (tested here: 3.3.11), **LovyanGFX**
  (tested: 1.2.26), and **TinyGPSPlus** through Boards/Library Manager.
- Open `arduino/OfflineMapNavigator/OfflineMapNavigator.ino`. All firmware files
  must stay together in that folder. `CONFIG_BOARD_PROFILE=1` is the new default.
- This profile does NOT use TFT_eSPI. No User_Setup.h replacement, PlatformIO,
  LVGL installation, external touch library or downloaded prebuilt firmware is
  needed. Keep the TFT_eSPI library only if using the legacy profile.

## Tools settings

| Option | Selection |
| --- | --- |
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB (128Mb) |
| Flash Mode | QIO 80MHz — NOT OPI flash |
| PSRAM | OPI PSRAM — required for the 307,200-byte framebuffer |
| USB Mode | Hardware CDC and JTAG |
| USB CDC On Boot | Enabled |
| Upload Mode | UART0 / Hardware CDC |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| Upload Speed | 460800 initially; reduce to 115200 if uploads fail |
| Port | The new board's USB port; do not assume the old COM14 |

Plug USB-C into the new board using a data cable. Verify, then Upload.
If the port is missing or upload cannot enter download mode: hold BOOT, press
and release RESET, release BOOT, select the newly appearing port and upload.
Press RESET after upload if necessary. Native USB can change COM numbers.

## First boot (no GPS required)

Open Serial Monitor at 115200. Press RESET. Expect the ES3C35P startup line,
then `SD card mounted` or `SD unavailable; UI will run without maps`. Missing
GPS/card must not prevent the interface starting. A framebuffer/PSRAM failure
stops with an explanatory serial message instead of pretending the display works.

Check the map interface, hamburger, zoom controls, and all four touch corners.
Switch portrait/landscape in Settings and repeat. Rotation is done in software:
this panel's MADCTL axis swap must not be used. The full frame is only sent when
the app requests a redraw; GPS receives are serviced between DMA stripes.
If colors are swapped, capture a photo before changing CONFIG_LCD_MADCTL;
0x00 follows the ES3C35P reference, while 0x08 changes RGB/BGR ordering. For
inverted colors, CONFIG_LCD_INVERT switches inversion. These settings are panel
revision dependent; do not substitute a generic ST7796 initialization sequence.

Copy the `maps`, `search` and `elevation` folders inside `sdcard` to the root of
a FAT32 microSD. Preserve tracks, waypoints, routes and bookmarks. The slot uses
one-bit SDMMC on CLK5/CMD4/D0=6; no external SD wires or SPI chip-select are used.
Do not format the card to fix a mount error without preserving its contents.

## GPS: BN-220 and optional receiver control

These instructions describe the **current direct-GPS touchscreen build**.
The separately ordered XIAO GPS/Meshtastic gateway is prepared under
`xiao_gateway`, never in this sketch folder. The optional matching input is now
available under GPS settings → GPS source; Direct GPS remains default. Keep
existing wiring until kit/power/pins are checked and follow [paired setup](XIAO_GPS_SETUP.md).

This user's current defaults are **ESP RX GPIO46 ← BN-220 TX** and
**ESP TX GPIO45 → BN-220 RX**. These are not the UART connector's GPIO44/43
defaults. Change either assignment through GPS / battery → GPS settings with
the number pad, or through config.h. Pin numbers are always from the ESP side.
USB Serial Monitor uses native USB, independently of the GPS UART.

- GPS TX, **3.3V-compatible signal** → configured ESP RX.
- GPS GND → board GND.
- GPS RX → configured ESP TX only if using receiver control; otherwise optional.
- GPS VCC → the voltage specified for that receiver. The expansion supply is
  3.3V; never assume a UART connector supply is 5V. A receiver needing 5V requires
  a verified 5V supply with common ground. Never feed 5V UART signals into any ESP GPIO.

Auto detection supports NMEA and 92-byte UBX NAV-PVT at 4800/9600/19200/38400/
57600/115200 baud. Receive-only remains the default. To change the module itself,
enable GPS command link, Probe the receiver, then choose receiver baud/rate/GNSS/
power options. Use 38400+ for 2/5 Hz and 115200 for 10 Hz. Commands are verified
against readback, RAM-only, not saved to GPS flash. Keep auto baud on for cold
power-cycle recovery. Unsupported BN-220 variants report no reply/NAK rather than
success. GPIO45 and GPIO46 are strapping pins (both support input/output on S3). Do not add a
driver/pull-up that forces a different boot level. Existing confirmed wiring is
retained. Use only 43/44/45/46 when changing pins on this integrated profile.

The original BN-220 datasheet identifies a u-blox M8030-KT; branded variants can
differ, so software probes and actual command replies determine compatibility.
See the [u-blox protocol reference](https://content.u-blox.com/sites/default/files/products/documents/u-blox8-M8_ReceiverDescrProtSpec_UBX-13003221.pdf)
and [BN-220 manufacturer datasheet](https://files.banggood.com/2016/11/BN-220%20GPS%2BAntenna%20datasheet.pdf).

## Battery and other peripherals

The onboard 100k/100k battery divider is read on GPIO8. No external ADC divider
is needed for that input. Use only a correctly polarized, suitable 3.7V single
cell battery; confirm connector polarity before insertion. The firmware does
not infer USB/charging state from battery voltage: those separate detection pins
remain disabled because the published board does not expose a verified digital
sense signal. USB presence/charging cannot be guaranteed in this profile.

Backlight control on GPIO41 is now enabled; night/low-power modes can dim it.
Audio amplifier is held disabled while idle. Explicit road navigation can play
the supplied `/audio/*.wav` through ES8311 (I²C 0x18; MCLK17/BCLK18/WS21/DOUT15;
active-low amp GPIO1). Microphone and RGB LED are not used. Touch and codec share
the existing SDA38/SCL39 bus; no new wiring is needed for the supplied speaker.
See [offline navigation setup](OFFLINE_NAVIGATION.md) for separate routing data,
SD-card audio, the local-app launcher, and important first-version limitations.
Optional magnetometer/buttons remain disabled until suitable wiring is chosen.

The user approved a compact second MCU running Meshtastic, connected over UART.
The touchscreen stays on Arduino IDE with the same libraries. The radio app's
UART client is enabled but does not open pins at boot. Configure the node's
PROTO API before wiring, then press Connect and confirm the setup on screen.
Touchscreen defaults are RX44/TX43; the BN-220 remains RX46/TX45. See
[radio setup and limitations](MESH_INTEGRATION.md) for the proposed XIAO kit,
node-side GPIO2/GPIO4 assignments, separate-USB first test and unverified gates.

## Legacy hardware

Set CONFIG_BOARD_PROFILE=0 to build for the previous WROOM DevKit and external
ST7796U module; follow DEVKIT_WIRING.md and its TFT_eSPI setup. Do not use legacy
GPIO assignments on the integrated S3 board. No generated build binaries are
stored in this repository and no automatic upload is performed.

Primary references:
- https://www.lcdwiki.com/3.5inch_ESP32-S3_Display
- https://www.lcdwiki.com/res/ES3C35P/ESP32-S3%E5%8E%9F%E7%90%86%E5%9B%BE.pdf
- https://github.com/78/xiaozhi-esp32/tree/main/main/boards/lcdwiki-es3c35p

Software compilation is not a physical display/touch/GPS test. Follow
[the current integrated-board checklist](DEVICE_TEST_CHECKLIST.md).

Latest software verification (2026-10-15): exact main revision
`664b8232c6e89ddce59abfcb43b0055ec8e814dacc0d4830f4136ae463cfc8fc`
builds at 708,055 program bytes and 108,348 static RAM bytes. Routing loading
is incremental and cancellable. This supersedes the historical figures below.
XIAO firmware remains a separate project; no firmware was uploaded here.

Preparation verification (2026-10-14, launcher/navigation update): S3 build passed
on core 3.3.11/LovyanGFX 1.2.26: 679,475 bytes program (21%), 87,340 bytes static
RAM (26%). All host tests passed, including 81 offline routing/explicit-session/
WAV checks and 49 0x55 touch checks; 40 Python map/contour/routing tests passed. All 63
panel initialization commands/parameters/delays were compared with the ES3C35P
reference. These checks do not substitute for physical launcher/audio/navigation
tests. The user's existing display/GPS were already working before this update.
