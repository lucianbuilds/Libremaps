# Hosyond ES3C35P backcountry phone — device verification

Software compilation and host tests do not prove touchscreen, GPS reception,
sensor wiring, SD latency, or battery endurance on the physical device. These
checks are the remaining evidence needed before treating this as your navigator.
Use a familiar short route and keep an independent navigation reference during
the test. No firmware upload is performed by the computer-side test tools.

## Record the setup

Record the integrated ES3C35P PCB/display revision, GPS model/protocol/baud,
SD brand/capacity, installed compass model and pins (if any), battery capacity
and verified power arrangement. Follow [S3_FLASHING.md](S3_FLASHING.md), not the
legacy DevKit/ST7796/CYD wiring. The current board has an ST77922 QSPI panel,
capacitive touch and SDMMC already connected. Do not add the old touch level
shifter or change internal display wiring.

Upload the touchscreen sketch through Arduino IDE only after a successful
Verify. Keep `xiao_gateway` separate; do not upload its image to the touchscreen.
Copy maps, search, elevation, routing and audio to SD as needed; preserve existing
waypoints, tracks and bookmarks. Put a real planned GPX at `/routes/active.gpx`;
the app creates its derived index. Routing is a separate starter-region download,
not automatically the same coverage/date as drawing maps.

## Display and touch

- First boot with a fresh flash (no setupDone key): the eight setup steps appear
  in order. Verify each row is tappable in landscape and portrait, in normal and
  glove mode, that Back returns one step, that Skip setup ends setup, and that a
  restart after finishing does not show setup again.
- Settings → Clock: switch between 12- and 24-hour. The top bar and the Daylight
  sunrise and sunset must change. Exported coordinate and timestamp files stay
  24-hour.
- In landscape and portrait, verify all four corners respond correctly, no
  white/static strips appear, and the map geometry fills the entire display.
- Open every sidebar/settings/list page and use Prev/Next. Blank spaces must not
  activate unseen entries. Check normal and glove controls, including keyboard
  More/Space/Delete/Save, search categories, Clear and result selection.
- Drag, double-tap, hold to save a map pin, then Locate. Verify map pins use the
  held location and Locate returns to the accepted GPS location.
- Check Light/Night/Red themes and units; restart and verify settings persist.
- Check backlight dimming in normal/low-power and day/night settings. The
  integrated backlight is GPIO41, with 25 kHz PWM; do not disconnect the panel.
- Check startup touch health and recovery after a normal reboot. Do not unplug
  internal touch/display cables while powered. A controlled touch-failure replay
  must not leave a stale tap/hold active. Ordinary gloves are not expected to work;
  test capacitive gloves or
  physical controls. Check touch health status and both orientation corner maps.
- Measure redraw time in downtown Oakland and in a sparse area at near/far zoom.

## Wi-Fi

- Fresh boot: Wi-Fi is off and no Wi-Fi icon shows in the top bar.
- Settings → Wi-Fi → turn on: the list fills with networks within about five
  seconds. Scan again repeats the scan. The page marks networks as Connected,
  Saved, Locked or Open.
- Join an open network and a secured one with a password typed on the keyboard.
  A wrong password must time out with the network unjoined, not show Connected.
- While connected, the top bar shows a Wi-Fi icon with 1–3 bars that changes as
  the signal moves. Turn Wi-Fi off: the icon disappears and the radio stops.
- Set On at boot, restart, and verify Wi-Fi comes back on; clear it and verify
  Wi-Fi stays off after restart.
- Check the Wi-Fi icon in glove mode and landscape and portrait.

## GPS and route guidance

- Start the mapper with GPS powered off. After a minute, power a receiver
  emitting at a different supported baud than CONFIG_GPS_BAUD. Check discovery
  continues while UI controls respond, then locks to the correct rate. A valid
  protocol with no satellite fix must keep that rate. Repeat with auto-detection
  disabled: only the configured rate should be used. Do not alter wiring live;
  use a separately safe GPS power switch or a controlled serial replay.

- With a receiver that emits 92-byte UBX-NAV-PVT, verify binary-only navigation,
  valid UTC, altitude and speed against the receiver/reference. Health must
  label dilution PDOP, not HDOP. A no-fix packet must pause live guidance; 2D
  fixes must not supply GPS altitude. In a controlled replay, check corrupt or
  partial packets do not change position, identical iTOW packets cannot keep
  GPS fresh, and mixed NMEA resumes after binary epochs stop. Unsupported binary
  messages alone show no fix. Optional direct-GPS command controls require an
  explicit enable/probe/readback; leave them off for the initial receive-only test.

