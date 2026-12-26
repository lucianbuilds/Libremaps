#pragma once
// Expression evaluator for the Calculator app and the Assistant's math keyboard. No
// Arduino dependencies, so it can be tested on a computer (tools/test_math_eval.cpp).
//
// Grammar (usual precedence, ^ is right-associative, unary minus binds looser than ^):
//   expr    = term { ("+" | "-") term }
//   term    = unary { ("*" | "/" | implicit) unary }     implicit: 2x, 2(3), 3pi, 2sin(x)
//   unary   = ("-" | "+") unary | power
//   power   = postfix [ "^" unary ]
//   postfix = primary { "!" | "%" }
//   primary = number | constant | function "(" expr ")" | function unary | "(" expr ")"
// Functions: sin cos tan asin acos atan sinh cosh tanh ln log (base 10) sqrt cbrt abs exp
// floor ceil round. Constants: pi, e, ans. Variable: x. Angles use degrees when
// Context::degrees is set (inverse functions then return degrees).

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace MathEval {
struct Context {
  double x = 0;
  double y = 0;  // second variable, for graphing equations such as x^2+y^2=25
  double ans = 0;
  bool degrees = false;
};

struct Result {
  bool ok = false;
  double value = NAN;
  char error[28] = {0};
};

namespace detail {
struct Parser {
  const char *p;
  const Context &ctx;
  const char *error = nullptr;
  int depth = 0;
  Parser(const char *text, const Context &c) : p(text), ctx(c) {}

  void space() {
    while (*p == ' ') ++p;
  }
  bool fail(const char *why) {
    if (!error) error = why;
    return false;
  }
  static bool isDigit(char c) { return c >= '0' && c <= '9'; }
  static bool isAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

  // Matches a known name at p (longest first). Returns its length, 0 if none.
  int nameAt(const char *s, int &id) const {
    static const char *names[] = {"asin", "acos", "atan", "sinh", "cosh", "tanh", "sqrt", "cbrt", "floor", "ceil", "round",
                                  "sin", "cos", "tan", "log", "exp", "abs", "ans", "pi", "ln", "e", "x", "y"};
    for (int i = 0; i < int(sizeof(names) / sizeof(names[0])); ++i) {
      const size_t n = strlen(names[i]);
      bool match = true;
      for (size_t k = 0; k < n && match; ++k) match = (s[k] | 0x20) == names[i][k];
      if (match) {
        id = i;
        return int(n);
      }
    }
    return 0;
  }

  double angleIn(double v) const { return ctx.degrees ? v * 0.017453292519943295 : v; }
  double angleOut(double v) const { return ctx.degrees ? v * 57.29577951308232 : v; }

  bool expression(double &out) {
    if (++depth > 40) return fail("Too deeply nested");
    bool ok = term(out);
    while (ok) {
      space();
      if (*p == '+' || *p == '-') {
        const char op = *p++;
        double rhs;
        if (!term(rhs)) { ok = false; break; }
        out = op == '+' ? out + rhs : out - rhs;
      } else break;
    }
    --depth;
    return ok;
  }

  bool startsOperand() {
    space();
    return isDigit(*p) || *p == '.' || *p == '(' || isAlpha(*p);
  }

  bool term(double &out) {
    if (!unary(out)) return false;
    for (;;) {
      space();
      if (*p == '*' || *p == '/') {
        const char op = *p++;
        double rhs;
        if (!unary(rhs)) return false;
        if (op == '/') {
          if (rhs == 0) return fail("Divide by zero");
          out /= rhs;
        } else out *= rhs;
      } else if (startsOperand()) {  // implicit multiplication
        double rhs;
        if (!unary(rhs)) return false;
        out *= rhs;
      } else break;
    }
    return true;
  }

  bool unary(double &out) {
    space();
    if (*p == '-') { ++p; if (!unary(out)) return false; out = -out; return true; }
    if (*p == '+') { ++p; return unary(out); }
    return power(out);
  }

  bool power(double &out) {
    if (!postfix(out)) return false;
    space();
    if (*p == '^') {
      ++p;
      double exponent;
      if (!unary(exponent)) return false;
      if (out == 0 && exponent < 0) return fail("Divide by zero");
      out = pow(out, exponent);
      if (isnan(out)) return fail("Domain error");
    }
    return true;
  }

  bool postfix(double &out) {
    if (!primary(out)) return false;
    for (;;) {
      space();
      if (*p == '!') {
        ++p;
        if (out < 0 || out > 170 || out != floor(out)) return fail("Domain error");
        out = tgamma(out + 1);
      } else if (*p == '%') {
        ++p;
        out /= 100.0;
      } else break;
    }
    return true;
  }

  bool number(double &out) {
    char *end = nullptr;
    // strtod would also read "e" and "inf"; take digits and one optional exponent by hand.
    const char *s = p;
    while (isDigit(*p)) ++p;
    if (*p == '.') { ++p; while (isDigit(*p)) ++p; }
    if ((*p == 'e' || *p == 'E') && (isDigit(p[1]) || ((p[1] == '-' || p[1] == '+') && isDigit(p[2])))) {
      p += 2;
      while (isDigit(*p)) ++p;
    }
    if (p == s || (p == s + 1 && *s == '.')) return fail("Syntax error");
    char buf[40];
    const size_t n = size_t(p - s) < sizeof(buf) - 1 ? size_t(p - s) : sizeof(buf) - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    out = strtod(buf, &end);
    return true;
  }

  bool primary(double &out) {
    space();
    if (*p == '(') {
      ++p;
      if (!expression(out)) return false;
      space();
      if (*p == ')') ++p;  // a missing close bracket at the end is allowed while typing
      else if (*p) return fail("Syntax error");
      return true;
    }
    if (isDigit(*p) || *p == '.') return number(out);
    if (!isAlpha(*p)) return fail("Syntax error");
    int id = 0;
    const int len = nameAt(p, id);
    if (!len) return fail("Unknown name");
    p += len;
    enum { Asin, Acos, Atan, Sinh, Cosh, Tanh, Sqrt, Cbrt, Floor, Ceil, Round, Sin, Cos, Tan, Log, Exp, Abs, Ans, Pi, Ln, E, X, Y };
    switch (id) {
      case Pi: out = 3.14159265358979323846; return true;
      case E: out = 2.71828182845904523536; return true;
      case Ans: out = ctx.ans; return true;
      case X: out = ctx.x; return true;
      case Y: out = ctx.y; return true;
    }
    double arg;
    space();
    if (*p == '(') {
      ++p;
      if (!expression(arg)) return false;
      space();
      if (*p == ')') ++p;
      else if (*p) return fail("Syntax error");
    } else if (!unary(arg)) return false;  // sin x, sqrt 9
    switch (id) {
      case Sin: out = sin(angleIn(arg)); break;
      case Cos: out = cos(angleIn(arg)); break;
      case Tan:
        out = tan(angleIn(arg));
        if (fabs(out) > 1e15) return fail("Undefined");
        break;
      case Asin: if (arg < -1 || arg > 1) return fail("Domain error"); out = angleOut(asin(arg)); break;
      case Acos: if (arg < -1 || arg > 1) return fail("Domain error"); out = angleOut(acos(arg)); break;
      case Atan: out = angleOut(atan(arg)); break;
      case Sinh: out = sinh(arg); break;
      case Cosh: out = cosh(arg); break;
      case Tanh: out = tanh(arg); break;
      case Ln: if (arg <= 0) return fail("Domain error"); out = log(arg); break;
      case Log: if (arg <= 0) return fail("Domain error"); out = log10(arg); break;
      case Sqrt: if (arg < 0) return fail("Domain error"); out = sqrt(arg); break;
      case Cbrt: out = cbrt(arg); break;
      case Abs: out = fabs(arg); break;
      case Exp: out = exp(arg); break;
      case Floor: out = floor(arg); break;
      case Ceil: out = ceil(arg); break;
      case Round: out = round(arg); break;
      default: return fail("Syntax error");
    }
    return true;
  }
};
}  // namespace detail

inline Result evaluate(const char *text, const Context &ctx) {
  Result r;
  detail::Parser parser(text, ctx);
  double value = 0;
  parser.space();
  if (!*parser.p) { snprintf(r.error, sizeof(r.error), "Empty"); return r; }
  const bool ok = parser.expression(value);
  parser.space();
  if (ok && *parser.p) {
    snprintf(r.error, sizeof(r.error), "Syntax error");
    return r;
  }
  if (!ok) {
    snprintf(r.error, sizeof(r.error), "%s", parser.error ? parser.error : "Syntax error");
    return r;
  }
  if (isnan(value)) { snprintf(r.error, sizeof(r.error), "Domain error"); return r; }
  if (isinf(value)) { snprintf(r.error, sizeof(r.error), "Overflow"); return r; }
  r.ok = true;
  r.value = value;
  return r;
}

// Shortest readable text for a result: plain digits for ordinary sizes, scientific otherwise.
inline void format(double v, char *out, size_t size) {
  if (!(v == v) || isinf(v)) { snprintf(out, size, "Error"); return; }
  if (fabs(v) < 1e-12) v = 0;
  const double mag = fabs(v);
  if (mag != 0 && (mag >= 1e10 || mag < 1e-4)) snprintf(out, size, "%.8g", v);
  else snprintf(out, size, "%.10g", v);
}
}  // namespace MathEval
