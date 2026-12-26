// Camera data download page (Settings > Maps) and online search results (Maps > Search).
// Included by OfflineMapNavigator.cpp after the drawing helpers.

namespace online {
void openCameraData() {
  CameraSync::readManifest(sdReady);
  page = Page::CameraData;
}
void renderCamera() {
  pageHeader("Camera data");
  const int W = screenWidth();
  char line[96];
  tft.setTextColor(C_TEXT, C_BG);
  snprintf(line, sizeof(line), "Stored: %lu cameras in %lu tiles", (unsigned long)CameraSync::totalRecords, (unsigned long)CameraSync::totalTiles);
  tft.drawString(line, 12, 50, 2);
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("ALPR cameras mapped in OpenStreetMap", 12, 72, 2);
  tft.drawString("Area around the map position:", 12, 98, 2);
  const int bw = (W - 40) / 3;
  static const uint8_t radii[3] = {25, 50, 100};
  for (int i = 0; i < 3; ++i) {
    char label[12];
    formatDistance(radii[i] * 1000.0f, label, sizeof(label));
    roundedButton(10 + i * (bw + 10), 120, bw, 40, label, CameraSync::radiusKm == radii[i] ? C_BLUE : C_CARD);
  }
  roundedButton(10, 170, W - 20, 48, CameraSync::busy() ? "Working..." : "Download cameras", CameraSync::busy() ? C_CARD : C_GOOD);
  tft.setTextColor(CameraSync::phase == CameraSync::Phase::Failed ? C_ALERT : C_TEXT, C_BG);
  const int chars = isPortrait() ? 36 : 56;
  const char *s = CameraSync::status;
  for (int row = 0; row < 2 && strlen(s) > size_t(row * chars); ++row) {
    char part[64];
    snprintf(part, sizeof(part), "%.*s", chars, s + row * chars);
    tft.drawString(part, 12, 226 + row * 20, 2);
  }
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Sends the area to overpass-api.de. Adds only.", 12, screenHeight() - 30, 1);
}
void tapCamera(int x, int y) {
  if (y < 48 && x < 100) { page = Page::AppSettings; return; }
  if (CameraSync::busy()) return;
  const int W = screenWidth(), bw = (W - 40) / 3;
  if (y >= 120 && y < 160) {
    static const uint8_t radii[3] = {25, 50, 100};
    const int i = constrain((x - 10) / (bw + 10), 0, 2);
    CameraSync::radiusKm = radii[i];
  } else if (y >= 170 && y < 218) {
    if (!sdReady) { showNotice("SD card required"); return; }
    if (!WifiLink::connected()) { showNotice("Join a Wi-Fi network first"); return; }
    const GeoPoint p = displayedPosition();
    CameraSync::start(roundf(p.latE6 / 1e5f) / 10.0f, roundf(p.lonE6 / 1e5f) / 10.0f, CameraSync::radiusKm);
  }
}
// One download step after the screen has been drawn.
void poll() {
  if (CameraSync::busy() && CameraSync::poll(sdReady)) {
    if (CameraSync::phase == CameraSync::Phase::Done) cameraAlerts.refresh();
    screenDirty = true;
  }
}

void renderResults() {
  pageHeader("Online results");
  tft.setTextColor(C_MUTED, C_BG);
  char line[80];
  snprintf(line, sizeof(line), "\"%s\"", OnlineSearch::query);
  drawFittedText(line, 12, 44, screenWidth() - 24, 2);
  if (OnlineSearch::pending || !OnlineSearch::done) { tft.setTextColor(C_TEXT, C_BG); tft.drawString("Searching online...", 12, 80, 2); return; }
  if (OnlineSearch::failed) { tft.setTextColor(C_ALERT, C_BG); tft.drawString("Search failed. Check Wi-Fi and try again.", 12, 80, 2); return; }
  if (!OnlineSearch::count) { tft.setTextColor(C_TEXT, C_BG); tft.drawString("No places found.", 12, 80, 2); return; }
  const int rowH = listRowHeight(), top = 70;
  const int rows = (screenHeight() - top - 56) / rowH;
  for (int r = 0; r < rows && listOffset + r < OnlineSearch::count; ++r) {
    const auto &h = OnlineSearch::hits[listOffset + r];
    const int y = top + r * rowH;
    roundedButton(10, y, screenWidth() - 20, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(h.name, 20, y + 4, screenWidth() - 40, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    drawFittedText(h.detail, 20, y + rowH - 22, screenWidth() - 40, 1);
  }
  listPagerSized(listOffset, OnlineSearch::count, rows);
}
void tapResults(int x, int y) {
  if (y < 48 && x < 100) { page = Page::Search; return; }
  if (!OnlineSearch::done || OnlineSearch::failed || !OnlineSearch::count) return;
  const int rowH = listRowHeight(), top = 70;
  const int rows = (screenHeight() - top - 56) / rowH;
  if (y >= screenHeight() - 52) {
    if (x < 90) listOffset = listOffset >= rows ? listOffset - rows : 0;
    else if (x > screenWidth() - 90 && listOffset + rows < OnlineSearch::count) listOffset += rows;
    return;
  }
  if (y < top) return;
  const int i = listOffset + (y - top) / rowH;
  if ((y - top) / rowH >= rows || i >= OnlineSearch::count) return;
  const auto &h = OnlineSearch::hits[i];
  GeoPoint point{};
  point.latE6 = (int32_t)lround(h.lat * 1e6);
  point.lonE6 = (int32_t)lround(h.lon * 1e6);
  previewDestination(point, h.name);
  if (sdReady) maps.selectFor(view.center);
}
void request() {
  if (!searchQuery[0]) { showNotice("Type a place name first"); return; }
  const GeoPoint p = displayedPosition();
  OnlineSearch::request(searchQuery, p.latE6 / 1e6f, p.lonE6 / 1e6f);
  listOffset = 0;
  page = Page::OnlineResults;
}
void pollSearch() {
  if (OnlineSearch::poll()) screenDirty = true;
}
}  // namespace online