- Check satellites, HDOP, fix age, detected baud/protocol, and live coordinates
  against an independent reference. Without received fixes, show WAIT/STALE,
  not a live blue dot. Unplugging GPS must produce a stale indication.
- Remain stationary for five minutes: normal small GPS/speed drift must not
  trigger continuous map redraws. Walk: accepted movement must move the dot and
  following view. Check GPS stays fresh during dense-map redraws.
  Repeat while searching the full Oakland index and loading a long GPX. Compare
  fix age before/after each operation; the cooperative receive service is
  software-tested but actual SD/display latency must be checked on the ES3C35P.
- Verify the GPS CHECK state using a controlled serial replay of an isolated
  distant fix:
  live guidance, GPS Mark and recording must pause without moving the trusted
  position. Returning to nearby fixes resumes navigation. Three spaced stable
  distant fixes may reacquire but must mark a track gap; backtrack must never
  cross that gap into an older segment. Also replay missing speed fields: stale speed
  must display unavailable and cannot provide moving GPS heading. These checks
  do not validate a consistently wrong receiver position.
- Stop RMC while continuing GGA in a controlled receiver replay. Daylight must
  become unavailable after five seconds without a fresh date. Conversely, stop
  GGA while continuing RMC: stale satellite/HDOP values must show unavailable.
  With GPS unplugged, emergency home guidance must say it uses the last fix.
- Follow a GPX containing more than 384 points and switchbacks. Verify the
  original line is drawn, being on a switchback does not falsely alert, remaining
  distance follows the source route, and an out-and-back selects the correct leg.
- On a familiar safe spot, leave the route by more than the configured 50 m.
  The visual OFF ROUTE alert should appear after five seconds; returning clears
  it. GPX/backtrack do not produce road-junction spoken instructions. No automatic
  emergency transmission is implemented. Road navigation voice is checked below.
- Restart and reload the GPX. A missing/corrupt derived index must disable
  guidance and offer reload, never quietly use a simplified fallback.

## Offline road navigation and voice

- Search/select a place and load a waypoint: both must remain silent previews.
  Only the final Navigate action may load `/routing` and start spoken guidance.
- Use both Driving and Walking packs. During SD reading, node/road/turn checks
  and search, verify the displayed stage/progress and touch response. Cancel or
  Back must free the pending route; restarting must work. Home may leave the
  explicitly requested calculation running. Record loading time and worst touch
  delay. A slow/faulty SD read can still block temporarily.
- Test a missing/corrupt pack on a copied test card: show an error, restore the
  map cache, and never draw or speak a partial route. End, destination red X,
  double-tap or a new target must stop voice. No current fix means no new turns.
- Check the supplied WAV clips at low volume on the built-in speaker. Compare
  maneuver text, route shape and timing with a known safe route and road signs.
  Use a passenger/operator when driving; never operate this touchscreen as driver.
  Do not interpret a no-route result as proof that real travel is impossible.

## Separate XIAO GPS / Meshtastic node (after arrival)

Use [XIAO_GPS_SETUP.md](XIAO_GPS_SETUP.md) for the exact proposed pads, configuration
order and acceptance checks. Confirm the actual received kit before flashing or
wiring. Configure Serial **PROTO before attaching the inter-board UART**. Use
separate USB supplies plus common ground for the initial bench test; do not join
power rails or attach a battery until the combined power arrangement is verified.
Power off before moving GPS wires. Fit the correct antenna before transmitting.

- Confirm the main app does not open UART at boot or switch GPS sources itself.
  Explicitly select XIAO gateway GPS and Connect. Verify position, original fix
  age and loss-of-fix behavior; a remembered mesh node position is not live GPS.
- Disconnect/reboot the node in a controlled test. The main display must become
  stale and mute turns, without drawing a false connecting track segment.
- Using another authorized Meshtastic node on the intended channel, send and
  receive reviewed text. Verify destination/channel and acknowledgement meaning;
  a local API acknowledgement is not proof that a person received a message.
  Check chat history opt-in, SD failure reporting and recovery after reconnect.
- Confirm ordinary GPS/mesh traffic does not cause unsolicited messages or
  emergency broadcasts. Check GPS remains fresh during map redraw, search,
  route loading and receiving chat. Record any packet loss or UI stalls.

## Saved data and backtrack

