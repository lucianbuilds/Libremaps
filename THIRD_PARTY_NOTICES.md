# Third-party notices

The separate `xiao_gateway` project patches GPL-3.0 Meshtastic firmware; its
upstream pin, source reconstruction, notices and full license are retained in
that folder. It is not part of the touchscreen Arduino build. See
[XIAO notices](xiao_gateway/THIRD_PARTY_NOTICES.md).

The ES8311 clock/power register setup in `VoicePlayer.cpp` was checked/adapted
against Espressif's ES8311 codec driver, Copyright 2023 Espressif Systems
(Shanghai) CO LTD, under Apache License 2.0:
https://github.com/espressif/esp-adf/blob/release/v2.x/components/esp_codec_dev/device/es8311/es8311.c
The playback/WAV/task implementation is separate project code. The upstream
license text is retained in `tools/licenses/Apache-2.0.txt`.

OpenStreetMap-derived routing packs use data © OpenStreetMap contributors,
licensed under the Open Data Commons Open Database License (ODbL) 1.0:
https://www.openstreetmap.org/copyright
Generated reports retain this attribution. The Windows-generated English voice
prompts are local speech synthesis output, not clips copied from a navigation
product or proprietary voice pack.

ALPR camera tiles (`sdcard/cameras/`, the copy in
`versions/esp-mapper/sd-map-builder/assets/cameras/`, and `drive/camera-health.bin`)
are built from OpenStreetMap nodes and ways tagged `surveillance:type=ALPR`.
Map data © OpenStreetMap contributors, licensed under the ODbL 1.0:
https://www.openstreetmap.org/copyright
Keep this attribution with any copy of the camera data you share. The camera
health file stores a source date of 0 because the original date is not recorded.

The ES3C35P register initialization values in
`arduino/OfflineMapNavigator/ST77922_Init.h` are adapted from the ES3C35P board
implementation in https://github.com/78/xiaozhi-esp32 (accessed 2026-10-14).
Touch register definitions were checked against the same board implementation.
The native QSPI transport is independently implemented using ESP-IDF's SPI API.

MIT License

Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd.
Copyright (c) 2025 Project Contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

The Bike app's fonts in `arduino/OfflineMapNavigator/BikeFonts.h` are rendered by
`tools/make_bike_fonts.py` from Roboto (Copyright 2011 The Roboto Project Authors,
SIL Open Font License 1.1, text in `tools/licenses/OFL-1.1-Roboto.txt`) and Google's
Material Icons (Apache License 2.0, text in `tools/licenses/Apache-2.0.txt`).

LovyanGFX is a separately installed graphics dependency, under its upstream
FreeBSD license: https://github.com/lovyan03/LovyanGFX/blob/master/license.txt.
Other installed Arduino libraries retain their respective upstream licenses.

## Online services

The device contacts these public services only when you use the matching feature over Wi-Fi.
It sends no device identifier or account.

- Open-Meteo (forecasts, city search): https://open-meteo.com, CC BY 4.0 data.
- MET Norway Locationforecast (forecast fallback): https://api.met.no, CC BY 4.0.
- Overpass API and OpenStreetMap Nominatim (camera download, Search Online): data (c)
  OpenStreetMap contributors, ODbL, https://www.openstreetmap.org/copyright.
- Pollinations text API (default Assistant service): https://pollinations.ai. Messages are
  processed by that service and its model providers under their own terms.
