// Calculator app (basic, scientific, graphing) and the Assistant's math keyboard.
// Included by OfflineMapNavigator.cpp after ChatUI.h. The evaluator is MathEval.h.
//   Page::Calc      Basic | Sci | Graph tabs sharing one keypad
//   Page::Graph     plot of two equations (y=..., x=..., 2x+3y=6, x^2+y^2=25): drag to pan,
//                   +/- zoom, tap a crossing or intercept to read its coordinates
//   Page::ChatMath  the same keypad inside the Assistant, with Abc / Ask AI / Note

namespace mathui {
enum class Kind : uint8_t { Insert, Clear, Delete, Equals, Degrees, Plot };
struct Key {
  const char *label;
  const char *insert;
  Kind kind;
};

// 4 x 6 number pad (the last row is the wide = / Plot key).
static const Key kNumpad[5][4] = {
    {{"C", "", Kind::Clear}, {"(", "(", Kind::Insert}, {")", ")", Kind::Insert}, {"DEL", "", Kind::Delete}},
    {{"7", "7", Kind::Insert}, {"8", "8", Kind::Insert}, {"9", "9", Kind::Insert}, {"/", "/", Kind::Insert}},
    {{"4", "4", Kind::Insert}, {"5", "5", Kind::Insert}, {"6", "6", Kind::Insert}, {"*", "*", Kind::Insert}},
    {{"1", "1", Kind::Insert}, {"2", "2", Kind::Insert}, {"3", "3", Kind::Insert}, {"-", "-", Kind::Insert}},
    {{"0", "0", Kind::Insert}, {".", ".", Kind::Insert}, {"%", "%", Kind::Insert}, {"+", "+", Kind::Insert}}};
static const Key kEquals = {"=", "", Kind::Equals};
static const Key kPlot = {"Plot", "", Kind::Plot};
// Extra row for the basic calculator.
static const Key kBasicExtra[4] = {{"Ans", "ans", Kind::Insert}, {"sqrt", "sqrt(", Kind::Insert}, {"x^2", "^2", Kind::Insert}, {"1/x", "1/(", Kind::Insert}};
// Scientific functions, 24 keys.
// The graphing keypad swaps Ans and rnd for y and =, so full equations can be typed.
static const Key kGraphFuncs[24] = {
    {"sin", "sin(", Kind::Insert}, {"cos", "cos(", Kind::Insert}, {"tan", "tan(", Kind::Insert}, {"asin", "asin(", Kind::Insert},
    {"acos", "acos(", Kind::Insert}, {"atan", "atan(", Kind::Insert}, {"ln", "ln(", Kind::Insert}, {"log", "log(", Kind::Insert},
    {"exp", "exp(", Kind::Insert}, {"10^x", "10^(", Kind::Insert}, {"sqrt", "sqrt(", Kind::Insert}, {"cbrt", "cbrt(", Kind::Insert},
    {"x^2", "^2", Kind::Insert}, {"^", "^", Kind::Insert}, {"!", "!", Kind::Insert}, {"1/x", "1/(", Kind::Insert},
    {"abs", "abs(", Kind::Insert}, {"sinh", "sinh(", Kind::Insert}, {"pi", "pi", Kind::Insert}, {"e", "e", Kind::Insert},
    {"y", "y", Kind::Insert}, {"x", "x", Kind::Insert}, {"Deg", "", Kind::Degrees}, {"=", "=", Kind::Insert}};
static const Key kFuncs[24] = {
    {"sin", "sin(", Kind::Insert}, {"cos", "cos(", Kind::Insert}, {"tan", "tan(", Kind::Insert}, {"asin", "asin(", Kind::Insert},
    {"acos", "acos(", Kind::Insert}, {"atan", "atan(", Kind::Insert}, {"ln", "ln(", Kind::Insert}, {"log", "log(", Kind::Insert},
    {"exp", "exp(", Kind::Insert}, {"10^x", "10^(", Kind::Insert}, {"sqrt", "sqrt(", Kind::Insert}, {"cbrt", "cbrt(", Kind::Insert},
    {"x^2", "^2", Kind::Insert}, {"^", "^", Kind::Insert}, {"!", "!", Kind::Insert}, {"1/x", "1/(", Kind::Insert},
    {"abs", "abs(", Kind::Insert}, {"sinh", "sinh(", Kind::Insert}, {"pi", "pi", Kind::Insert}, {"e", "e", Kind::Insert},
    {"Ans", "ans", Kind::Insert}, {"x", "x", Kind::Insert}, {"Deg", "", Kind::Degrees}, {"rnd", "round(", Kind::Insert}};

struct Pad {
  char expr[100] = {0};
  MathEval::Context ctx;
  bool justEvaluated = false;
  bool shown = false;           // the result line is a committed answer (after =)
  char result[40] = {0};
  bool resultIsError = false;
};

constexpr size_t kExprCap = sizeof(Pad::expr);

void recompute(Pad &pad, bool commit) {
  pad.resultIsError = false;
  pad.result[0] = 0;
  if (!pad.expr[0]) return;
  const MathEval::Result r = MathEval::evaluate(pad.expr, pad.ctx);
  if (r.ok) {
    MathEval::format(r.value, pad.result, sizeof(pad.result));
    if (commit) { pad.ctx.ans = r.value; pad.justEvaluated = true; pad.shown = true; }
  } else if (commit) {
    snprintf(pad.result, sizeof(pad.result), "%s", r.error);
    pad.resultIsError = true;
    pad.justEvaluated = true;
    pad.shown = true;
  }
}
void clearPad(Pad &pad) {
  pad.expr[0] = 0;
  pad.result[0] = 0;
  pad.justEvaluated = pad.shown = pad.resultIsError = false;
}
void backspace(Pad &pad) {
  size_t n = strlen(pad.expr);
  if (!n) return;
  // Remove a whole function name ("sin(") or constant ("pi", "ans") at once.
  size_t cut = 1;
  if (pad.expr[n - 1] == '(') {
    size_t k = n - 1;
    while (k > 0 && ((pad.expr[k - 1] >= 'a' && pad.expr[k - 1] <= 'z'))) --k;
    if (k < n - 1) cut = n - k;
  } else if (n >= 3 && !strcmp(pad.expr + n - 3, "ans")) cut = 3;
  else if (n >= 2 && !strcmp(pad.expr + n - 2, "pi")) cut = 2;
  pad.expr[n - cut] = 0;
  pad.justEvaluated = pad.shown = false;
  recompute(pad, false);
}
void insert(Pad &pad, const char *text) {
  const bool continuation = text[0] == '+' || text[0] == '-' || text[0] == '*' || text[0] == '/' || text[0] == '^' || text[0] == '!' || text[0] == '%';
  if (pad.justEvaluated) {
    if (continuation && pad.result[0] && !pad.resultIsError) snprintf(pad.expr, kExprCap, "ans");
    else pad.expr[0] = 0;
    pad.justEvaluated = pad.shown = false;
  }
  if (strlen(pad.expr) + strlen(text) >= kExprCap) return;
  strcat(pad.expr, text);
  recompute(pad, false);
}
// Applies a key. Returns true when it was Plot.
bool apply(Pad &pad, const Key &key) {
  switch (key.kind) {
    case Kind::Insert: insert(pad, key.insert); break;
    case Kind::Clear: clearPad(pad); break;
    case Kind::Delete: backspace(pad); break;
    case Kind::Equals: recompute(pad, true); break;
    case Kind::Degrees: pad.ctx.degrees = !pad.ctx.degrees; recompute(pad, false); break;
    case Kind::Plot: return true;
  }
  return false;
}

// ---- keypad geometry ----------------------------------------------------------------
struct Cell { int x, y, w, h; const Key *key; };
constexpr int kMaxCells = 24 + 24 + 4;
Cell cells[kMaxCells];
int cellCount = 0;
bool degreesNow = false;  // label for the Deg/Rad key

// Lays out the keypad between top and bottom. full = scientific functions too.
void layoutPad(int top, int bottom, bool full, bool plotKey) {
  cellCount = 0;
  const int W = screenWidth(), pad = 4;
  auto add = [&](int x, int y, int w, int h, const Key *k) { if (cellCount < kMaxCells) cells[cellCount++] = Cell{x, y, w, h, k}; };
  const int avail = bottom - top;
  const Key *funcs = plotKey ? kGraphFuncs : kFuncs;
  if (!full) {  // basic: extras row + numpad rows + equals
    const int rows = 7, ch = avail / rows, cw = (W - 2 * pad) / 4;
    for (int c = 0; c < 4; ++c) add(pad + c * cw, top, cw, ch, &kBasicExtra[c]);
    for (int r = 0; r < 5; ++r)
      for (int c = 0; c < 4; ++c) add(pad + c * cw, top + (r + 1) * ch, cw, ch, &kNumpad[r][c]);
    add(pad, top + 6 * ch, 4 * cw, ch, plotKey ? &kPlot : &kEquals);
    return;
  }
  if (!isPortrait()) {  // functions left (4 x 6), number pad right (4 x 6)
    const int rows = 6, ch = avail / rows, fw = W * 48 / 100, fcw = (fw - pad) / 4, nx = fw + 4, ncw = (W - nx - pad) / 4;
    for (int i = 0; i < 24; ++i) add(pad + (i % 4) * fcw, top + (i / 4) * ch, fcw, ch, &funcs[i]);
    for (int r = 0; r < 5; ++r)
      for (int c = 0; c < 4; ++c) add(nx + c * ncw, top + r * ch, ncw, ch, &kNumpad[r][c]);
    add(nx, top + 5 * ch, 4 * ncw, ch, plotKey ? &kPlot : &kEquals);
  } else {  // functions on top (6 x 4), number pad below (4 x 6)
    const int rows = 10, ch = avail / rows, fcw = (W - 2 * pad) / 6, ncw = (W - 2 * pad) / 4;
    for (int i = 0; i < 24; ++i) add(pad + (i % 6) * fcw, top + (i / 6) * ch, fcw, ch, &funcs[i]);
    for (int r = 0; r < 5; ++r)
      for (int c = 0; c < 4; ++c) add(pad + c * ncw, top + (4 + r) * ch, ncw, ch, &kNumpad[r][c]);
    add(pad, top + 9 * ch, 4 * ncw, ch, plotKey ? &kPlot : &kEquals);
  }
}
void drawPad() {
  for (int i = 0; i < cellCount; ++i) {
    const Cell &c = cells[i];
    const Key &k = *c.key;
    const bool op = k.kind == Kind::Insert && strchr("+-*/", k.label[0]) && !k.label[1];
    uint16_t fill = C_CARD, ink = C_TEXT;
    if (k.kind == Kind::Equals || k.kind == Kind::Plot) { fill = C_GOOD; ink = inkOn(fill); }
    else if (op) { fill = C_BLUE; ink = inkOn(fill); }
    else if (k.kind == Kind::Clear || k.kind == Kind::Delete) { fill = C_LINE; ink = C_TEXT; }
    cardBox(c.x + 1, c.y + 1, c.w - 2, c.h - 2, fill, 6);
    tft.setTextColor(ink);
    const char *label = k.kind == Kind::Degrees ? (degreesNow ? "Deg" : "Rad") : k.label;
    const bool big = c.h >= 26 && strlen(label) <= 5;
    tft.drawCentreString(label, c.x + c.w / 2, c.y + c.h / 2 - (big ? 8 : 4), big ? 2 : 1);
  }
}
const Key *keyAt(int x, int y) {
  for (int i = 0; i < cellCount; ++i)
    if (x >= cells[i].x && x < cells[i].x + cells[i].w && y >= cells[i].y && y < cells[i].y + cells[i].h) return cells[i].key;
  return nullptr;
}

// Expression card: the typed expression (right aligned, tail shown if long) and its result.
void drawDisplay(int y, int h, const Pad &pad) {
  const int W = screenWidth();
  cardBox(6, y, W - 12, h, C_CARD);
  tft.setTextColor(C_MUTED);
  tft.drawString(pad.ctx.degrees ? "DEG" : "RAD", 14, y + 6, 1);
  char shown[110];
  snprintf(shown, sizeof(shown), "%s", pad.expr);
  while (strlen(shown) > 1 && tft.textWidth(shown, 2) > W - 40) memmove(shown, shown + 1, strlen(shown));
  tft.setTextColor(C_TEXT);
  tft.drawRightString(shown[0] ? shown : "0", W - 16, y + 6, 2);
  if (pad.result[0]) {
    tft.setTextColor(pad.resultIsError ? C_ALERT : pad.shown ? C_TEXT : C_MUTED);
    char line[48];
    snprintf(line, sizeof(line), "%s%s", pad.resultIsError ? "" : "= ", pad.result);
    tft.drawRightString(line, W - 16, y + h - 28, 4);
  }
}

// ---- calculator page ------------------------------------------------------------------
enum class Tab : uint8_t { Basic, Sci, Graph };
Tab tab = Tab::Basic;
Pad calcPad;
Pad graphPad[2];
uint8_t graphField = 0;
float gCx = 0, gCy = 0, gPpu = 20;  // plot centre (units) and pixels per unit
int gTrace = -1;                     // trace column, -1 = none
bool gPressing = false, gDragging = false;
int16_t gX0 = 0, gY0 = 0, gLastX = 0, gLastY = 0;
uint32_t gLastDraw = 0;

constexpr int kHeader = 40, kDisplayTop = 44;
static const uint16_t kCurve[2] = {0x1D7F, 0xD000};
Pad &activePad() { return tab == Tab::Graph ? graphPad[graphField] : calcPad; }

void tabs() {
  static const char *names[] = {"Basic", "Sci", "Graph"};
  const int W = screenWidth();
  tft.setTextColor(C_TEXT, C_BG);
  backButton("Back");
  const int tw = (W - 100) / 3;
  for (int i = 0; i < 3; ++i) roundedButton(92 + i * tw, 8, tw - 4, 32, names[i], i == (int)tab ? C_BLUE : C_CARD);
}
void renderCalc() {
  tft.setTextDatum(TL_DATUM);
  tft.fillScreen(C_BG);
  tabs();
  const int W = screenWidth(), H = screenHeight();
  degreesNow = activePad().ctx.degrees;
  if (tab == Tab::Graph) {
    // Two equation fields, the selected one is edited by the keypad. They start blank:
    // type y=..., x=..., or a full equation such as 2x+3y=6.
    for (int f = 0; f < 2; ++f) {
      const int y = kDisplayTop + f * 30;
      cardBox(6, y, W - 12, 28, f == graphField ? C_BLUE : C_CARD, 8);
      tft.fillCircle(19, y + 14, 5, kCurve[f]);
      if (!graphPad[f].expr[0]) {
        tft.setTextColor(f == graphField ? 0xFFFF : C_MUTED);
        tft.drawString("Equation: y=2x+1, x=3, x^2+y^2=25", 32, y + 9, 1);
        continue;
      }
      tft.setTextColor(f == graphField ? 0xFFFF : C_TEXT);
      char fitted[120];
      snprintf(fitted, sizeof(fitted), "%s", graphPad[f].expr);
      while (strlen(fitted) > 1 && tft.textWidth(fitted, 2) > W - 56) memmove(fitted, fitted + 1, strlen(fitted));
      tft.drawString(fitted, 32, y + 6, 2);
    }
    layoutPad(kDisplayTop + 66, H - 14, true, true);
  } else {
    drawDisplay(kDisplayTop, 58, calcPad);
    layoutPad(kDisplayTop + 64, H - 14, tab == Tab::Sci, false);
  }
  drawPad();
}

void resetGraphWindow() {
  gCx = gCy = 0;
  gPpu = screenWidth() / 20.0f;
  gTrace = -1;
}
void openGraph() {
  if (!(gPpu > 0)) resetGraphWindow();
  gTrace = -1;
  page = Page::Graph;
}
// ---- equations ------------------------------------------------------------------------
// A field holds a full equation. No "=" means y=<text>. y=<f(x)> is drawn as a function;
// anything else (x=3, 2x+3y=6, x^2+y^2=25) is drawn as the curve where left minus right is 0.
struct Eq {
  char lhs[100], rhs[100];
  bool valid, explicitY;
};
Eq eqs[2];
void trimInto(char *dst, size_t n, const char *s, size_t len) {
  while (len && *s == ' ') { ++s; --len; }
  while (len && s[len - 1] == ' ') --len;
  if (len >= n) len = n - 1;
  memcpy(dst, s, len);
  dst[len] = 0;
}
void parseEq(const char *text, Eq &e) {
  e.valid = e.explicitY = false;
  e.lhs[0] = e.rhs[0] = 0;
  if (!text[0]) return;
  const char *eq = strchr(text, '=');
  if (!eq) {
    snprintf(e.lhs, sizeof(e.lhs), "y");
    trimInto(e.rhs, sizeof(e.rhs), text, strlen(text));
  } else {
    trimInto(e.lhs, sizeof(e.lhs), text, size_t(eq - text));
    trimInto(e.rhs, sizeof(e.rhs), eq + 1, strlen(eq + 1));
  }
  e.valid = true;
  e.explicitY = !strcmp(e.lhs, "y") && !strpbrk(e.rhs, "yY=");
}
void prepareEqs() {
  for (int f = 0; f < 2; ++f) parseEq(graphPad[f].expr, eqs[f]);
}
double evalSide(const char *text, const MathEval::Context &base, double x, double y) {
  MathEval::Context ctx = base;
  ctx.x = x;
  ctx.y = y;
  const MathEval::Result r = MathEval::evaluate(text, ctx);
  return r.ok ? r.value : NAN;
}
// Left minus right; the equation holds where this is 0.
double evalF(int f, double x, double y) {
  return evalSide(eqs[f].lhs, graphPad[f].ctx, x, y) - evalSide(eqs[f].rhs, graphPad[f].ctx, x, y);
}
// Returns true and fills msg when an equation cannot be read.
bool equationError(int f, char *msg, size_t n) {
  Eq e;
  parseEq(graphPad[f].expr, e);
  if (!e.valid) return false;
  const char *sides[2] = {e.lhs, e.rhs};
  for (const char *side : sides) {
    MathEval::Context ctx = graphPad[f].ctx;
    ctx.x = ctx.y = 1;
    const MathEval::Result r = MathEval::evaluate(side, ctx);
    if (!r.ok && strcmp(r.error, "Domain error") && strcmp(r.error, "Divide by zero") && strcmp(r.error, "Undefined")) {
      snprintf(msg, n, "Equation %d: %s", f + 1, r.error);
      return true;
    }
  }
  return false;
}

float niceStep(float raw) {
  const float p = powf(10.0f, floorf(log10f(raw)));
  const float m = raw / p;
  return (m < 1.5f ? 1.0f : m < 3.5f ? 2.0f : m < 7.5f ? 5.0f : 10.0f) * p;
}
constexpr int kGraphBar = 56;
bool gMark = false;  // an intersection or intercept the user tapped
double gMarkX = 0, gMarkY = 0;

void fitGraph() {
  prepareEqs();
  const int W = screenWidth(), plotH = screenHeight() - kGraphBar;
  double lo = 1e30, hi = -1e30;
  for (int f = 0; f < 2; ++f) {
    if (!eqs[f].valid || !eqs[f].explicitY) continue;
    for (int px = 0; px < W; px += 4) {
      const double y = evalSide(eqs[f].rhs, graphPad[f].ctx, gCx + (px - W / 2) / gPpu, 0);
      if (isfinite(y) && fabs(y) < 1e6) { lo = min(lo, y); hi = max(hi, y); }
    }
  }
  if (hi < lo) return;
  if (hi - lo < 1e-6) { lo -= 1; hi += 1; }
  gCy = (float)((lo + hi) / 2);
  gPpu = (float)((plotH - 40) / (hi - lo));
  gPpu = constrain(gPpu, 0.001f, 100000.0f);
}

// Draws the curve where evalF is 0 by marching squares: each grid cell whose corners differ in
// sign is crossed by the curve, and the crossing on each edge is found by interpolation.
void drawImplicit(int f, int W, int plotH, int cs) {
  const int nx = W / cs + 2, ny = plotH / cs + 2;
  static float rowA[130], rowB[130];
  if (nx > 130) return;
  float *top = rowA, *bot = rowB;
  auto fill = [&](float *row, int j) {
    for (int i = 0; i < nx; ++i)
      row[i] = (float)evalF(f, gCx + (i * cs - W / 2) / (double)gPpu, gCy - (j * cs - plotH / 2) / (double)gPpu);
  };
  fill(top, 0);
  for (int j = 0; j < ny - 1; ++j) {
    fill(bot, j + 1);
    for (int i = 0; i < nx - 1; ++i) {
      const float a = top[i], b = top[i + 1], c = bot[i + 1], d = bot[i];
      if (!isfinite(a) || !isfinite(b) || !isfinite(c) || !isfinite(d)) continue;
      const bool sa = a > 0, sb = b > 0, sc = c > 0, sd = d > 0;
      if (sa == sb && sb == sc && sc == sd) continue;
      const float x0 = float(i * cs), y0 = float(j * cs), x1 = x0 + cs, y1 = y0 + cs;
      float qx[4], qy[4];
      int n = 0;
      if (sa != sb) { const float t = a / (a - b); qx[n] = x0 + t * cs; qy[n++] = y0; }
      if (sb != sc) { const float t = b / (b - c); qx[n] = x1; qy[n++] = y0 + t * cs; }
      if (sd != sc) { const float t = d / (d - c); qx[n] = x0 + t * cs; qy[n++] = y1; }
      if (sa != sd) { const float t = a / (a - d); qx[n] = x0; qy[n++] = y0 + t * cs; }
      for (int k = 0; k + 1 < n; k += 2) {
        tft.drawLine((int)qx[k], (int)qy[k], (int)qx[k + 1], (int)qy[k + 1], kCurve[f]);
        tft.drawLine((int)qx[k], (int)qy[k] + 1, (int)qx[k + 1], (int)qy[k + 1] + 1, kCurve[f]);
      }
    }
    float *swap = top; top = bot; bot = swap;
  }
}

// ---- intersections ---------------------------------------------------------------------
// Curves 0 and 1 are the equations; 2 is the x axis (y=0) and 3 the y axis (x=0), so tapping
// where a curve crosses an axis reports its zero or intercept as well.
double evalCurve(int idx, double x, double y) {
  if (idx == 2) return y;
  if (idx == 3) return x;
  return evalF(idx, x, y);
}
bool curveActive(int idx) { return idx >= 2 || eqs[idx].valid; }
// Newton's method on two curves. Steps are capped so a start near the tap stays near it.
bool newton(int a, int b, double &x, double &y, double maxStep) {
  for (int it = 0; it < 30; ++it) {
    const double f1 = evalCurve(a, x, y), f2 = evalCurve(b, x, y);
    if (!isfinite(f1) || !isfinite(f2)) return false;
    const double hx = 1e-6 * (1 + fabs(x)), hy = 1e-6 * (1 + fabs(y));
    const double a11 = (evalCurve(a, x + hx, y) - f1) / hx, a12 = (evalCurve(a, x, y + hy) - f1) / hy;
    const double a21 = (evalCurve(b, x + hx, y) - f2) / hx, a22 = (evalCurve(b, x, y + hy) - f2) / hy;
    const double det = a11 * a22 - a12 * a21;
    if (!isfinite(det) || fabs(det) < 1e-14) return false;
    double dx = (f1 * a22 - f2 * a12) / det, dy = (a11 * f2 - a21 * f1) / det;
    const double len = sqrt(dx * dx + dy * dy);
    if (len > maxStep) { dx *= maxStep / len; dy *= maxStep / len; }
    x -= dx;
    y -= dy;
    if (fabs(x) > 1e7 || fabs(y) > 1e7) return false;
    if (fabs(dx) < 1e-10 * (1 + fabs(x)) && fabs(dy) < 1e-10 * (1 + fabs(y))) {
      const double tol = 1e-6 * (1 + fabs(x) + fabs(y));
      return fabs(evalCurve(a, x, y)) < tol && fabs(evalCurve(b, x, y)) < tol;
    }
  }
  return false;
}
// Finds the crossing of two curves (or a curve and an axis) nearest the tapped pixel.
bool findIntersection(int tx, int ty) {
  prepareEqs();
  if (!eqs[0].valid && !eqs[1].valid) return false;
  const int W = screenWidth(), plotH = screenHeight() - kGraphBar;
  const double mx = gCx + (tx - W / 2) / (double)gPpu, my = gCy - (ty - plotH / 2) / (double)gPpu;
  const double ring = 14.0 / gPpu;
  double bestD = 1e30, bx = 0, by = 0;
  for (int a = 0; a < 4; ++a)
    for (int b = a + 1; b < 4; ++b) {
      if (!curveActive(a) || !curveActive(b) || (a == 2 && b == 3)) continue;
      for (int s = 0; s < 9; ++s) {
        double x = mx, y = my;
        if (s) { const double ang = (s - 1) * 0.7853981633974483; x += ring * cos(ang); y += ring * sin(ang); }
        if (!newton(a, b, x, y, 40.0 / gPpu)) continue;
        const double dx = (x - mx) * gPpu, dy = (y - my) * gPpu, d = sqrt(dx * dx + dy * dy);
        if (d < bestD) { bestD = d; bx = x; by = y; }
      }
    }
  if (bestD > 32) return false;
  gMarkX = fabs(bx) < 1e-9 ? 0 : bx;
  gMarkY = fabs(by) < 1e-9 ? 0 : by;
  return true;
}

void renderGraph() {
  tft.setTextDatum(TL_DATUM);
  tft.fillScreen(C_BG);
  prepareEqs();
  const int W = screenWidth(), H = screenHeight(), plotH = H - kGraphBar;
  const float step = niceStep(60.0f / gPpu);
  auto sx = [&](float x) { return int(W / 2 + (x - gCx) * gPpu); };
  auto sy = [&](float y) { return int(plotH / 2 - (y - gCy) * gPpu); };
  // Grid and labels.
  const float x0 = gCx - (W / 2) / gPpu, x1 = gCx + (W / 2) / gPpu, y0 = gCy - (plotH / 2) / gPpu, y1 = gCy + (plotH / 2) / gPpu;
  tft.setTextColor(C_MUTED);
  for (float gx = ceilf(x0 / step) * step; gx <= x1; gx += step) {
    const int px = sx(gx);
    tft.drawFastVLine(px, 0, plotH, fabsf(gx) < step * 0.01f ? C_TEXT : C_LINE);
    char t[16];
    snprintf(t, sizeof(t), "%.4g", fabsf(gx) < step * 0.01f ? 0.0f : gx);
    const int ay = constrain(sy(0) + 3, 2, plotH - 12);
    if (fabsf(gx) >= step * 0.01f) tft.drawCentreString(t, px, ay, 1);
  }
  for (float gy = ceilf(y0 / step) * step; gy <= y1; gy += step) {
    const int py = sy(gy);
    tft.drawFastHLine(0, py, W, fabsf(gy) < step * 0.01f ? C_TEXT : C_LINE);
    char t[16];
    snprintf(t, sizeof(t), "%.4g", gy);
    const int ax = constrain(sx(0) + 3, 2, W - 40);
    if (fabsf(gy) >= step * 0.01f) tft.drawString(t, ax, py - 9, 1);
  }
  // Curves.
  for (int f = 0; f < 2; ++f) {
    if (!eqs[f].valid) continue;
    if (!eqs[f].explicitY) { drawImplicit(f, W, plotH, gDragging ? 8 : 5); continue; }
    int prevX = 0, prevY = 0;
    bool havePrev = false;
    for (int px = 0; px < W; ++px) {
      const double y = evalSide(eqs[f].rhs, graphPad[f].ctx, gCx + (px - W / 2) / (double)gPpu, 0);
      if (!isfinite(y)) { havePrev = false; continue; }
      const double py = plotH / 2 - (y - gCy) * gPpu;
      const int ipy = (int)constrain(py, -4000.0, 4000.0);
      if (havePrev && abs(ipy - prevY) < plotH * 2) {
        tft.drawLine(prevX, prevY, px, ipy, kCurve[f]);
        tft.drawLine(prevX, prevY + 1, px, ipy + 1, kCurve[f]);
      }
      prevX = px;
      prevY = ipy;
      havePrev = true;
    }
  }
  // Tapped intersection or intercept.
  if (gMark) {
    const int mx = sx((float)gMarkX), my = sy((float)gMarkY);
    tft.drawCircle(mx, my, 8, C_ALERT);
    tft.fillCircle(mx, my, 3, C_ALERT);
    char xs[20], ys[20], line[48];
    MathEval::format(gMarkX, xs, sizeof(xs));
    MathEval::format(gMarkY, ys, sizeof(ys));
    snprintf(line, sizeof(line), "(%s, %s)", xs, ys);
    tft.fillRoundRect(6, 40, tft.textWidth(line, 2) + 14, 22, 6, C_CARD);
    tft.setTextColor(C_ALERT);
    tft.drawString(line, 12, 44, 2);
  }
  // Trace readout for functions of x.
  if (gTrace >= 0) {
    const double x = gCx + (gTrace - W / 2) / (double)gPpu;
    tft.drawFastVLine(gTrace, 0, plotH, C_ALERT);
    char line[64];
    int row = 0;
    for (int f = 0; f < 2; ++f) {
      if (!eqs[f].valid || !eqs[f].explicitY) continue;
      const double y = evalSide(eqs[f].rhs, graphPad[f].ctx, x, 0);
      char xs[20], ys[20];
      MathEval::format(x, xs, sizeof(xs));
      MathEval::format(y, ys, sizeof(ys));
      snprintf(line, sizeof(line), "x=%s  y=%s", xs, ys);
      tft.fillRoundRect(6, 40 + row * 22, tft.textWidth(line, 2) + 14, 20, 6, C_CARD);
      tft.setTextColor(kCurve[f]);
      tft.drawString(line, 12, 43 + row * 22, 2);
      if (isfinite(y)) tft.fillCircle(gTrace, (int)constrain(plotH / 2 - (y - gCy) * gPpu, -50.0, 4000.0), 4, kCurve[f]);
      ++row;
    }
  }
  // Controls.
  tft.fillRect(0, plotH, W, kGraphBar, C_BG);
  const int bw = (W - 12) / 5;
  static const char *labels[5] = {"Exit", "-", "+", "Fit", "Reset"};
  for (int i = 0; i < 5; ++i) roundedButton(6 + i * bw, plotH + 6, bw - 4, 38, labels[i]);
}

void tapCalc(int x, int y) {
  if (y < kHeader) {
    if (x < 88) { page = appReturn; return; }
    const int tw = (screenWidth() - 100) / 3;
    const int i = (x - 92) / tw;
    if (i >= 0 && i < 3) tab = (Tab)i;
    return;
  }
  if (tab == Tab::Graph && y >= kDisplayTop && y < kDisplayTop + 60) {
    graphField = (y - kDisplayTop) / 30 ? 1 : 0;
    return;
  }
  const Key *k = keyAt(x, y);
  if (!k) return;
  Pad &pad = activePad();
  if (apply(pad, *k)) {
    if (!graphPad[0].expr[0] && !graphPad[1].expr[0]) { showNotice("Type an equation first"); return; }
    for (int f = 0; f < 2; ++f) {  // check what was typed, so an error is explained
      char msg[48];
      if (equationError(f, msg, sizeof(msg))) { showNotice(msg); return; }
    }
    openGraph();
  }
  // Degrees apply to both graph fields.
  if (k->kind == Kind::Degrees && tab == Tab::Graph) graphPad[1 - graphField].ctx.degrees = pad.ctx.degrees;
  if (k->kind == Kind::Degrees && tab != Tab::Graph) graphPad[0].ctx.degrees = graphPad[1].ctx.degrees = calcPad.ctx.degrees;
}
void tapGraph(int x, int y) {
  const int H = screenHeight(), plotH = H - kGraphBar;
  screenDirty = true;  // every tap here changes what is drawn
  if (y >= plotH) {
    const int i = (x - 6) / ((screenWidth() - 12) / 5);
    if (i == 0) { page = Page::Calc; tab = Tab::Graph; gMark = false; gTrace = -1; }
    else if (i == 1) gPpu = max(0.001f, gPpu / 1.5f);
    else if (i == 2) gPpu = min(100000.0f, gPpu * 1.5f);
    else if (i == 3) fitGraph();
    else if (i == 4) { resetGraphWindow(); gMark = false; }
    return;
  }
  if (findIntersection(x, y)) { gMark = true; gTrace = -1; }
  else { gMark = false; gTrace = x; }
}
void open() {
  page = Page::Calc;
  if (!(gPpu > 0) || gPpu == 20) resetGraphWindow();
}

void press(int x, int y) {
  if (page == Page::Graph) {
    gPressing = true;
    gDragging = false;
    gX0 = gLastX = (int16_t)x;
    gY0 = gLastY = (int16_t)y;
    return;
  }
  if (page == Page::Calc) tapCalc(x, y);
}
void track(bool down, int x, int y) {
  if (page != Page::Graph) { gPressing = false; return; }
  if (!gPressing) return;
  const int plotH = screenHeight() - kGraphBar;
  if (down) {
    if (!gDragging && gY0 < plotH && (abs(x - gX0) > 10 || abs(y - gY0) > 10)) gDragging = true;
    if (gDragging) {
      gCx -= (x - gLastX) / gPpu;
      gCy += (y - gLastY) / gPpu;
      gTrace = -1;
      if (millis() - gLastDraw >= 60) { gLastDraw = millis(); screenDirty = true; }
    }
    gLastX = (int16_t)x;
    gLastY = (int16_t)y;
  } else {
    gPressing = false;
    if (gDragging) screenDirty = true;
    else tapGraph(gX0, gY0);
  }
}

// ---- Assistant math keyboard --------------------------------------------------------
Pad chatPad;

void openChatMath() {
  page = Page::ChatMath;
}
void renderChatMath() {
  tft.setTextDatum(TL_DATUM);
  tft.fillScreen(C_BG);
  const int W = screenWidth(), H = screenHeight();
  tft.setTextColor(C_TEXT, C_BG);
  backButton("Chat");
  const int bw = (W - 96) / 3;
  roundedButton(88, 8, bw - 4, 32, "Abc");
  roundedButton(88 + bw, 8, bw - 4, 32, "Ask AI");
  roundedButton(88 + 2 * bw, 8, bw - 4, 32, "Note");
  degreesNow = chatPad.ctx.degrees;
  drawDisplay(kDisplayTop, 58, chatPad);
  layoutPad(kDisplayTop + 64, H - 14, true, false);
  drawPad();
}
void tapChatMath(int x, int y) {
  if (y < kHeader) {
    if (x < 84) { page = Page::Chat; return; }
    const int bw = (screenWidth() - 96) / 3;
    const int i = (x - 88) / bw;
    if (i == 0) {  // the regular keyboard, starting from what is typed
      beginEditor(EditTarget::Chat, Page::ChatMath, chatPad.expr);
    } else if (i == 1) {  // ask the assistant
      if (!chatPad.expr[0]) { showNotice("Type a math expression first"); return; }
      if (!WifiLink::connected()) { showNotice("Join a Wi-Fi network first"); return; }
      char msg[140];
      snprintf(msg, sizeof(msg), "Explain step by step: %s", chatPad.expr);
      chatui::submit(msg);
      page = Page::Chat;
    } else if (i == 2) {  // add the device's own answer to the conversation
      if (!chatPad.expr[0]) { showNotice("Type a math expression first"); return; }
      recompute(chatPad, true);
      char line[140];
      Chat::add(true, chatPad.expr);
      snprintf(line, sizeof(line), chatPad.resultIsError ? "%s (calculated on the device)" : "= %s (calculated on the device)", chatPad.result);
      Chat::add(false, line);
      chatui::saveCurrent();
      chatui::scroll = 0;
      page = Page::Chat;
    }
    return;
  }
  const Key *k = keyAt(x, y);
  if (k) apply(chatPad, *k);
}
void pressAny(int x, int y) {
  if (page == Page::ChatMath) tapChatMath(x, y);
  else press(x, y);
}
}  // namespace mathui