- Save each waypoint type, home and named bookmarks. Restart, open the lists,
  select destinations, and verify coordinates/zoom and home return information.
- Record a short hike with turns, restart, and Backtrack. Targets must visit the
  original recorded turns and start in reverse order; recording pauses during
  and after Backtrack. Starting a new hike archives the prior track and backup.
- On a copied test trail, restart and resume recording: the first appended point
  must have a segment break, even nearby. A trusted-fix outage of at least the
  configured 30 seconds must similarly break the next recorded segment without
  adding the unknown gap to distance or ascent/descent. Check shorter dropouts
  separately; sampled straight lines do not establish the exact traveled path.
  Confirm the pre-restart trail is usable for Backtrack before appending, but
  a saved explicit gap prevents guidance across the entire broken trail. After
  recording at least two points in the latest segment, Backtrack should follow
  that segment only: remaining distance says “to gap,” older segments are not
  highlighted, and arrival at the boundary stops with a gap warning. Verify
  this with a latest segment longer than the 384-point display cache too.
  Startup with an existing trail must show recording paused; GPS acquisition
  alone must not append to it before Backtrack can be selected. Enabling
  recording in Settings deliberately resumes with a break. New hike archives
  the old trail and enables a fresh recording instead.
- Inspect SD afterwards: current track has complete newline-terminated records;
  archived tracks, saved waypoints/home/bookmarks remain available. Keep recovery
  .bak files. Do not intentionally power-cut an unsaved real hike for testing.
- On a separate test card with copied data, verify an unavailable/unreadable
  card produces errors, not a frozen search or incomplete route guidance. Track
  read failures must not repair/truncate the original file. Power off before
  changing card wiring; don't hot-remove your only real hike record.

## Terrain, compass and power

- In the Oakland hills, check terrain altitude/profile against a reference and
  that missing HGT tiles are labeled/fall back to fresh GPS altitude. Contours
  and hazards only appear if corresponding source geometry was supplied.
- The supplied Oakland packs include 20 m contours. Enable/disable the layer,
  verify it doesn't hide roads/trails, and at close zoom check 100 m index labels
  switch between meters/feet. Compare broad terrain shape with a reference map;
  SRTM3-derived lines do not resolve small cliffs or establish hazard safety.
- Compare lat/lon, UTM/MGRS and exported coordinates. Verify sunrise/sunset date
  and configured UTC offset; weather notes persist after restarting.
- With a wired magnetometer, perform full level calibration, Save and restart.
  Check cardinal headings when level, in both orientations; disconnected or
  uncalibrated sensors must not provide a stationary heading. No tilt-compensated
  IMU heading is implemented.
- Compare battery voltage with a meter; check the estimate and low warning.
  The current profile has no verified USB/charge sense input: it must not claim
  USB/charging state based only on battery voltage. Any added sensing circuit
  requires an exact approved hardware design before enabling those settings.
  Measure runtime on battery, with normal/low-power and day/night settings.
- Check SOS coordinates/fix age/battery and the saved-home arrow. With no valid
  heading, verify it is explicitly north-up, not device-relative.
- Weather app (Other > Weather), with Wi-Fi joined: "My location" card appears and
  downloads; Add city searches by name and saves up to six; cards show sky tint,
  icon, temperature and H/L; tap opens the forecast page. On it: drag up/down to
  scroll, drag sideways inside the hourly strip, check the 14-day bars and all ten
  tiles (feels like, humidity, wind, precipitation, pressure, visibility, UV, cloud
  cover, dew point, sun). Imperial/metric and 12/24-hour settings change the units.
  Refresh, Remove city and Daylight / note work; Home bar still returns Home.
- Camera data download (Settings > Apps > Maps > Camera data download), Wi-Fi joined:
  pick an area, Download; the page shows progress and ends with found / new / stored
  counts. Driving > camera data check still reports good. Offline, the button says to join
  Wi-Fi. Existing cameras remain.
- Maps > Search: "Search Online" is visible only with Wi-Fi joined and an entered name;
  results open as a list, tapping one previews it on the map. A failed search says so.
- Other > Assistant: send a message and get a reply; New clears; drag scrolls older
  messages; the free-service rate limit shows a wait time instead of failing silently.
  Setup switches to a custom server. Mic records (Stop ends it), shows a level, and either
  sends the transcript (custom server) or saves /voice/note-*.wav.
