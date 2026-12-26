#pragma once

// Map Navigator -- hardware and behavior settings.
// Change this file for a different board or wiring arrangement.

// 1 = integrated Hosyond/LCDWIKI ES3C35P ESP32-S3, ST77922 QSPI, 0x55 touch.
// 0 = previous ESP32-WROOM DevKit + external MSP3526 ST7796U / FT6336U.
#ifndef CONFIG_BOARD_PROFILE
#define CONFIG_BOARD_PROFILE 1
#endif
#define CONFIG_SCREEN_ROTATION 1       // landscape: 480 x 320
#define CONFIG_DEFAULT_MAP_QUALITY 50 // 0 Fast, 25 Light, 50 Balanced, 75 Detailed, 100 Full
#if CONFIG_BOARD_PROFILE == 1
#define CONFIG_BACKLIGHT_PIN 41
#define CONFIG_TOUCH_SDA_PIN 38
#define CONFIG_TOUCH_SCL_PIN 39
#define CONFIG_TOUCH_RESET_PIN 48
#define CONFIG_BATTERY_ADC_PIN 8
#define CONFIG_GPS_RX_PIN 46            // ESP RX <- GPS TX (user's current wiring)
#define CONFIG_GPS_TX_PIN 45            // ESP TX -> BN-220 RX; optional commands
#define CONFIG_LCD_CS 10
#define CONFIG_LCD_SCK 12
#define CONFIG_LCD_D0 11
#define CONFIG_LCD_D1 13
#define CONFIG_LCD_D2 14
#define CONFIG_LCD_D3 9
#define CONFIG_LCD_HZ 40000000
#define CONFIG_LCD_MADCTL 0x00          // supplier native portrait/color order
#define CONFIG_LCD_INVERT 1             // ST77922 supplier profile requires INVON
#define CONFIG_SDMMC_CLK 5
#define CONFIG_SDMMC_CMD 4
#define CONFIG_SDMMC_D0 6
#define CONFIG_SDMMC_D1 7
#define CONFIG_SDMMC_D2 2
#define CONFIG_SDMMC_D3 3
#define CONFIG_AUDIO_AMP_PIN 1 // active LOW; keep HIGH when idle
#define CONFIG_AUDIO_MCLK 17
#define CONFIG_AUDIO_BCLK 18
#define CONFIG_AUDIO_WS 21
#define CONFIG_AUDIO_DOUT 15
#define CONFIG_AUDIO_DIN 16 // ES8311 ADC data (microphone); confirmed with the serial micprobe command
#else
#define CONFIG_BACKLIGHT_PIN -1        // LED left disconnected: always on
#define CONFIG_TOUCH_SDA_PIN 21        // via 3.3V/5V I2C level shifter
#define CONFIG_TOUCH_SCL_PIN 22        // via 3.3V/5V I2C level shifter
#define CONFIG_TOUCH_RESET_PIN -1
#define CONFIG_BATTERY_ADC_PIN -1
#define CONFIG_GPS_RX_PIN 46
#define CONFIG_GPS_TX_PIN -1
#endif
#if CONFIG_BOARD_PROFILE == 1
#define CONFIG_MAP_CACHE_BYTES (2UL*1024*1024) // bounded PSRAM LRU; SD fallback
#else
#define CONFIG_MAP_CACHE_BYTES 0
#endif
#define CONFIG_TOUCH_SWAP_AXES 0       // native portrait coordinate correction
#define CONFIG_TOUCH_INVERT_X 0
#define CONFIG_TOUCH_INVERT_Y 0

// Display and module SD slot share the very same TFT_eSPI SPI instance.
#define CONFIG_SD_CS 5
#define CONFIG_SD_SCK 18
#define CONFIG_SD_MISO 19
#define CONFIG_SD_MOSI 23
#define CONFIG_SD_HZ 10000000          // conservative initial speed for wires

