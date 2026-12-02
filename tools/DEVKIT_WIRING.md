# ESP32 DevKit + Hosyond 3.5-inch capacitive display

Legacy profile only: set CONFIG_BOARD_PROFILE=0. For the new integrated ESP32-S3
ES3C35P, use S3_FLASHING.md instead. These external wires must not be used on it.

Target: classic ESP32-WROOM-32 DevKit (not ESP32-S3/C3), Hosyond ST7796U
320×480 SPI IPS capacitive module, corresponding to LCDWIKI MSP3526. Check the
labels on your module; similarly named parallel/resistive screens are different.

Use short wires, common ground, and power off while wiring. The module requires
5 V power; ESP32 signals must remain 3.3 V. Do not connect 5 V to an ESP32 GPIO.
The DevKit USB 5V/VIN output may supply the module only if that board exposes the
USB rail there and has enough current capacity. Do not attach two competing 5 V
supplies or assume every VIN pin is a regulated output. GPS power must follow
the GPS manufacturer's voltage requirement.

## Display and SD wiring

| Module label | ESP32 connection |
| --- | --- |
| VCC | Suitable regulated 5 V supply |
| GND | GND, shared with DevKit and GPS |
| LCD_CS | GPIO27 |
| LCD_RST | GPIO33 |
| LCD_RS / DC | GPIO26 |
| SDI / MOSI | GPIO23 |
| SCK | GPIO18 |
| SDO / MISO | GPIO19 |
| SD_CS | GPIO5 |
| LED | Leave disconnected initially; backlight stays on |

The display and card use the **same SPI bus** with separate chip selects. The
sketch passes TFT_eSPI's SPI instance to SD rather than initializing another bus
over the display. SPI transactions switch speeds safely. Initial display speed
is 27 MHz, card speed 10 MHz; lower these for long wires or marginal connections.
Do not hold display transactions open around code that reads the SD card.

## Capacitive touch wiring

Use a bidirectional, open-drain I2C level shifter (for example a suitable BSS138
module) between the ESP32 and the display's touch header. Connect its LV to
ESP32 3.3 V, HV to the module's 5 V supply, and GND to the common ground.

| Touch header | Level shifter | ESP32 |
| --- | --- | --- |
| CTP_SDA | HV channel 1 → LV channel 1 | GPIO21 |
| CTP_SCL | HV channel 2 → LV channel 2 | GPIO22 |
| CTP_RST | Leave disconnected; onboard pull-up | None |
| CTP_INT | Leave disconnected; firmware polls | None |

The published module schematic has BSS138 level conversion and external-side
SDA/SCL pull-ups to VCC. When VCC is 5 V those header lines can idle at 5 V, so
do not rely on the listing's general “3.3 V compatible” wording to protect an
ESP32's inputs. The extra level shifter keeps the ESP32 side at 3.3 V. If your
revision differs, confirm its circuit/idle voltages before changing this setup.

The included FT6336U driver checks chip ID 0x64 at address 0x38. Single-finger
tap, drag, double-tap and hold use the existing map interface. Two-finger input
is ignored/cancels the gesture; pinch zoom is not implemented. Failed I2C reads
cancel gestures instead of activating controls with stale coordinates. A missing
panel is retried once per second. GPS / battery health includes touch status.

## GPS, power and optional controls

GPS TX (3.3 V logic) → GPIO25; GPS GND → common GND. No GPS RX connection is
needed. The GPS must emit NMEA or 92-byte UBX-NAV-PVT for live positions;
baud/protocol detection is automatic. The sketch does not send configuration
commands. Existing map, route, elevation and saved-data folders remain usable.

Battery, USB sense and charging inputs default disabled. Follow README.md before
enabling their config.h pins. A DevKit cannot infer charging from its USB cable.
Backlight control also defaults disabled: themes work, but the screen cannot dim
with LED disconnected. Only enable CONFIG_BACKLIGHT_PIN on an unused pin after
confirming the module LED input's electrical limits and adding the appropriate
buffer/level interface if needed; never drive LED current directly from a GPIO.
Optional Locate/Back buttons go to unused configured GPIOs and GND. Ordinary
gloves generally do not operate capacitive touch even with large UI controls.

## Arduino IDE and first test

1. Install ESP32, TFT_eSPI and TinyGPSPlus through Arduino IDE.
2. Replace TFT_eSPI/User_Setup.h with this project's new TFT_eSPI_User_Setup.h.
3. Open arduino/OfflineMapNavigator/OfflineMapNavigator.ino; select ESP32 Dev
   Module, 4 MB flash/default partitions, and the DevKit's COM port. Upload.
4. Test all four touch corners in both orientations. Native coordinate flags in
   config.h allow swap/invert correction if the panel's mounting differs.
5. Check SD map loading and search while GPS receives fixes. Check colors and
   display boundaries; ST7796 inversion/color-order may vary by panel revision.
   The supplied setup uses BGR and inversion ON, matching the vendor IPS example.
6. Follow DEVICE_TEST_CHECKLIST.md before a field hike; keep independent navigation.

Primary hardware references:
- [Module pinout/specification](https://www.lcdwiki.com/3.5inch_IPS_SPI_Module_ST7796)
- [Module schematic](https://www.lcdwiki.com/res/MSP3525_MSP3526/3.5inch_SPI_Module_MSP3525_MSP3526_Schematic.pdf)
- [Espressif FT6336U reference driver](https://github.com/espressif/esp-iot-solution/tree/master/components/display/lcd_touch/esp_lcd_touch_ft6336u)
