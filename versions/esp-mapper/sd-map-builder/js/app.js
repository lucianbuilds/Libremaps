/*
 * UI wiring for the SD Map Builder: home, quick setup (one step at a time), advanced
 * setup (all options), units, area picking, the build pipeline, the package check,
 * and download.
 */
(function () {
  'use strict';

  const $ = (id) => document.getElementById(id);
  const DETAIL = {
    low: { tileKm: 5, simplifyM: 5 },
    standard: { tileKm: 2, simplifyM: 2 },
    high: { tileKm: 1, simplifyM: 0.5 }
  };
  // Folders the firmware expects on the card. Device-created data (tracks, waypoints,
  // drive trips) starts empty; the package only creates the folders.
  const FOLDERS = ['routes/', 'tracks/', 'waypoints/', 'bookmarks/', 'notes/', 'elevation/', 'audio/', 'drive/'];
  // Voice and alert clips the firmware loads from /audio (names are exact).
  const VOICE_CLIPS = ['alpr_camera', 'continue', 'exit_roundabout', 'geofence', 'maneuver_ahead',
    'off_route', 'prepare_left', 'prepare_right', 'roundabout', 'route_ends', 'speed_camera',
    'speed_limit', 'turn_left', 'turn_right', 'u_turn'];
  // Presets set features, the beyond-30 km choice, radius and detail. They never set the center.
  const BUILTIN_PRESETS = {
    'Hiking, 10 km': { radius: 10, groups: ['base', 'trails', 'streams', 'terrain', 'boundaries'], beyond: 'trails', detail: 'standard', cameras: 'none' },
    'Driving, 20 km': { radius: 20, groups: ['base', 'minorRoads', 'railways'], beyond: 'base', detail: 'low', cameras: 'none' },
    'Town, 5 km': { radius: 5, groups: ['base', 'trails', 'minorRoads', 'buildings', 'amenities'], beyond: 'base', detail: 'standard', cameras: 'none' }
  };
  // Quick setup, in order. Each entry is the section id shown on its own.
  const QUICK_STEPS = [
    { id: 'stepArea', title: 'Area' },
    { id: 'stepFeatures', title: 'Features' },
    { id: 'stepDetail', title: 'Detail' },
    { id: 'stepCamera', title: 'Camera alerts' },
    { id: 'stepBuild', title: 'Build' },
    { id: 'stepCheck', title: 'Check and install' }
  ];
  const KM_PER_MILE = 1.609344;
  const MAX_RADIUS_KM = 50;
  // Outlines for more tiles than this are not drawn; the coverage figure still counts them.
  const MAX_DRAWN_TILES = 2000;
  const STATUS_TIMEOUT_MS = 15000;
  // Coverage below this percentage gets a note; open water and wilderness have no map data.
  const LOW_COVERAGE_PERCENT = 90;

  const state = {
    center: null, map: null, marker: null, circle: null, innerRing: null, tileLayer: null, cameraLayer: null,
    controller: null, downloadUrl: null, extras: new Map(), manifest: null,
    builtIndex: null, packageEntries: null, builtCameraChoice: 'none', cacheOk: true,
    units: 'metric', radiusKm: 5, view: null, quickStep: 0, checkSkipped: false
  };

  // Bundled assets live under assets/ (copied from the repository's sdcard folder).
  fetch('assets/manifest.json').then((r) => r.json()).then((m) => { state.manifest = m; }).catch(() => {
    showError('Bundled voice clips could not be loaded. Serve this folder over HTTP or reopen the page.');
  });

  // ---------- theme ----------
  function applyTheme(theme) {
    document.documentElement.setAttribute('data-theme', theme);
    $('themeToggle').textContent = theme === 'dark' ? 'Light theme' : 'Dark theme';
    try { localStorage.setItem('sdmb-theme', theme); } catch (e) { /* private mode: the choice is not kept */ }
  }
  $('themeToggle').addEventListener('click', () => {
    applyTheme(document.documentElement.getAttribute('data-theme') === 'dark' ? 'light' : 'dark');
  });
  applyTheme(document.documentElement.getAttribute('data-theme'));

  // ---------- units ----------
  function isImperial() { return state.units === 'imperial'; }

  // Distances are shown in the chosen units. Settings and Overpass use kilometres.
  function distText(km) {
    if (!isImperial()) return `${Math.round(km)} km`;
    return `${Math.round(km / KM_PER_MILE * 10) / 10} mi`;
  }

  // The slider counts whole miles or whole kilometres. The stored radius is always km.
  function renderRadiusSlider() {
    const slider = $('radius');
    slider.min = 1;
    slider.max = isImperial() ? Math.floor(MAX_RADIUS_KM / KM_PER_MILE) : MAX_RADIUS_KM;
    slider.value = isImperial() ? Math.round(state.radiusKm / KM_PER_MILE) : Math.round(state.radiusKm);
    state.radiusKm = sliderToKm();
  }

  function sliderToKm() {
    const v = Number($('radius').value);
    return isImperial() ? v * KM_PER_MILE : v;
  }

  function radiusKm() { return state.radiusKm; }

  function setRadiusKm(km) {
    state.radiusKm = Math.min(MAX_RADIUS_KM, Math.max(1, km));
    renderRadiusSlider();
  }

  function setUnits(units) {
    state.units = units === 'imperial' ? 'imperial' : 'metric';
    $('units').value = state.units;
    try { localStorage.setItem('sdmb-units', state.units); } catch (e) { /* the choice is not kept */ }
    renderRadiusSlider();
    applyDistanceText();
    updateRadiusUi();
  }
  $('units').addEventListener('change', (e) => setUnits(e.target.value));

  // Labels that quote the 30 km boundary follow the chosen units.
  function applyDistanceText() {
    const boundary = distText(Overpass.FULL_DETAIL_KM);
    $('beyondTitle').textContent = `Beyond ${boundary}`;
    $('beyondHint').textContent = `Within ${boundary} of the center you get the features you check. Beyond ${boundary} you get one layer of your choice, which keeps large areas manageable.`;
    $('beyondSummary').textContent = Overpass.BEYOND_CHOICES[selectedBeyond()].label;
  }

  // ---------- server list ----------
  Overpass.ENDPOINTS.forEach((e) => {
    const option = document.createElement('option');
    option.value = e.url;
    option.textContent = e.label;
    $('server').appendChild(option);
  });
  $('server').addEventListener('change', () => { $('serverStatus').textContent = 'Not checked'; });

  // ---------- task spinner ----------
  // A spinning indicator inside a button while its task runs. Removed when the task ends.
  function spin(element, on) {
    if (element.tagName === 'BUTTON') element.setAttribute('aria-busy', on ? 'true' : 'false');
    const existing = element.querySelector(':scope > .spinner');
    if (on && !existing) {
      const indicator = document.createElement('span');
      indicator.className = 'spinner';
      indicator.setAttribute('aria-hidden', 'true');
      element.appendChild(indicator);
    } else if (!on && existing) {
      existing.remove();
    }
  }

  // ---------- area and map ----------
  function setCenter(lat, lon, fromMap) {
    state.center = { lat, lon };
    $('center').value = lat.toFixed(5) + ', ' + lon.toFixed(5);
    updateQuickNav();
    if (!state.map) return;
    if (!state.marker) {
      state.marker = L.marker([lat, lon], { draggable: true }).addTo(state.map);
      state.marker.on('dragend', () => {
        const p = state.marker.getLatLng();
        setCenter(p.lat, p.lng, true);
      });
    } else {
      state.marker.setLatLng([lat, lon]);
    }
    updateCircle();
    if (!fromMap) state.map.setView([lat, lon], Math.max(state.map.getZoom(), 11));
  }

  function parseCenter(text) {
    const m = /^\s*(-?\d+(?:\.\d+)?)\s*[, ]\s*(-?\d+(?:\.\d+)?)\s*$/.exec(text);
    if (!m) return null;
    const lat = Number(m[1]), lon = Number(m[2]);
    if (Math.abs(lat) > 85 || Math.abs(lon) > 180) return null;
    return { lat, lon };
  }

  // The full-radius circle shows the area. Beyond 30 km, a dashed ring marks where
  // the beyond-30 km layer starts.
  function updateCircle() {
    if (!state.map || !state.center) return;
    const latlng = [state.center.lat, state.center.lon];
    const radius = radiusKm();
    if (!state.circle) {
      state.circle = L.circle(latlng, { radius: radius * 1000, color: '#2f6f4f', weight: 2, fillOpacity: 0.12 }).addTo(state.map);
    } else {
      state.circle.setLatLng(latlng).setRadius(radius * 1000);
    }
    if (radius > Overpass.FULL_DETAIL_KM) {
      if (!state.innerRing) {
        state.innerRing = L.circle(latlng, { radius: Overpass.FULL_DETAIL_KM * 1000, color: '#2f6f4f', weight: 2, dashArray: '6 6', fill: false });
      }
      state.innerRing.setLatLng(latlng).setRadius(Overpass.FULL_DETAIL_KM * 1000).addTo(state.map);
    } else if (state.innerRing) {
      state.innerRing.remove();
    }
  }

  // Draws tile outlines from a coverage check. Clears the previous outlines first.
  function drawTiles(tiles) {
    if (!state.map) return;
    if (!state.tileLayer) state.tileLayer = L.layerGroup().addTo(state.map);
    state.tileLayer.clearLayers();
    for (const t of tiles.slice(0, MAX_DRAWN_TILES)) {
      L.rectangle([[t.minLat, t.minLon], [t.maxLat, t.maxLon]],
        { weight: 1, color: '#2f6f4f', fillOpacity: 0.03, interactive: false }).addTo(state.tileLayer);
    }
  }

  // Marks the ALPR cameras on the map. Colour follows the theme's warning colour.
  function drawCameras(cameras) {
    if (!state.map) return;
    if (!state.cameraLayer) state.cameraLayer = L.layerGroup().addTo(state.map);
    state.cameraLayer.clearLayers();
    const color = getComputedStyle(document.documentElement).getPropertyValue('--warn').trim();
    for (const c of cameras.slice(0, MAX_DRAWN_TILES)) {
      L.circleMarker([c.latitude, c.longitude], { radius: 4, color, weight: 1, fillOpacity: 0.8, interactive: false }).addTo(state.cameraLayer);
    }
  }

  function initMap() {
    if (!window.L) {
      $('map').classList.add('hidden');
      $('mapFallback').classList.remove('hidden');
      return;
    }
    state.map = L.map('map').setView([37.8, -122.27], 10);
    L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
      maxZoom: 18,
      attribution: '&copy; OpenStreetMap contributors'
    }).addTo(state.map);
    state.map.on('click', (e) => setCenter(e.latlng.lat, e.latlng.lng, true));
    // Re-measure once the layout has settled so tiles fill the whole frame.
    setTimeout(() => state.map && state.map.invalidateSize(), 250);
    window.addEventListener('resize', () => state.map && state.map.invalidateSize());
  }

  $('center').addEventListener('change', () => {
    clearEstimate();
    const parsed = parseCenter($('center').value);
    if (parsed) setCenter(parsed.lat, parsed.lon, false);
    else showError('Enter the center as "latitude, longitude", e.g. 37.8044, -122.2712');
  });

  $('findPlace').addEventListener('click', async () => {
    const query = $('placeQuery').value.trim();
    if (!query) return;
    const button = $('findPlace');
    $('placeResult').textContent = 'Searching…';
    spin(button, true);
    try {
      const url = 'https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&q=' + encodeURIComponent(query);
      const response = await fetch(url, { headers: { Accept: 'application/json' } });
      if (!response.ok) throw new Error('HTTP ' + response.status);
      const results = await response.json();
      if (!results.length) {
        $('placeResult').textContent = 'No match. Try coordinates instead.';
        return;
      }
      setCenter(Number(results[0].lat), Number(results[0].lon), false);
      $('placeResult').textContent = 'Centered on: ' + results[0].display_name;
    } catch (error) {
      $('placeResult').textContent = 'Place search failed (' + error.message + '). Enter coordinates instead.';
    } finally {
      spin(button, false);
    }
  });
  $('placeQuery').addEventListener('keydown', (e) => { if (e.key === 'Enter') { e.preventDefault(); $('findPlace').click(); } });

  $('myLocation').addEventListener('click', () => {
    if (!navigator.geolocation) { $('placeResult').textContent = 'This browser cannot share location.'; return; }
    $('placeResult').textContent = 'Asking for your location…';
    navigator.geolocation.getCurrentPosition(
      (pos) => { setCenter(pos.coords.latitude, pos.coords.longitude, false); $('placeResult').textContent = 'Using your current location.'; },
      () => { $('placeResult').textContent = 'Location was not available. Enter coordinates instead.'; },
      { enableHighAccuracy: false, timeout: 15000 }
    );
  });

  // ---------- features, beyond-30 km choice and radius ----------
  function selectedGroups() {
    return [...document.querySelectorAll('input[name="group"]:checked')].map((el) => el.value);
  }

  // Exactly one beyond-30 km choice is always selected (the radio group enforces it).
  function selectedBeyond() {
    return document.querySelector('input[name="beyond"]:checked').value;
  }

  // Settings saved before the rename used "minimal" for what is now "base".
  function normalizeGroup(key) {
    return key === 'minimal' ? 'base' : key;
  }

  // Any change to area, features or detail makes a previous size estimate stale.
  function clearEstimate() {
    $('estimateBox').classList.add('hidden');
  }

  function updateRadiusUi() {
    const r = radiusKm();
    $('radiusOut').textContent = distText(r);
    const beyond = r > Overpass.FULL_DETAIL_KM;
    // The beyond-30 km choice only applies past 30 km, so it is shown only then.
    $('beyondBlock').classList.toggle('hidden', !beyond);
    const warn = $('radiusWarn');
    warn.classList.add('hidden');
    if (beyond) {
      warn.textContent = `Beyond ${distText(Overpass.FULL_DETAIL_KM)} from the center, only ${Overpass.BEYOND_CHOICES[selectedBeyond()].label} is downloaded.`;
      warn.classList.remove('hidden');
    }
    updateCircle();
    clearEstimate();
  }
  $('radius').addEventListener('input', () => {
    state.radiusKm = sliderToKm();
    updateRadiusUi();
  });

  function onBeyondChange() {
    $('beyondSummary').textContent = Overpass.BEYOND_CHOICES[selectedBeyond()].label;
    updateRadiusUi();
  }
  document.querySelectorAll('input[name="beyond"]').forEach((el) => el.addEventListener('change', onBeyondChange));

  function updateFeatureSummary() {
    const groups = selectedGroups();
    const names = Overpass.GROUP_ORDER.filter((k) => groups.includes(k)).map((k) => Overpass.GROUPS[k].label);
    $('featureSummary').textContent = names.length === 0 ? 'None selected'
      : names.length <= 2 ? names.join(', ') : `${names.length} selected`;
  }

  function onFeatureChange() {
    updateFeatureSummary();
    clearEstimate();
    const none = selectedGroups().length === 0;
    $('featureWarn').textContent = 'Check at least one feature.';
    $('featureWarn').classList.toggle('hidden', !none);
    updateQuickNav();
  }

  // Builds one checkbox per feature group; only Base starts checked.
  function initGroups() {
    const list = $('groupList');
    for (const key of Overpass.GROUP_ORDER) {
      const group = Overpass.GROUPS[key];
      const li = document.createElement('li');
      const label = document.createElement('label');
      label.className = 'check';
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.name = 'group';
      input.value = key;
      input.checked = key === 'base';
      input.addEventListener('change', onFeatureChange);
      const span = document.createElement('span');
      const strong = document.createElement('strong');
      strong.textContent = group.label;
      const small = document.createElement('small');
      small.textContent = group.hint;
      span.append(strong, small);
      label.append(input, span);
      li.appendChild(label);
      list.appendChild(li);
    }
    $('selectAll').addEventListener('click', () => {
      document.querySelectorAll('input[name="group"]').forEach((el) => { el.checked = true; });
      onFeatureChange();
    });
    onFeatureChange();
  }

  document.querySelectorAll('input[name="detail"]').forEach((el) => el.addEventListener('change', clearEstimate));
  document.querySelectorAll('input[name="cameras"]').forEach((el) => el.addEventListener('change', clearEstimate));

  // 'none', 'supplied' or 'deflock'. The radio group always has one selected.
  function cameraMode() {
    return document.querySelector('input[name="cameras"]:checked').value;
  }

  // ---------- views: home, quick setup, advanced setup ----------
  // The route lives in the hash. Share links (#s=...) open the full page, since they carry settings.
  function routeView() {
    if (location.hash.startsWith('#/quick')) return 'quick';
    if (location.hash.startsWith('#/advanced') || location.hash.startsWith('#s=')) return 'advanced';
    return 'home';
  }

  function showView(view) {
    if (view === state.view) return;
    state.view = view;
    document.body.dataset.mode = view === 'quick' ? 'quick' : 'advanced';
    $('homeView').classList.toggle('hidden', view !== 'home');
    $('setupView').classList.toggle('hidden', view === 'home');
    const other = view === 'quick' ? ['Advanced setup', '#/advanced'] : ['Quick setup', '#/quick'];
    $('switchView').innerHTML = `${other[0]} <span aria-hidden="true">→</span>`;
    $('switchView').dataset.target = other[1];
    if (view === 'quick') showQuickStep(0);
    else applyQuickStepVisibility();
    window.scrollTo(0, 0);
  }

  $('switchView').addEventListener('click', () => { location.hash = $('switchView').dataset.target; });
  $('quickStart').addEventListener('click', () => { location.hash = '#/quick'; });
  $('advancedStart').addEventListener('click', () => { location.hash = '#/advanced'; });

  // ---------- quick setup: one step at a time ----------
  function canAdvance(index) {
    const id = QUICK_STEPS[index].id;
    if (id === 'stepArea') return !!state.center;
    if (id === 'stepFeatures') return selectedGroups().length > 0;
    if (id === 'stepBuild') return !!state.builtIndex;
    return true;
  }

  function applyQuickStepVisibility() {
    QUICK_STEPS.forEach((step, n) => {
      const visible = state.view !== 'quick' || n === state.quickStep;
      $(step.id).classList.toggle('hidden', !visible);
    });
  }

  function showQuickStep(index) {
    state.quickStep = index;
    applyQuickStepVisibility();
    $('quickStepLabel').textContent = `Step ${index + 1} of ${QUICK_STEPS.length}: ${QUICK_STEPS[index].title}`;
    $('quickBack').disabled = index === 0;
    const last = index === QUICK_STEPS.length - 1;
    $('quickNext').textContent = last ? 'Finish' : index === 4 ? 'Check package →' : 'Next →';
    updateQuickNav();
    if (QUICK_STEPS[index].id === 'stepCheck') runCheck();
    window.scrollTo(0, 0);
  }

  function updateQuickNav() {
    if (state.view !== 'quick') return;
    $('quickNext').disabled = !canAdvance(state.quickStep);
  }

  $('quickBack').addEventListener('click', () => showQuickStep(Math.max(0, state.quickStep - 1)));
  $('quickNext').addEventListener('click', () => {
    if (state.quickStep === QUICK_STEPS.length - 1) { location.hash = '#/'; return; }
    showQuickStep(state.quickStep + 1);
  });

  // ---------- presets and share link ----------
  function currentSettings() {
    return {
      radius: radiusKm(),
      groups: selectedGroups(),
      beyond: selectedBeyond(),
      detail: document.querySelector('input[name="detail"]:checked').value,
      cameras: cameraMode()
    };
  }

  function applySettings(s) {
    if (Number.isFinite(s.radius)) setRadiusKm(s.radius);
    if (Array.isArray(s.groups)) {
      const wanted = s.groups.map(normalizeGroup).filter((g) => Object.prototype.hasOwnProperty.call(Overpass.GROUPS, g));
      document.querySelectorAll('input[name="group"]').forEach((el) => { el.checked = wanted.includes(el.value); });
    }
    // Links from before this choice existed have no beyond setting; they get the default.
    const beyond = typeof s.beyond === 'string' && Object.prototype.hasOwnProperty.call(Overpass.BEYOND_CHOICES, s.beyond) ? s.beyond : 'base';
    document.querySelector(`input[name="beyond"][value="${beyond}"]`).checked = true;
    if (typeof s.detail === 'string' && Object.prototype.hasOwnProperty.call(DETAIL, s.detail)) {
      document.querySelector(`input[name="detail"][value="${s.detail}"]`).checked = true;
    }
    // Older settings stored a checkbox: true meant the supplied pack, false meant none.
    const cameras = s.cameras === true ? 'supplied' : s.cameras === false ? 'none' : s.cameras;
    if (['none', 'supplied', 'deflock'].includes(cameras)) {
      document.querySelector(`input[name="cameras"][value="${cameras}"]`).checked = true;
    }
    onFeatureChange();
    applyDistanceText();
    updateRadiusUi();
  }

  function setPresetStatus(text) { $('presetStatus').textContent = text; }

  function loadCustomPresets() {
    try { return JSON.parse(localStorage.getItem('sdmb-presets') || '{}'); } catch (e) { return {}; }
  }

  function renderPresets(selectValue) {
    const select = $('presetSelect');
    select.textContent = '';
    const builtin = document.createElement('optgroup');
    builtin.label = 'Built in';
    for (const name of Object.keys(BUILTIN_PRESETS)) builtin.appendChild(new Option(name, 'b:' + name));
    select.appendChild(builtin);
    const saved = loadCustomPresets();
    const names = Object.keys(saved);
    if (names.length) {
      const custom = document.createElement('optgroup');
      custom.label = 'Saved in this browser';
      for (const name of names) custom.appendChild(new Option(name, 'c:' + name));
      select.appendChild(custom);
    }
    if (selectValue) select.value = selectValue;
  }

  $('presetApply').addEventListener('click', () => {
    const value = $('presetSelect').value;
    if (!value) return;
    const name = value.slice(2);
    const settings = value.startsWith('b:') ? BUILTIN_PRESETS[name] : loadCustomPresets()[name];
    if (!settings) { setPresetStatus('That preset no longer exists.'); renderPresets(); return; }
    applySettings(settings);
    setPresetStatus(`Applied "${name}".`);
  });

  $('presetSave').addEventListener('click', () => {
    const name = $('presetName').value.trim();
    if (!name) { setPresetStatus('Type a name first.'); return; }
    if (Object.prototype.hasOwnProperty.call(BUILTIN_PRESETS, name)) {
      setPresetStatus('That name belongs to a built-in preset. Choose another.');
      return;
    }
    const saved = loadCustomPresets();
    saved[name] = currentSettings();
    try {
      localStorage.setItem('sdmb-presets', JSON.stringify(saved));
    } catch (e) {
      setPresetStatus('Could not save: browser storage is unavailable.');
      return;
    }
    renderPresets('c:' + name);
    setPresetStatus(`Saved "${name}".`);
  });

  $('presetDelete').addEventListener('click', () => {
    const value = $('presetSelect').value;
    if (!value.startsWith('c:')) { setPresetStatus('Built-in presets cannot be deleted.'); return; }
    const name = value.slice(2);
    const saved = loadCustomPresets();
    delete saved[name];
    try { localStorage.setItem('sdmb-presets', JSON.stringify(saved)); } catch (e) { /* nothing saved to remove */ }
    renderPresets();
    setPresetStatus(`Deleted "${name}".`);
  });

  // The link carries settings as base64url JSON in the URL fragment, which is never sent to a server.
  function encodeShare(payload) {
    const bytes = new TextEncoder().encode(JSON.stringify(payload));
    let binary = '';
    for (const b of bytes) binary += String.fromCharCode(b);
    return btoa(binary).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
  }

  function decodeShare(token) {
    let base = token.replace(/-/g, '+').replace(/_/g, '/');
    while (base.length % 4) base += '=';
    const binary = atob(base);
    const bytes = Uint8Array.from(binary, (c) => c.charCodeAt(0));
    return JSON.parse(new TextDecoder().decode(bytes));
  }

  function setShareStatus(text) { $('shareStatus').textContent = text; }

  $('shareLink').addEventListener('click', async () => {
    const payload = { v: 2, ...currentSettings() };
    if (state.center) payload.center = [Number(state.center.lat.toFixed(5)), Number(state.center.lon.toFixed(5))];
    const url = location.href.split('#')[0] + '#s=' + encodeShare(payload);
    try {
      await navigator.clipboard.writeText(url);
      setShareStatus('Link copied.');
    } catch (error) {
      try {
        history.replaceState(null, '', url);
        setShareStatus('Copy was blocked. The link is now in the address bar.');
      } catch (inner) {
        setShareStatus('Copy was blocked and the address bar could not be changed.');
      }
    }
  });

  // Applies a link opened from a share (#s=...). A malformed link is reported, not ignored.
  function loadFromLink() {
    const match = /^#s=([A-Za-z0-9_-]+)$/.exec(location.hash);
    if (!match) return;
    let payload;
    try {
      payload = decodeShare(match[1]);
    } catch (error) {
      showError('The share link could not be read.');
      return;
    }
    applySettings(payload);
    if (Array.isArray(payload.center)) {
      const [lat, lon] = payload.center;
      if (Number.isFinite(lat) && Number.isFinite(lon) && Math.abs(lat) <= 85 && Math.abs(lon) <= 180) {
        setCenter(lat, lon, false);
      }
    }
  }

  // ---------- extra files ----------
  // Returns null when the WAV matches what the firmware plays, otherwise the reason.
  function checkWav(bytes) {
    const text = (o, n) => String.fromCharCode(...bytes.subarray(o, o + n));
    if (bytes.length < 44 || text(0, 4) !== 'RIFF' || text(8, 4) !== 'WAVE') return 'not a WAV file';
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    let o = 12;
    while (o + 8 <= bytes.length) {
      const id = text(o, 4), size = view.getUint32(o + 4, true);
      if (id === 'fmt ') {
        const format = view.getUint16(o + 8, true), channels = view.getUint16(o + 10, true);
        const rate = view.getUint32(o + 12, true), bits = view.getUint16(o + 22, true);
        if (format !== 1 || channels !== 1 || rate !== 16000 || bits !== 16) {
          return `needs 16 kHz mono 16-bit PCM (this file is ${rate} Hz, ${channels} ch, ${bits}-bit)`;
        }
        return null;
      }
      o += 8 + size + (size & 1);
    }
    return 'no format chunk';
  }

  $('extras').addEventListener('change', async (event) => {
    state.extras = new Map();
    const list = $('extraList');
    list.textContent = '';
    for (const file of event.target.files) {
      const name = file.name.replace(/\.wav$/i, '');
      const li = document.createElement('li');
      if (!VOICE_CLIPS.includes(name)) {
        li.textContent = `${file.name}: skipped, the firmware does not use this name`;
        li.className = 'err';
      } else {
        const reason = checkWav(new Uint8Array(await file.arrayBuffer()));
        if (reason) {
          li.textContent = `${file.name}: skipped, ${reason}`;
          li.className = 'err';
        } else {
          state.extras.set(name, file);
          li.textContent = `audio/${name}.wav replaces the bundled clip`;
        }
      }
      list.appendChild(li);
    }
  });

  // ---------- Overpass server: status, progress and saved responses ----------
  $('checkServer').addEventListener('click', async () => {
    const box = $('serverStatus');
    const button = $('checkServer');
    box.textContent = 'Checking…';
    spin(button, true);
    const controller = new AbortController();
    const limit = setTimeout(() => controller.abort(), STATUS_TIMEOUT_MS);
    try {
      box.textContent = await Overpass.checkStatus($('server').value, controller.signal);
    } catch (error) {
      if (error.name === 'AbortError') {
        box.textContent = `No answer within ${STATUS_TIMEOUT_MS / 1000} s. The server may be slow or unreachable.`;
      } else {
        box.textContent = `Status page unavailable from this browser (${error.message}). The server may still answer queries.`;
      }
    } finally {
      clearTimeout(limit);
      spin(button, false);
    }
  });

  // Hooks that show a waiting request: elapsed seconds, retry countdown, and each retry in the log.
  function serverHooks(label, show, log) {
    return {
      onElapsed: (s) => show(`${label}: waiting for the server, ${s} s so far. The server stops a query after 180 s.`),
      onWait: (s) => show(`${label}: retrying in ${s} s.`),
      onRetry: (message) => log(message, 'err'),
      onReuse: (message) => log(message)
    };
  }

  // Returns the parsed response, reusing a saved copy when one exists. A failed build
  // therefore resumes without downloading the parts that already succeeded.
  async function fetchOverpassCached(server, query, signal, hooks) {
    let key = null;
    if (state.cacheOk) {
      try {
        key = await OverpassCache.keyFor(server, query);
        const saved = await OverpassCache.get(key);
        if (saved) {
          hooks.onReuse(`Reused a saved response from ${new Date(saved.at).toLocaleString()}.`);
          return saved.json;
        }
      } catch (error) {
        state.cacheOk = false;
      }
    }
    const json = await Overpass.fetchOverpass(server, query, signal, hooks);
    if (key && state.cacheOk) {
      try {
        await OverpassCache.put(key, json, JSON.stringify(json).length);
      } catch (error) {
        state.cacheOk = false;
      }
    }
    return json;
  }

  async function refreshCacheStatus() {
    try {
      const s = await OverpassCache.stats();
      $('cacheStatus').textContent = `Saved responses: ${s.count} (${fmtBytes(s.bytes)})`;
      state.cacheOk = true;
    } catch (error) {
      $('cacheStatus').textContent = 'Saved responses are unavailable in this browser.';
      state.cacheOk = false;
    }
  }

  $('clearCache').addEventListener('click', async () => {
    spin($('clearCache'), true);
    try { await OverpassCache.clear(); } catch (error) { /* refreshCacheStatus reports the state */ }
    await refreshCacheStatus();
    spin($('clearCache'), false);
  });

  // ---------- log, progress and helpers ----------
  function logLine(text, kind) {
    const li = document.createElement('li');
    li.textContent = text;
    if (kind) li.className = kind;
    $('log').appendChild(li);
    li.scrollIntoView({ block: 'nearest' });
  }
  function showError(text) { logLine(text, 'err'); }
  const tick = () => new Promise((resolve) => setTimeout(resolve, 30));

  // fraction in 0..1 gives a determinate bar; null gives an animated one for waits.
  function setProgress(text, fraction) {
    $('progressBox').classList.remove('hidden');
    $('progressText').textContent = text;
    const bar = $('progressBar');
    if (fraction === null) {
      bar.removeAttribute('value');
    } else {
      bar.max = 1;
      bar.value = fraction;
    }
  }
  function hideProgress() { $('progressBox').classList.add('hidden'); }

  function fmtBytes(bytes) {
    return bytes >= 1048576 ? (bytes / 1048576).toFixed(1) + ' MiB' : Math.max(1, Math.round(bytes / 1024)) + ' KiB';
  }

  function fileName() {
    const d = new Date();
    const stamp = d.getFullYear() + String(d.getMonth() + 1).padStart(2, '0') + String(d.getDate()).padStart(2, '0');
    return `sd-map-package-${stamp}.zip`;
  }

  // Disables the actions that start a server request, shows Cancel, and spins the task's button.
  function setBusy(busy, button) {
    $('build').disabled = busy;
    $('estimate').disabled = busy;
    $('cancel').classList.toggle('hidden', !busy);
    spin(button, busy);
  }

  // Card capacity is marketed in decimal gigabytes.
  function cardShare(bytes) {
    const gb = Number($('cardSize').value);
    return { gb, share: bytes / (gb * 1e9) };
  }

  // Shares below 0.1% show as 0.1%. The card is never empty, so 0.0% would read as "nothing used".
  function fmtShare(share) {
    return Math.max(0.1, share * 100).toFixed(1) + '%';
  }

  // ---------- size estimate ----------
  // Rough size model. Measured on the Oakland base-only export (2 km tiles, 2 m
  // simplification): about 33 bytes of map packs and 15 bytes of search data per
  // feature. Lower and higher detail scale that. Real results vary a lot by area.
  const BYTES_PER_ELEMENT = { low: 20, standard: 33, high: 45 };
  const SEARCH_BYTES_PER_ELEMENT = 15;
  const OVERPASS_BYTES_PER_ELEMENT = 300;
  const TILE_HEADER_BYTES = 26;

  function bundledBytes(includeCameras) {
    if (!state.manifest) return 0;
    return state.manifest.files
      .filter((f) => f.sd.startsWith('/audio/') || (includeCameras && (f.sd.startsWith('/cameras/') || f.sd === '/drive/camera-health.bin')))
      .reduce((sum, f) => sum + f.bytes, 0);
  }

  // notes: [text, kind] pairs, rendered together so each note stays visible.
  function renderEstimate(notes) {
    const box = $('estimateBox');
    box.classList.remove('hidden');
    box.textContent = '';
    for (const [text, kind] of notes) {
      const p = document.createElement('p');
      p.textContent = text;
      if (kind) p.className = kind;
      box.appendChild(p);
    }
  }

  function setEstimateNote(text, kind) { renderEstimate([[text, kind]]); }

  async function estimate() {
    if (!state.center) { showError('Choose a center point in step 1 first.'); return; }
    const radius = radiusKm();
    const groups = selectedGroups();
    if (!groups.length) { showError('Check at least one feature in step 2.'); return; }
    const beyond = selectedBeyond();
    const detail = document.querySelector('input[name="detail"]:checked').value;
    const mode = cameraMode();
    const { lat, lon } = state.center;
    const full = Overpass.FULL_DETAIL_KM;
    const server = $('server').value;
    const hooks = serverHooks('Counting features', (t) => setEstimateNote(t), () => {});
    const button = $('estimate');

    state.controller = new AbortController();
    setBusy(true, button);
    setEstimateNote('Counting features on the server…');
    const count = async (g, r) => Overpass.countFrom(await fetchOverpassCached(
      server, Overpass.buildCountQuery({ lat, lon, radiusM: r * 1000, groups: g }), state.controller.signal, hooks));
    try {
      const beyondGroups = Overpass.BEYOND_CHOICES[beyond].groups;
      let elements = await count(groups, Math.min(radius, full));
      if (radius > full) {
        // Beyond 30 km: counts out to the full radius minus counts inside 30 km.
        const outerAll = await count(beyondGroups, radius);
        const inside = await count(beyondGroups, full);
        elements += Math.max(0, outerAll - inside);
      }

      // ALPR points: 48-byte records, one 8-byte tile header and one 88-byte health entry per tile.
      let alprCount = 0;
      if (mode === 'deflock') {
        alprCount = Overpass.countFrom(await fetchOverpassCached(server,
          Overpass.buildCameraQuery({ lat, lon, radiusM: radius * 1000, count: true }), state.controller.signal, hooks));
      }
      const alprBytes = alprCount > 0 ? alprCount * 56 + 4096 : 0;

      const tiles = Math.PI * radius * radius / (DETAIL[detail].tileKm ** 2);
      const packs = elements * BYTES_PER_ELEMENT[detail] + tiles * TILE_HEADER_BYTES;
      const search = elements * SEARCH_BYTES_PER_ELEMENT;
      const fixed = bundledBytes(mode === 'supplied') + alprBytes;
      const total = packs + search + fixed;
      const download = elements * OVERPASS_BYTES_PER_ELEMENT;
      const card = cardShare(total);

      const warnings = [];
      if (elements > 200000) warnings.push('This is a very large area. Expect a long wait or a server timeout; try a smaller radius or fewer features.');
      if (elements === 0) warnings.push('No matching features were found here. Check the center point and features.');

      const cameraPart = mode === 'supplied' ? `, supplied camera pack ${fmtBytes(bundledBytes(true) - bundledBytes(false))}`
        : mode === 'deflock' ? `, ${alprCount.toLocaleString()} ALPR cameras` : '';
      renderEstimate([
        [`About ${fmtBytes(total)} on the card (likely ${fmtBytes(total * 0.5)} to ${fmtBytes(total * 1.5)}), ${fmtShare(card.share)} of a ${card.gb} GB card.`, null],
        [`${elements.toLocaleString()} OSM elements in range. Server download about ${fmtBytes(download)}.`, null],
        [`Includes ${fmtBytes(bundledBytes(false))} of voice clips${cameraPart}. Map and search data scale with the number of elements and the detail level.`, null],
        ...warnings.map((w) => [w, 'warn']),
        ['This is a rough estimate. The exact size is shown after the build.', null]
      ]);
    } catch (error) {
      if (error.name === 'AbortError') setEstimateNote('Estimate cancelled.');
      else setEstimateNote('Estimate failed: ' + error.message, 'warn');
    } finally {
      state.controller = null;
      setBusy(false, button);
      hideProgress();
    }
  }
  $('estimate').addEventListener('click', estimate);

  // ---------- coverage and package checks ----------
  function paragraph(box, text, kind) {
    const p = document.createElement('p');
    p.textContent = text;
    if (kind) p.className = kind;
    box.appendChild(p);
  }

  // Compares an index (from the built package or a card) with the current circle.
  // Returns the coverage result, or null when there is no centre to compare with.
  function showCoverage(tiles, source) {
    const box = $('coverageResult');
    box.textContent = '';
    box.classList.remove('hidden');
    if (!state.center) { paragraph(box, 'Choose a center point in step 1 first.', 'warn'); return null; }
    const { lat, lon } = state.center;
    const radius = radiusKm();
    const touching = Coverage.tilesTouching(tiles, lat, lon, radius);
    const result = Coverage.circleCoverage(tiles, lat, lon, radius);
    drawTiles(touching);
    paragraph(box, `${source}: ${result.percent}% of the ${distText(radius)} circle is covered by ${touching.length.toLocaleString()} tile(s).`);
    if (result.percent < 100) paragraph(box, 'Areas with no tile outline have no map data in this index.');
    if (touching.length > MAX_DRAWN_TILES) {
      paragraph(box, `Outlines are not drawn for the other ${(touching.length - MAX_DRAWN_TILES).toLocaleString()} tiles; the percentage counts them.`);
    }
    if (!touching.length) paragraph(box, 'No tiles from this index touch the circle.', 'warn');
    return result;
  }

  // Confirms the package holds what its index and the chosen options promise.
  function verifyPackage(entries, indexText, cameraChoice) {
    const data = new Map(entries.filter((e) => e.data).map((e) => [e.path, e.data]));
    const magic = (bytes, n) => String.fromCharCode(...bytes.subarray(0, n));
    const ok = [];
    const problems = [];
    const tiles = Coverage.parseIndex(indexText);
    if (tiles.length) ok.push(`${tiles.length} map packs listed in maps/index.csv`);
    else problems.push('maps/index.csv lists no map packs');
    const missing = tiles.filter((t) => !data.has('maps/' + t.name)).length;
    if (missing) problems.push(`${missing} map pack(s) listed in the index are missing`);
    const badPacks = tiles.filter((t) => data.has('maps/' + t.name) && magic(data.get('maps/' + t.name), 4) !== 'MPK2').length;
    if (badPacks) problems.push(`${badPacks} map pack(s) do not have the MPK2 format`);
    for (const name of ['maps/metadata.cfg', 'search/places.csv', 'search/spatial.csv', 'search/spatial.idx']) {
      if (!data.has(name)) problems.push(`${name} is missing`);
    }
    const idx = data.get('search/spatial.idx');
    if (idx && magic(idx, 8) !== 'FMSEAR02') problems.push('search/spatial.idx does not have the FMSEAR02 format');
    else if (idx) ok.push('search index present (FMSEAR02)');
    const clips = [...data.keys()].filter((p) => p.startsWith('audio/') && p.endsWith('.wav')).length;
    if (clips === VOICE_CLIPS.length) ok.push(`${clips} voice clips`);
    else problems.push(`${clips} of ${VOICE_CLIPS.length} voice clips are present`);
    if (cameraChoice !== 'none') {
      if (data.has('cameras/manifest.json') && data.has('drive/camera-health.bin')) ok.push('camera files present');
      else problems.push('camera files are missing');
    }
    return { ok, problems };
  }

  function renderVerify(result) {
    const box = $('verifyResult');
    box.textContent = '';
    box.classList.remove('hidden');
    paragraph(box, result.problems.length ? 'Some package files need attention:' : 'Package files check out:', result.problems.length ? 'warn' : null);
    for (const line of result.ok) paragraph(box, line);
    for (const line of result.problems) paragraph(box, line, 'warn');
  }

  $('checkBuilt').addEventListener('click', async () => {
    if (!state.builtIndex) return;
    const button = $('checkBuilt');
    spin(button, true);
    await tick();
    try {
      showCoverage(Coverage.parseIndex(state.builtIndex), 'Built package');
    } finally {
      spin(button, false);
    }
  });

  $('cardIndex').addEventListener('change', async (event) => {
    const file = event.target.files[0];
    if (!file) return;
    try {
      showCoverage(Coverage.parseIndex(await file.text()), 'Card index');
    } catch (error) {
      const box = $('coverageResult');
      box.textContent = '';
      box.classList.remove('hidden');
      paragraph(box, 'The file could not be read as maps/index.csv: ' + error.message, 'warn');
    }
  });

  // Quick setup's check runs automatically once the package exists. The user can skip it.
  async function runCheck() {
    const status = $('quickCheckStatus');
    const skip = $('skipCheck');
    if (!state.builtIndex) {
      status.textContent = 'Build a package in the previous step first.';
      skip.textContent = 'Finish';
      return;
    }
    state.checkSkipped = false;
    skip.textContent = 'Skip check';
    status.textContent = 'Checking that the package matches your area…';
    $('checkSpinner').classList.remove('hidden');
    await tick();
    await tick();
    if (state.checkSkipped) {
      $('checkSpinner').classList.add('hidden');
      status.textContent = 'Check skipped. You can check later with Advanced setup.';
      skip.textContent = 'Finish';
      return;
    }
    renderVerify(verifyPackage(state.packageEntries, state.builtIndex, state.builtCameraChoice));
    const result = showCoverage(Coverage.parseIndex(state.builtIndex), 'Built package');
    if (result && result.percent < LOW_COVERAGE_PERCENT) {
      paragraph($('coverageResult'), `Coverage is below ${LOW_COVERAGE_PERCENT}%. Gaps are normal over open water or wilderness. Compare the outlines with your area before you install.`, 'warn');
    }
    $('checkSpinner').classList.add('hidden');
    status.textContent = 'Check complete. Install the package with the steps above.';
    skip.textContent = 'Finish';
  }

  $('skipCheck').addEventListener('click', () => {
    if ($('skipCheck').textContent === 'Finish') { location.hash = '#/'; return; }
    state.checkSkipped = true;
  });

  // ---------- build ----------
  // Shows the install steps and download link once a package exists.
  function showPackageReady(url) {
    $('installHelp').classList.remove('hidden');
    const again = $('downloadAgain');
    again.href = url;
    again.download = fileName();
  }

  async function build() {
    if (!state.center) { showError('Choose a center point in step 1 first.'); return; }
    const radius = radiusKm();
    if (!(radius >= 1 && radius <= MAX_RADIUS_KM)) { showError(`Radius must be between 1 and ${distText(MAX_RADIUS_KM)}.`); return; }
    const groups = selectedGroups();
    if (!groups.length) { showError('Check at least one feature in step 2.'); return; }
    const features = groups.map((k) => Overpass.GROUPS[k].label).join(', ');
    const beyond = selectedBeyond();
    const beyondLabel = Overpass.BEYOND_CHOICES[beyond].label;
    const detail = document.querySelector('input[name="detail"]:checked').value;
    const options = DETAIL[detail];
    const center = state.center;
    const cameraChoice = cameraMode();
    const server = $('server').value;
    const full = Overpass.FULL_DETAIL_KM;
    const inner = Math.min(radius, full);
    const passes = radius > full ? 2 : 1;
    const button = $('build');

    $('log').textContent = '';
    $('stats').classList.add('hidden');
    $('download').classList.add('hidden');
    $('installHelp').classList.add('hidden');
    $('coverageResult').classList.add('hidden');
    $('verifyResult').classList.add('hidden');
    state.builtIndex = null;
    state.packageEntries = null;
    $('checkBuilt').disabled = true;
    state.controller = new AbortController();
    const signal = state.controller.signal;
    setBusy(true, button);
    try {
      // Pass 1: the chosen features within 30 km.
      logLine(`Requesting ${features} within ${distText(inner)} of ${center.lat.toFixed(4)}, ${center.lon.toFixed(4)}…`);
      const hooks = serverHooks(`Request 1 of ${passes}`, (t) => setProgress(t, null), logLine);
      const query = Overpass.buildQuery({ lat: center.lat, lon: center.lon, radiusM: inner * 1000, groups });
      const json = await fetchOverpassCached(server, query, signal, hooks);
      const elements = [...json.elements];

      // Pass 2: the chosen beyond-30 km layer out to the full radius.
      if (radius > full) {
        logLine(`Requesting ${beyondLabel} out to ${distText(radius)}…`);
        const outerHooks = serverHooks(`Request 2 of 2`, (t) => setProgress(t, null), logLine);
        const outerQuery = Overpass.buildQuery({ lat: center.lat, lon: center.lon, radiusM: radius * 1000, groups: Overpass.BEYOND_CHOICES[beyond].groups });
        const outer = await fetchOverpassCached(server, outerQuery, signal, outerHooks);
        // Keep outer elements already fetched above, and any that reach beyond 30 km.
        const seen = new Set(elements.map((el) => el.type + el.id));
        let added = 0;
        for (const el of outer.elements) {
          if (seen.has(el.type + el.id)) continue;
          if (Overpass.extendsBeyond(el, center.lat, center.lon, full * 1000)) { elements.push(el); added++; }
        }
        logLine(`Added ${added.toLocaleString()} elements beyond ${distText(full)}.`);
      }
      logLine(`Received ${elements.length.toLocaleString()} OSM elements.`, 'ok');

      // ALPR cameras come from their own query, so they never mix with map features.
      let alpr = null;
      let alprPoints = [];
      if (cameraChoice === 'deflock') {
        logLine(`Requesting ALPR cameras within ${distText(radius)}…`);
        const alprHooks = serverHooks('Request ALPR cameras', (t) => setProgress(t, null), logLine);
        const alprQuery = Overpass.buildCameraQuery({ lat: center.lat, lon: center.lon, radiusM: radius * 1000 });
        const alprJson = await fetchOverpassCached(server, alprQuery, signal, alprHooks);
        alprPoints = AlprCameras.camerasFromOverpass(alprJson.elements);
        if (alprPoints.length) {
          alpr = AlprCameras.buildCameraFiles(alprPoints);
          logLine(`Found ${alpr.records.toLocaleString()} ALPR cameras in ${alpr.tiles} tiles.`, 'ok');
        } else {
          logLine('No ALPR cameras in this area. No camera files were added.');
        }
      }
      drawCameras(alprPoints);

      await tick();
      const geojson = Overpass.overpassToGeoJSON({ elements });
      logLine(`Converting ${geojson.features.length.toLocaleString()} features into map packs (${options.tileKm} km tiles)…`);
      const { files, stats } = MPK.buildSdMaps(geojson, {
        ...options,
        onProgress: (done, total) => setProgress(`Converting features: ${done.toLocaleString()} of ${total.toLocaleString()}`, done / total)
      });
      logLine(`Built ${stats.tiles} map packs and ${stats.places.toLocaleString()} search places.`, 'ok');
      if (stats.skipped) logLine(`${stats.skipped} feature(s) were skipped because their geometry was invalid.`);
      stats.warnings.forEach((w) => logLine(w));

      logLine('Adding voice clips' + (cameraChoice === 'supplied' ? ' and the supplied camera pack' : '') + '…');
      const bundled = await bundledEntries(cameraChoice === 'supplied', (i, n) => setProgress(`Adding files: ${i} of ${n}`, i / n));
      const byPath = new Map(bundled.map((e) => [e.path, e]));
      for (const [name, file] of state.extras) {
        byPath.set('audio/' + name + '.wav', { path: 'audio/' + name + '.wav', data: new Uint8Array(await file.arrayBuffer()) });
      }

      const entries = [...files, ...byPath.values(), ...(alpr ? alpr.files : [])];
      FOLDERS.forEach((folder) => entries.push({ path: folder }));
      const cameraLine = cameraChoice === 'supplied' ? 'supplied camera alert tiles (Oakland only)'
        : alpr ? `ALPR camera tiles from OpenStreetMap for this area (${alpr.records} cameras)` : null;
      entries.push({ path: 'README.txt', data: new TextEncoder().encode(readmeText(options, stats, center, radius, features, beyondLabel, detail, cameraLine)) });
      entries.push({ path: 'elevation/README.txt', data: new TextEncoder().encode(ELEVATION_README) });
      setProgress('Writing the ZIP file…', null);
      await tick();
      const zip = SdZip.buildZip(entries);
      if (state.downloadUrl) URL.revokeObjectURL(state.downloadUrl);
      state.downloadUrl = URL.createObjectURL(zip);
      const link = $('download');
      link.href = state.downloadUrl;
      link.download = fileName();
      link.classList.remove('hidden');
      showPackageReady(state.downloadUrl);
      logLine(`Package ready: ${fmtBytes(zip.size)}, ${entries.length} entries.`, 'ok');

      const card = cardShare(zip.size);
      if (card.share > 0.9) logLine(`The package fills most of a ${card.gb} GB card. Leave room for tracks and routes.`, 'err');
      $('stats').innerHTML = [
        ['Map packs', stats.tiles.toLocaleString()],
        ['Map records', stats.records.toLocaleString()],
        ['Search places', stats.places.toLocaleString()],
        ['Package size', fmtBytes(zip.size)],
        [`Of a ${card.gb} GB card`, fmtShare(card.share)]
      ].map(([k, v]) => `<div><b>${v}</b><span>${k}</span></div>`).join('');
      $('stats').classList.remove('hidden');

      const indexFile = files.find((f) => f.path === 'maps/index.csv');
      state.builtIndex = new TextDecoder().decode(indexFile.data);
      state.packageEntries = entries;
      state.builtCameraChoice = cameraChoice;
      $('checkBuilt').disabled = false;
    } catch (error) {
      if (error.name === 'AbortError') showError('Cancelled.');
      else showError('Build failed: ' + error.message);
    } finally {
      state.controller = null;
      setBusy(false, button);
      hideProgress();
      updateQuickNav();
    }
  }

  $('build').addEventListener('click', build);
  $('cancel').addEventListener('click', () => { if (state.controller) state.controller.abort(); });

  // ---------- package contents ----------
  // Fetches the bundled voice clips (and optionally the camera pack) from assets/.
  async function bundledEntries(includeCameras, onFile) {
    if (!state.manifest) throw new Error('Bundled files are still loading; try again in a moment.');
    const wanted = state.manifest.files.filter((f) => f.sd.startsWith('/audio/') ||
      (includeCameras && (f.sd.startsWith('/cameras/') || f.sd === '/drive/camera-health.bin')));
    const entries = [];
    for (let i = 0; i < wanted.length; i++) {
      const f = wanted[i];
      const response = await fetch('assets/' + f.url);
      if (!response.ok) throw new Error(`Bundled file ${f.url} could not be loaded (HTTP ${response.status})`);
      entries.push({ path: f.sd.slice(1), data: new Uint8Array(await response.arrayBuffer()) });
      onFile(i + 1, wanted.length);
    }
    return entries;
  }

  function readmeText(options, stats, center, radius, features, beyondLabel, detail, cameraLine) {
    const today = new Date().toISOString().slice(0, 10);
    return [
      'Offline Map Navigator - SD card package',
      '========================================',
      '',
      `Generated ${today} with the SD Map Builder (Overpass API data).`,
      `Center: ${center.lat.toFixed(5)}, ${center.lon.toFixed(5)}   Radius: ${distText(radius)}`,
      `Features within ${distText(Overpass.FULL_DETAIL_KM)}: ${features}   Beyond ${distText(Overpass.FULL_DETAIL_KM)}: ${beyondLabel}`,
      `Detail: ${detail} (${options.tileKm} km tiles, ${options.simplifyM} m simplification)`,
      `Map packs: ${stats.tiles}   Records: ${stats.records}   Search places: ${stats.places}`,
      '',
      'HOW TO INSTALL',
      '1. Format the microSD card as FAT32 if it is not already.',
      '2. Copy the contents of this package to the root of the card.',
      '   maps/, search/ and audio/ are complete sets; replacing older copies is safe.',
      '3. Keep your own tracks/, routes/, waypoints/, bookmarks/, notes/, and drive/ data.',
      '   Routing packs (routing/) are not part of this package; see the project docs.',
      '',
      'FOLDERS',
      '  maps/       MPK2 map packs (tile_*.mpk), index.csv, metadata.cfg',
      '  search/     places.csv plus spatial.idx/spatial.csv shards for nearest-first search',
      '  audio/      voice and alert clips (16 kHz mono 16-bit WAV)',
      '  routes/     GPX routes (add your own, e.g. routes/active.gpx)',
      '  tracks/     recorded tracks (created by the device)',
      '  waypoints/  saved waypoints (created by the device)',
      '  bookmarks/  saved map bookmarks (created by the device)',
      '  notes/      weather and other notes',
      '  drive/      drive data (created by the device)' + (cameraLine ? '; camera-health.bin is included' : ''),
      '  elevation/  optional SRTM .hgt terrain grids (see elevation/README.txt)',
      ...(cameraLine ? [`  cameras/    ${cameraLine}`] : []),
      '',
      'ATTRIBUTION',
      'Map data (c) OpenStreetMap contributors, ODbL: https://www.openstreetmap.org/copyright',
      'Keep this attribution with any map data you share.',
      '',
      'NOTES',
      'Maps are generated from OpenStreetMap data at the time of download; they are not surveyed topographic maps.',
      'Use an independent navigation reference and verify before relying on them.',
      ''
    ].join('\r\n');
  }

  const ELEVATION_README = [
    'Optional terrain grids (SRTM .hgt, 1201x1201 or 3601x3601, uncompressed).',
    'Name them by their southwest corner, e.g. N37W123.hgt.',
    'Fetch them with the repository helper, from a terminal in the project folder:',
    '  py tools\\fetch_elevation.py N37W123',
    'or copy existing .hgt files here. The device works without them (GPS altitude only).',
    ''
  ].join('\r\n');

  // ---------- start-up ----------
  function initUnits() {
    let saved = null;
    try { saved = localStorage.getItem('sdmb-units'); } catch (e) { /* not kept */ }
    state.units = saved === 'imperial' ? 'imperial' : 'metric';
    $('units').value = state.units;
  }

  function onRoute() {
    const view = routeView();
    if (view === 'quick' && state.view !== 'quick') state.quickStep = 0;
    showView(view);
  }

  initUnits();
  initMap();
  initGroups();
  renderPresets();
  refreshCacheStatus();
  renderRadiusSlider();
  applyDistanceText();
  updateRadiusUi();
  loadFromLink();
  onRoute();
  window.addEventListener('hashchange', () => { loadFromLink(); onRoute(); });
})();