// GPS: connect the receiver's TX (3.3 V logic) to this exposed GPIO input.
#define CONFIG_GPS_BAUD 9600
#define CONFIG_GPS_RX_BUFFER_BYTES 4096  // tolerate SD/display work between reads
// Confirmed design: this Arduino touchscreen is a UART client of a compact
// SECOND MCU running Meshtastic (proposed: XIAO ESP32S3 + Wio-SX1262 kit).
// No bare-radio driver or PlatformIO port is needed on the touchscreen.
// The radio MUST have its Protobuf API configured before wiring/Connect.
#ifndef CONFIG_MESH_EXTERNAL_NODE_ENABLED
#define CONFIG_MESH_EXTERNAL_NODE_ENABLED 1
#endif
#if CONFIG_BOARD_PROFILE == 1
// UART header (RXD0 = IO44, TXD0 = IO43). The XIAO gateway firmware finds which of its
// D1/D2/D3 pads the TX wire lands on, so the XIAO end needs no fixed pin choice.
#define CONFIG_MESH_RX_PIN 44 // ESP RX <- XIAO, 3.3V only
#define CONFIG_MESH_TX_PIN 43 // ESP TX -> XIAO
// One-wire half-duplex: only GPIO44 <-> XIAO D3 has a working connection on this unit
// (2026-12-02). TX and RX share it (open drain). The GPIO43 wire is not used.
#define CONFIG_MESH_ONEWIRE_PIN 44
#else
#define CONFIG_MESH_RX_PIN 32
#define CONFIG_MESH_TX_PIN 33
#define CONFIG_MESH_ONEWIRE_PIN 32
#endif
#define CONFIG_MESH_BAUD 115200 // must match the RADIO's Protobuf API baud
#define CONFIG_MESH_RX_BUFFER_BYTES 8192
// Even the optional external-node UART stays OFF at boot until Connect.
#define CONFIG_GPS_AUTO_DETECT 1
#define CONFIG_GPS_DETECT_WINDOW_MS 1200UL // per rate; repeat until protocol found
#define CONFIG_GPS_STALE_MS 5000UL
#define CONFIG_GPS_SPEED_STALE_MS 2000UL
// Plausibility bounds, not measured GPS accuracy. Stable distant fixes need
// confirmations before navigation resumes; confirmed jumps mark a track gap.
#define CONFIG_GPS_MAX_SPEED_MPS 60.0f
#define CONFIG_GPS_SPEED_MARGIN_MPS 8.0f
#define CONFIG_GPS_JUMP_SLACK_METERS 30.0f
#define CONFIG_GPS_REACQUIRE_MS 30000UL
#define CONFIG_GPS_CONFIRM_INTERVAL_MS 750UL
#define CONFIG_GPS_CONFIRM_FIXES 3
#define CONFIG_GPS_MIN_REDRAW_METERS 12.0f
#define CONFIG_GPS_STATIONARY_SPEED_KMPH 2.5f
#define CONFIG_GPS_STATIONARY_DEADBAND_METERS 15.0f
#define CONFIG_LOW_POWER_REDRAW_METERS 18.0f

