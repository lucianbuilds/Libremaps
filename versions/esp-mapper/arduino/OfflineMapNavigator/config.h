#pragma once

// Map Navigator -- hardware and behavior settings.
// Change this file for a different board or wiring arrangement.

// Standard ESP32-WROOM DevKit + Hosyond 3.5" MSP3526 SPI IPS module.
// ST7796U display, FT6336U capacitive touch. Not the integrated CYD board.
#define CONFIG_SCREEN_ROTATION 1       // landscape: 480 x 320
#define CONFIG_BACKLIGHT_PIN -1        // LED left disconnected: always on
#define CONFIG_TOUCH_SDA_PIN 21        // via 3.3V/5V I2C level shifter
#define CONFIG_TOUCH_SCL_PIN 22        // via 3.3V/5V I2C level shifter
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
#define CONFIG_GPS_RX_PIN 25
#define CONFIG_GPS_BAUD 9600
#define CONFIG_GPS_RX_BUFFER_BYTES 4096  // tolerate SD/display work between reads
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
#define CONFIG_SEARCH_INDEX "/search/places.csv"
#define CONFIG_ROUTE_PATH "/routes/active.gpx"
#define CONFIG_ROUTE_INDEX_PATH "/routes/active.rte"
#define CONFIG_MAX_ROUTE_SOURCE_POINTS 200000UL
#define CONFIG_WAYPOINT_PATH "/waypoints/saved.csv"
#define CONFIG_BOOKMARK_PATH "/bookmarks/saved.csv"
#define CONFIG_BATTERY_ADC_PIN -1      // DevKit has no battery sensing/charger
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
#define CONFIG_WEATHER_NOTE_PATH "/notes/weather.txt"
// Oakland daylight time is UTC-7; select UTC-8 in settings in winter.
#define CONFIG_UTC_OFFSET_MINUTES -420
// Optional physical buttons: GPIO to GND, active-low. -1 leaves them disabled.
#define CONFIG_LOCATE_BUTTON_PIN -1
#define CONFIG_BACK_BUTTON_PIN -1
// Optional level-mounted HMC5883L/QMC5883L. Configure pins and calibration.
#define CONFIG_COMPASS_SDA_PIN -1
#define CONFIG_COMPASS_SCL_PIN -1
#define CONFIG_COMPASS_DECLINATION_DEG 0.0f
#define CONFIG_COMPASS_OFFSET_X 0.0f
#define CONFIG_COMPASS_OFFSET_Y 0.0f
#define CONFIG_COMPASS_SCALE_X 1.0f
#define CONFIG_COMPASS_SCALE_Y 1.0f
#define CONFIG_COMPASS_CALIBRATED 0
#define CONFIG_MAX_SEARCH_RESULTS 12
#define CONFIG_MAP_EDGE_PRELOAD_E6 15000  // retained as a margin for tile changes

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
#define CONFIG_ENABLE_TRACK_RECORDING 1
#define CONFIG_TRACK_LOG_PATH "/tracks/current.csv"