- Other > Calculator: Basic (2+3*4 = 14, Ans continues, DEL, C), Sci (sin(30) = 0.5 in Deg, 5! = 120,
  Deg/Rad switch, errors such as 1/0 are named), Graph (y1 = sin(x), y2 = x^2/10: Plot, drag pans,
  -/+ zoom, Fit, tap traces; asymptotes such as 1/x do not draw a vertical line). Both orientations.
- Assistant > Math: keys insert into the expression with a live result; Abc opens the regular keyboard
  with the text; Ask AI sends it (needs Wi-Fi); Note adds "= result (calculated on the device)".
- Trails (main launcher, 15th app): opens with search, favorites and nearby first; the list drags without
  Folders: "+" by Search makes one; tap opens/closes it; "..." renames, favorites (jumps to top), deletes (trails stay). Trail page > Folder cycles None / folders / Roads. Roads folder sits last and holds street-named map trails. Settings > Apps > Trails > Hide roads hides it and its trails; reopen Trails to see the change.
  opening a row; the workout button opens Workout with only Hike, Bike, Ski, Row and the trail's name as
  the title; the green go button opens the light map with the trail in green and your dot; dragging pans and
  stops following; the arrow button toggles following; +/- zoom. Tap a row: rename, favorite, activity
  (icon changes), delete (needs a second tap). A map trail shows "map" and Save to my trails works.
  Maps menu > New trail records; the red bar on the map stops it; the trail appears in Trails. Start a hike
  workout near a saved trail: the "Trail nearby" dialog appears and Follow it draws the trail in the live trail view.
- Workout (main launcher, 7th app; needs the SD card to save): opens straight to the list; icons show on
  every row and the route icon appears on GPS workouts. Cancel > menu (Settings, Repeat last, 5 previous
  workouts, More loads 5 more, no SD delay when scrolling). Choose for me: Shuffle, 5/15/30/45/60 min,
  pace for run/walk/hike. Weight lift asks the muscle group (Skip works). Stretching/yoga/HIIT/etc show
  only Time + No Goal. Row: pace screen shows /500m with 2 km and 5 km estimates; GPS off estimates distance.
  Live: Pause/Resume, End, Lap (Add Set + rest for Weight lift). Run/Bike/Hike/Ski/Row: swipe left for the
  Trail view (Row: Water view). Check the slide is smooth and follows the finger, release halfway snaps either
  way, map orientation follows your direction of travel, the street/water name at top left is right, the
  breadcrumb trail is behind you, and the control buttons never move. End > Summary > Save / Resume / Discard;
  saved workouts show in the menu and survive reboot. Power-cycle mid-workout: reopening resumes. mi/km follows
  Settings. Both orientations; confirm touch targets and the bottom home bar do not clash.

- Home: tap the bottom bar and press BOOT from Maps, Calculator, Weather, a keyboard and a list: each goes home.
- Top bar: no GPS wired = no satellite icon; wired without fix = red icon; fix = green icon plus bars; no
  "GPS locked" text. Start a download or chat message: a spinner turns beside the clock until it ends.
- Settings > General > Scrolling lists: on = drag lists (Wi-Fi, Settings, Options, Maps sidebar) and tap a row
  to open it; off = Prev/Next buttons. A drag must never open a row.
- Settings > Autostart: on + Driving, power-cycle: Driving opens by itself. Maps opens at the last position.
- Settings > Help: eight topics; tapping a question opens its answer; drag scrolls; Back returns.
- Driving: tabs along the bottom switch screens; Home, Map, Sound and Tools sit on top; Trip has Reset trip
  (tap twice, only when stopped); Speed shows the limit sign, heading, profile and satellites.

Report failed checks, redraw times and measured battery runtime; those results
determine the remaining device-specific changes.

## Bike app (main flows passed by hand on 2026-12-25)

- [ ] Workout > Bike opens the Bike app, in portrait and landscape.
- [ ] Find nearby trails and Search trails: the screen answers touches while they work.
- [ ] Start a trail: the map fills in, and panning, zooming and turning stay smooth. Note any pause.
- [ ] Ride (or walk) a short way: speed, distance, arrow and direction are right. No distance is added standing still.
- [ ] Stats tab: closes by itself after 25 seconds the first time, stays open the second time.
- [ ] X, then End workout: the ride is in Recent workouts with its route.
- [ ] Restart the board during a ride: opening Bike continues it.
- [ ] Settings: brightness slider, low power mode and map orientation survive a restart.
- [ ] Without an SD card, and with no elevation file for the area: clear messages, no freezing.