// SD card layout. All map data lives on the card, never in firmware flash.
#define CONFIG_MAPS_DIR "/maps"
#define CONFIG_MAP_INDEX "/maps/index.csv"
#define CONFIG_ROUTER_MEMORY_BYTES (6UL*1024*1024) // temporary graph/search + final path overlap; map-data cache PAUSED
#define CONFIG_ROUTER_UI_RESERVE_BYTES (1024UL*1024) // leave current free PSRAM headroom for UI/other work
#define CONFIG_BOOT_NEIGHBOR_TILES 2 // center plus at most two neighbors; never all packs
#define CONFIG_SEARCH_INDEX "/search/places.csv"
#define CONFIG_ROUTE_PATH "/routes/active.gpx"
#define CONFIG_ROUTE_INDEX_PATH "/routes/active.rte"
#define CONFIG_MAX_ROUTE_SOURCE_POINTS 200000UL
#define CONFIG_WAYPOINT_PATH "/waypoints/saved.csv"
#define CONFIG_BOOKMARK_PATH "/bookmarks/saved.csv"
#define CONFIG_BATTERY_DIVIDER_RATIO 2.0f
#define CONFIG_BATTERY_EMPTY_V 3.30f
#define CONFIG_BATTERY_FULL_V 4.20f
#define CONFIG_BATTERY_SAMPLES 12
// For USB detection, add a 100k/100k divider from USB-only 5V to
// GPIO35 (5V--100k--GPIO35--100k--GND). Set to 35 after wiring; -1 disables it.
#define CONFIG_USB_POWER_DETECT_PIN -1
#define CONFIG_USB_POWER_ACTIVE_HIGH 1
// Optional TP4054 charge-status sensing, correctly conditioned to 3.3 V logic.
// USB presence alone does not reveal whether the battery is charging.
#define CONFIG_CHARGE_DETECT_PIN -1
#define CONFIG_CHARGE_ACTIVE_HIGH 0
#define CONFIG_LOW_BATTERY_PERCENT 15.0f
#define CONFIG_OFF_ROUTE_METERS 50.0f
#define CONFIG_OFF_ROUTE_DELAY_MS 5000UL
#define CONFIG_BACKTRACK_ARRIVAL_METERS 20.0f
#define CONFIG_TRACK_GAP_METERS 100.0f
#define CONFIG_TRACK_MAX_FIX_GAP_MS 30000UL // trusted-fix outage starts a new segment
#define CONFIG_ALTITUDE_CHANGE_METERS 5.0f
#define CONFIG_ELEVATION_DIR "/elevation"
// Oakland daylight time is UTC-7; select UTC-8 in settings in winter.
#define CONFIG_UTC_OFFSET_MINUTES -420
// Optional physical buttons: GPIO to GND, active-low. -1 leaves them disabled.
#define CONFIG_LOCATE_BUTTON_PIN -1
#define CONFIG_BACK_BUTTON_PIN -1
// Home button: the BOOT button (GPIO0) goes to the home screen. It is read only after boot.
#define CONFIG_HOME_BUTTON_PIN 0
// Optional level-mounted HMC5883L/QMC5883L. Configure pins and calibration.
#define CONFIG_COMPASS_SDA_PIN -1
#define CONFIG_COMPASS_SCL_PIN -1
#define CONFIG_COMPASS_DECLINATION_DEG 0.0f
#define CONFIG_COMPASS_OFFSET_X 0.0f
#define CONFIG_COMPASS_OFFSET_Y 0.0f
#define CONFIG_COMPASS_SCALE_X 1.0f
#define CONFIG_COMPASS_SCALE_Y 1.0f
#define CONFIG_COMPASS_CALIBRATED 0
#define CONFIG_MAX_SEARCH_RESULTS 64 // bounded nearest matches; populated incrementally

// Initial view when a GPS fix has not arrived yet.
#define CONFIG_DEFAULT_LAT_E6 37801700L
#define CONFIG_DEFAULT_LON_E6 -122272800L
#define CONFIG_DEFAULT_METERS_PER_PIXEL 7.5f
#define CONFIG_MIN_METERS_PER_PIXEL 1.0f
#define CONFIG_MAX_METERS_PER_PIXEL 400.0f
#define CONFIG_DEFAULT_IMPERIAL_UNITS 1
#define CONFIG_DEFAULT_GLOVE_CONTROLS 0
#define CONFIG_DEFAULT_LOW_POWER 0

// Rendering behavior.
#define CONFIG_BACKLIGHT_BRIGHTNESS 255
#define CONFIG_BACKLIGHT_PWM_HZ 25000 // keep brightness switching above the audible range
#define CONFIG_WAYPOINT_METERS_PER_PIXEL 2.0f
#define CONFIG_ENABLE_TRACK_RECORDING 1
#define CONFIG_TRACK_LOG_PATH "/tracks/current.csv"
