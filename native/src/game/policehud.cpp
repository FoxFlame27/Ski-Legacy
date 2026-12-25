#include "game/policehud.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

namespace {
const float PIf = 3.14159265f;
float easeOut(double t) { float e = float(std::clamp(t, 0.0, 1.0)); return 1 - std::pow(1 - e, 3.f); }
/// the star of police.js STAR (viewBox 24) in a box of side s at (x, y)
void star(Ui& ui, float x, float y, float s, const vec4& c) {
  static const float P[10][2] = {{12, 1.8f}, {15.1f, 8.4f}, {22.2f, 9.3f}, {17, 14.2f}, {18.4f, 21.3f}, {12, 17.8f}, {5.6f, 21.3f}, {7, 14.2f}, {1.8f, 9.3f}, {8.9f, 8.4f}};
  const float k = s / 24;
  vec2 ctr(x + 12 * k, y + 12.4f * k);
  for (int i = 0; i < 10; i++) {
    vec2 p0(x + P[i][0] * k, y + P[i][1] * k), p1(x + P[(i + 1) % 10][0] * k, y + P[(i + 1) % 10][1] * k);
    ui.tri(ctr, p0, p1, c);
    ui.capsule(p0, p1, 1.f, c);
  }
}
/// the little patrol car of POLICE_CAR_ICON (viewBox 26 x 13)
void carIcon(Ui& ui, float x, float y, float w, float h, const vec4& c) {
  const float kx = w / 26, ky = h / 13;
  const vec4 ink = hex(0x101a2a, 0.95f);   // (it stands on the dark glass)
  auto P = [&](float px, float py) { return vec2(x + px * kx, y + py * ky); };
  ui.polyAA({P(2, 9.9f), P(2, 6.6f), P(7, 4.8f), P(21, 4.9f), P(24.7f, 6.2f), P(24.7f, 9.9f)}, c);   // the body
  ui.polyAA({P(7, 4.8f), P(10, 1.5f), P(17.2f, 1.1f), P(20.9f, 4.9f)}, c);                              // the cabin
  ui.polyAA({P(9.6f, 4.9f), P(11.8f, 2.4f), P(14.2f, 2.4f), P(14.2f, 4.9f)}, ink);                      // the windows
  ui.polyAA({P(15.6f, 2.4f), P(17.7f, 2.4f), P(19.8f, 4.9f), P(15.6f, 4.9f)}, ink);
  for (float wx : {7.f, 19.2f}) { vec2 q = P(wx, 10.4f); ui.circle(q.x, q.y, 2.6f * kx, ink); ui.circle(q.x, q.y, 1.8f * kx, c); }
  ui.roundRect(x + 12.2f * kx, y, 3 * kx, 1.2f * ky, 0.4f * kx, hex(0x4d8dff));                                    // the light bar
}
} // namespace

// The wanted card, top right: the stars and the chase clock, one line that says what to do, the escape bar with the
// patrol cars after you. A thin line of blue and red light runs along its top edge.
float drawPoliceHud(Ui& ui, const PoliceHudState& s) {
  const float u = std::max(ui.dpr() * 0.92f, ui.cssU()), W = float(ui.width());
  const vec4 dim = hex(0xffffff, 0.74f), hot = hex(0xff5a47), cool = hex(0x5fd39a), amber = hex(0xffb347), blueL = hex(0x4d8dff);
  Ui::Tabular tab(ui);
  const float w = 316 * u, pad = 16 * u, inner = w - 2 * pad;
  const vec4 sc = s.stateCls == "hot" || s.hot ? hot : s.stateCls == "lost" ? cool : amber;
  const std::vector<std::string> msg = uiw::wrap(ui, s.msg, 15 * u, UiFont::BodySemi, inner);
  // (the tip only while there is something to decide: its first line is enough in a chase)
  std::vector<std::string> tip = uiw::wrap(ui, s.tip, 12 * u, UiFont::BodyMed, inner);
  if (tip.size() > 4) tip.resize(4);
  const bool esc = !s.esc.empty(), radio = !s.radio.empty();
  std::vector<std::pair<std::string, vec4>> facts;
  if (s.air) facts.push_back({s.heliCls == "lost" ? "HELICOPTER LOST YOU" : s.heliCls == "come" ? "HELICOPTER COMING" : "HELICOPTER", s.heliCls == "lost" ? cool : blueL});
  if (!s.rb.empty()) facts.push_back({s.rb, amber});
  if (!s.tyres.empty()) facts.push_back({s.tyres, amber});
  const bool calm = s.stage >= 0;
  const float starS = 21 * u, stepH = calm ? 19 * u + 10 * u : 0, lhM = 15 * u * 1.32f, lhT = 12 * u * 1.4f, factH = 19 * u;
  int factRows = facts.empty() ? 0 : 1;
  { float cx = 0; for (auto& f : facts) { const float cw = ui.textWidth(f.first, 10 * u, UiFont::BodyHeavy, 0.08f) + 16 * u; if (cx > 0 && cx + cw > inner) { factRows++; cx = 0; } cx += cw + 6 * u; } }
  float h = 14 * u + starS + 9 * u + stepH + 14 * u + 2 * u + lhM * float(msg.size());
  if (!tip.empty()) h += 3 * u + lhT * float(tip.size());
  if (factRows) h += 9 * u + float(factRows) * factH + float(factRows - 1) * 5 * u;
  if (esc) h += 12 * u + 14 * u + 5 * u + 6 * u + 9 * u + 14 * u;
  h += 15 * u;
  const float e = easeOut(s.shownFor / 0.45), x = W - 22 * u - w + 40 * u * (1 - e), y = 22 * u;
  ui.pushAlpha(e);
  uiw::glass(ui, x, y, w, h, 12 * u, u);
  {   // the light bar: blue sweeping from the left, red from the right
    const float ph = float(std::fmod(s.now, 1.0)), kb = std::pow(std::max(0.f, std::sin(ph * 2 * PIf)), 0.6f), kr = std::pow(std::max(0.f, -std::sin(ph * 2 * PIf)), 0.6f);
    const float by = y + 1 * u, bx = x + 12 * u, bw = w - 24 * u, k = s.search ? 0.4f : 1.f;
    ui.rectGradient(bx, by, bw / 2, 2.5f * u, a(blueL, (0.25f + 0.75f * kb) * k), a(blueL, 0));
    ui.rectGradient(bx + bw / 2, by, bw / 2, 2.5f * u, a(hot, 0), a(hot, (0.25f + 0.75f * kr) * k));
  }
  const float lx = x + pad;
  float ty = y + 14 * u;
  const bool blink = s.search && std::fmod(s.now, 0.9) > 0.45;
  if (calm) {
    carIcon(ui, lx, ty + 2 * u, 34 * u, 17 * u, hex(0xffffff, 0.92f));
    ui.textLH(lx + 44 * u, ty, starS, 16 * u, UiFont::CondBold, white, "POLIZEI", UiAlign::Left, 0.10f);
    ui.textLH(lx + inner, ty, starS, 12 * u, UiFont::BodySemi, dim, s.near, UiAlign::Right);
    ty += starS + 9 * u;
    // how far it has come
    static const char* STEP[3] = {"NOTICED", "STOP", "TICKET"};
    const float g = 6 * u, sw = (inner - 2 * g) / 3;
    for (int i = 0; i < 3; i++) {
      const float sx = lx + float(i) * (sw + g), on = i < s.stage ? 0.55f : i == s.stage ? 1.f : 0.f;
      ui.roundRect(sx, ty, sw, 3 * u, 1.5f * u, hex(0xffffff, 0.16f));
      if (on > 0) ui.roundRect(sx, ty, sw, 3 * u, 1.5f * u, a(amber, i == s.stage ? 0.75f + 0.25f * float(std::cos(s.now / 1.4 * 2 * PIf)) : on));
      ui.textLH(sx, ty + 6 * u, 12 * u, 9.5f * u, UiFont::BodyHeavy, a(white, i == s.stage ? 1.f : 0.45f), STEP[i], UiAlign::Left, 0.10f);
    }
    ty += stepH;
  } else {
    for (int i = 0; i < 5; i++) star(ui, lx + float(i) * (starS + 3 * u), ty, starS, i < s.stars ? a(white, blink ? 0.3f : 1.f) : hex(0xffffff, 0.16f));
    ui.textLH(lx + inner, ty, starS, 19 * u, UiFont::Cond, white, s.t, UiAlign::Right);
    ty += starS + 9 * u;
  }
  ui.textLH(lx, ty, 14 * u, 10.5f * u, UiFont::BodyHeavy, sc, s.state, UiAlign::Left, 0.14f);
  ty += 16 * u;
  for (auto& l : msg) { ui.textLH(lx, ty, lhM, 15 * u, UiFont::BodySemi, white, l); ty += lhM; }
  if (!tip.empty()) { ty += 3 * u; for (auto& l : tip) { ui.textLH(lx, ty, lhT, 12 * u, UiFont::BodyMed, dim, l); ty += lhT; } }
  if (factRows) {
    ty += 9 * u;
    float cx = lx;
    for (auto& f : facts) {
      const float cw = ui.textWidth(f.first, 10 * u, UiFont::BodyHeavy, 0.08f) + 16 * u;
      if (cx > lx && cx + cw > lx + inner) { cx = lx; ty += factH + 5 * u; }
      ui.roundRect(cx, ty, cw, factH, factH / 2, a(f.second, 0.20f));
      ui.textLH(cx + 8 * u, ty, factH, 10 * u, UiFont::BodyHeavy, f.second, f.first, UiAlign::Left, 0.08f);
      cx += cw + 6 * u;
    }
    ty += factH;
  }
  if (esc) {
    ty += 12 * u;
    ui.textLH(lx, ty, 14 * u, 10.5f * u, UiFont::BodyHeavy, dim, "ESCAPE", UiAlign::Left, 0.14f);
    ui.textLH(lx + inner, ty, 14 * u, 13 * u, UiFont::BodyBold, white, s.esc, UiAlign::Right);
    ty += 19 * u;
    ui.roundRect(lx, ty, inner, 6 * u, 3 * u, hex(0xffffff, 0.16f));
    const float fw = inner * float(std::clamp(s.frac, 0.0, 1.0));
    if (fw > 1) ui.roundRect(lx, ty, std::max(fw, 6 * u), 6 * u, 3 * u, a(cool, s.gain ? 0.8f + 0.2f * float(std::cos(s.now / 0.9 * 2 * PIf)) : 0.9f));
    ty += 15 * u;
    const float ch = 12 * u, cw = 24 * u;
    for (int i = 0; i < std::min(s.cars, 6); i++) carIcon(ui, lx + float(i) * (cw + 5 * u), ty + 1 * u, cw, ch, dim);
    ui.textLH(lx + inner, ty, 14 * u, 11 * u, UiFont::BodyBold, s.gain ? cool : hot, s.near, UiAlign::Right, 0.04f);
  }
  // the radio, under the card: the line types in
  if (radio) {
    const float fs = 12.5f * u, lh = fs * 1.36f, k = float(std::clamp((5.2 - s.radioAge) / 0.5, 0.0, 1.0));
    const std::vector<std::string> ls = uiw::wrap(ui, s.radio, fs, UiFont::BodySemi, inner - 20 * u);
    float ry = y + h + 9 * u;
    ui.circle(lx + 4 * u, ry + lh / 2, 3 * u, a(hot, (std::fmod(s.now, 0.6) < 0.3 ? 1.f : 0.25f) * k));
    ui.pushClip(lx + 10 * u, ry - 6 * u, (inner - 4 * u) * float(std::clamp(s.radioAge / 0.35, 0.0, 1.0)), lh * float(ls.size()) + 12 * u);
    for (auto& l : ls) { uiw::inkLH(ui, lx + 16 * u, ry, lh, fs, UiFont::BodySemi, a(white, 0.92f * k), l); ry += lh; }
    ui.popClip();
  }
  ui.popAlpha();
  return y;
}

// The ticket, where the wanted card was: small, so the officer writing it stays in the picture.
void drawTicket(Ui& ui, TicketView& v) {
  const float u = std::max(ui.dpr() * 0.92f, ui.cssU()), W = float(ui.width());
  const vec4 dim = hex(0xffffff, 0.70f), amber = hex(0xffb347), line = hex(0xffffff, 0.13f);
  Ui::Tabular tab(ui);
  const float w = 336 * u, pad = 18 * u, in = w - 2 * pad, fs = 14 * u, lh = fs * 1.36f, bh = 46 * u;
  std::vector<std::vector<std::string>> rows;
  float hr = 0;
  for (const auto& l : v.lines) { rows.push_back(uiw::wrap(ui, l.first, fs, UiFont::BodyMed, in - 84 * u)); hr += lh * float(rows.back().size()) + 6 * u; }
  const std::vector<std::string> note = v.note.empty() ? std::vector<std::string>() : uiw::wrap(ui, v.note, 12 * u, UiFont::BodyMed, in);
  const float h = 16 * u + 14 * u + 6 * u + 28 * u + 11 * u + hr + 5 * u + 30 * u + float(note.size()) * 16.5f * u + 12 * u + 2 * bh + 8 * u + 12 * u + 22 * u + 14 * u;
  const float e = easeOut(v.age / 0.4), x = W - 22 * u - w, y = 22 * u, lx = x + pad;
  ui.pushAlpha(e);
  ui.pushTranslate(34 * u * (1 - e), 0);
  uiw::glass(ui, x, y, w, h, 12 * u, u);
  float ty = y + 16 * u;
  ui.textLH(lx, ty, 14 * u, 10.5f * u, UiFont::BodyHeavy, dim, "POLIZEI \xC2\xB7 LEGACY VILLAGE", UiAlign::Left, 0.14f);
  ui.textLH(lx + in, ty, 14 * u, 12 * u, UiFont::BodySemi, dim, v.when, UiAlign::Right);
  ty += 20 * u;
  ui.textLH(lx, ty, 28 * u, 25 * u, UiFont::CondBold, white, "Your ticket");
  ty += 28 * u;
  ui.rect(lx, ty + 5 * u, in, std::max(1.f, u), line);
  ty += 11 * u;
  for (size_t i = 0; i < rows.size(); i++) {
    ui.textLH(lx + in, ty, lh, fs, UiFont::BodySemi, white, v.lines[i].second, UiAlign::Right);
    for (const std::string& l : rows[i]) { ui.textLH(lx, ty, lh, fs, UiFont::BodyMed, hex(0xffffff, 0.92f), l); ty += lh; }
    ty += 6 * u;
  }
  ui.rect(lx, ty, in, std::max(1.f, u), line);
  ty += 5 * u;
  ui.textLH(lx, ty, 30 * u, 10.5f * u, UiFont::BodyHeavy, dim, "TO PAY", UiAlign::Left, 0.14f);
  ui.textLH(lx + in, ty, 30 * u, 23 * u, UiFont::CondBold, white, v.total, UiAlign::Right);
  ty += 30 * u;
  for (const std::string& l : note) { ui.textLH(lx, ty, 16.5f * u, 12 * u, UiFont::BodyMed, dim, l); ty += 16.5f * u; }
  ty += 12 * u;
  for (int i = 0; i < 2; i++) {
    const bool on = v.focus == i;
    v.btn[i] = vec4(lx, ty, in, bh);
    ui.roundRect(lx, ty, in, bh, 9 * u, hex(0xffffff, on ? 0.17f : 0.06f));
    if (on) { ui.roundRectStroke(lx, ty, in, bh, 9 * u, std::max(1.f, 1.2f * u), hex(0xffffff, 0.42f)); ui.roundRect(lx + 6 * u, ty + 12 * u, 3 * u, bh - 24 * u, 1.5f * u, i ? hex(0xff5a47) : amber); }
    const vec4 c = a(white, on ? 1.f : 0.80f);
    if (i == 0) { ui.textLH(lx + 18 * u, ty, bh, 15.5f * u, UiFont::BodySemi, c, "Pay the fine"); ui.textLH(lx + in - 14 * u, ty, bh, 14 * u, UiFont::BodySemi, c, v.total, UiAlign::Right); }
    else {
      ui.textLH(lx + 18 * u, ty + 5 * u, 20 * u, 15.5f * u, UiFont::BodySemi, c, v.run);
      ui.textLH(lx + 18 * u, ty + 24 * u, 16 * u, 11.5f * u, UiFont::BodyMed, a(white, on ? 0.75f : 0.55f), v.runSub);
    }
    ty += bh + (i ? 12 * u : 8 * u);
  }
  uiw::hints(ui, lx, ty, u * 0.86f, {{{v.selectKey}, "SELECT"}, {{v.laterKey}, "NOT YET"}});
  ui.popTransform();
  ui.popAlpha();
}

// The cell, where the wanted card was (the messages come up in the middle): the time that is left, what for, the way out.
void drawJail(Ui& ui, const JailView& v) {
  const float u = std::max(ui.dpr() * 0.92f, ui.cssU()), W = float(ui.width());
  const vec4 dim = hex(0xffffff, 0.72f), amber = hex(0xffb347);
  Ui::Tabular tab(ui);
  const float w = 330 * u, pad = 18 * u, in = w - 2 * pad, tw = 92 * u;
  const std::vector<std::string> why = uiw::wrap(ui, v.reason, 13 * u, UiFont::BodyMed, in - tw - 44 * u);
  const std::vector<std::string> tip = uiw::wrap(ui, v.tip, 12 * u, UiFont::BodyMed, in);
  const float top = std::max(40 * u, 17 * u + float(why.size()) * 17.5f * u), h = 14 * u + top + 11 * u + 4 * u + 10 * u + float(tip.size()) * 16.5f * u + 13 * u;
  const float e = easeOut(v.age / 0.5), x = W - 22 * u - w + 34 * u * (1 - e), y = 22 * u;
  ui.pushAlpha(e);
  uiw::glass(ui, x, y, w, h, 12 * u, u);
  const float lx = x + pad;
  float ty = y + 14 * u;
  // a barred window
  ui.roundRectStroke(lx, ty + 3 * u, 30 * u, 34 * u, 5 * u, 2 * u, hex(0xffffff, 0.80f));
  for (int i = 1; i < 4; i++) ui.capsule(vec2(lx + 7.5f * u * float(i), ty + 4 * u), vec2(lx + 7.5f * u * float(i), ty + 36 * u), 1.1f * u, hex(0xffffff, 0.80f));
  ui.textLH(lx + 44 * u, ty + 1 * u, 14 * u, 10.5f * u, UiFont::BodyHeavy, amber, "IN CUSTODY", UiAlign::Left, 0.14f);
  float ry = ty + 17 * u;
  for (const std::string& l : why) { ui.textLH(lx + 44 * u, ry, 17.5f * u, 13 * u, UiFont::BodyMed, hex(0xffffff, 0.92f), l); ry += 17.5f * u; }
  ui.textLH(lx + in, ty, 40 * u, 36 * u, UiFont::Cond, white, v.left, UiAlign::Right);
  ty += top + 11 * u;
  ui.roundRect(lx, ty, in, 4 * u, 2 * u, hex(0xffffff, 0.16f));
  const float fw = in * float(std::clamp(v.frac, 0.0, 1.0));
  if (fw > 1) ui.roundRect(lx, ty, std::max(fw, 4 * u), 4 * u, 2 * u, a(amber, 0.9f));
  ty += 14 * u;
  for (const std::string& l : tip) { ui.textLH(lx, ty, 16.5f * u, 12 * u, UiFont::BodyMed, dim, l); ty += 16.5f * u; }
  ui.popAlpha();
}

void drawSaid(Ui& ui, const std::string& who, const std::string& text, double age, double dur) {
  if (age < 0 || age >= dur || text.empty()) return;
  const float u = std::max(ui.dpr() * 0.92f, ui.cssU()), W = float(ui.width()), H = float(ui.height());
  const float k = std::min(easeOut(age / 0.22), float(std::clamp((dur - age) / 0.3, 0.0, 1.0)));
  const float fs = 16 * u, lh = fs * 1.36f;
  const std::vector<std::string> ls = uiw::wrap(ui, text, fs, UiFont::BodySemi, std::min(W * 0.6f, 560 * u));
  float tw = ui.textWidth(who, 10.5f * u, UiFont::BodyHeavy, 0.14f);
  for (const std::string& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::BodySemi));
  const float w = tw + 36 * u, h = 10 * u + 14 * u + 2 * u + lh * float(ls.size()) + 10 * u, x = (W - w) / 2, y = H * 0.76f - h + 8 * u * (1 - k);
  ui.pushAlpha(k);
  uiw::glass(ui, x, y, w, h, 10 * u, u, 0.86f);
  ui.textLH(W / 2, y + 10 * u, 14 * u, 10.5f * u, UiFont::BodyHeavy, hex(0x8fb6ff), who, UiAlign::Center, 0.14f);
  float ty = y + 26 * u;
  for (const std::string& l : ls) { ui.textLH(W / 2, ty, lh, fs, UiFont::BodySemi, white, l, UiAlign::Center); ty += lh; }
  ui.popAlpha();
}

void drawSpeedNotice(Ui& ui, int kmh, int limit, bool ok, double age, double left) {
  const float u = std::max(ui.dpr() * 0.92f, ui.cssU()), W = float(ui.width());
  const float k = std::min(easeOut(age / 0.3), float(std::clamp(left / 0.35, 0.0, 1.0)));
  if (k < 0.01f) return;
  Ui::Tabular tab(ui);
  const vec4 c = ok ? hex(0x5fd39a) : hex(0xffb347);
  const std::string t = ok ? "Good, that is slow enough" : "A patrol car is watching: slow down";
  const std::string s = std::to_string(kmh) + " in a " + std::to_string(limit) + " zone";
  const float R = 17 * u, w = 2 * R + 34 * u + std::max(ui.textWidth(t, 14 * u, UiFont::BodySemi), ui.textWidth(s, 12 * u, UiFont::BodyMed)) + 8 * u, h = 50 * u, x = (W - w) / 2, y = 134 * u - 12 * u * (1 - k);   // (under the compass and the messages)
  ui.pushAlpha(k);
  uiw::glass(ui, x, y, w, h, h / 2, u);
  // the limit's sign
  const float cx = x + 9 * u + R, cy = y + h / 2;
  ui.circle(cx, cy, R, hex(0xd8262c)); ui.circle(cx, cy, R * 0.78f, hex(0xf6f6f4));
  ui.textLH(cx, cy - R, 2 * R, 15 * u, UiFont::CondBold, hex(0x16181c), std::to_string(limit), UiAlign::Center);
  ui.textLH(cx + R + 12 * u, y + 7 * u, 19 * u, 14 * u, UiFont::BodySemi, white, t);
  ui.textLH(cx + R + 12 * u, y + 26 * u, 16 * u, 12 * u, UiFont::BodyMed, c, s);
  ui.popAlpha();
}

void drawPoliceSlam(Ui& ui, const std::string& text, const std::string& sub, double age, double k) {
  const double dur = 1.1 + 0.5 * k, t = age / dur;
  if (t < 0 || t >= 1) return;
  const float d = ui.dpr(), W = float(ui.width()), H = float(ui.height()), vw = W / 100;
  // the red flash round the edges: radial white .35 -> clear at 35% -> red .25 at 60% -> dark red .75 at the corners
  if (k > 0.05) {
    double fd = 0.38 + 0.52 * k;
    float fa = age < fd ? float(std::min(1.0, 0.35 + 0.65 * k) * (1 - easeOut(age / fd))) : 0.f;
    if (fa > 0.004f) ui.gradientGrid(0, 0, W, H, 20, 14, [&](float fx, float fy) {
      float r = std::min(1.f, std::hypot((fx - 0.5f) * 2, (fy - 0.5f) * 2) / 1.414f);
      if (r < 0.35f) return vec4(1, 1, 1, 0.35f * (1 - r / 0.35f) * fa);
      if (r < 0.6f) return vec4(0.78f, 0.08f, 0.08f, 0.25f * (r - 0.35f) / 0.25f * fa);
      float q = (r - 0.6f) / 0.4f;
      return vec4(0.78f - 0.15f * q, 0.08f * (1 - q), 0.08f * (1 - q), (0.25f + 0.5f * q) * fa);
    });
  }
  float al, sc, rot;
  if (t < 0.12) { float q = float(t / 0.12); al = q; sc = 1.35f - 0.37f * q; rot = 0; }
  else if (t < 0.2) { float q = float((t - 0.12) / 0.08); al = 1; sc = 0.98f + 0.02f * q; rot = 0; }
  else if (t < 0.8) { float q = float((t - 0.2) / 0.6); al = 1; sc = 1 + 0.04f * q; rot = 0; }
  else { float q = float((t - 0.8) / 0.2); al = 1 - q; sc = 1.04f + 0.06f * q; rot = 0; }
  const float fs = std::clamp(5.4f * vw, 34 * d, 84 * d), sfs = std::clamp(1.2f * vw, 12 * d, 17 * d), cx = W / 2, top = H * 0.23f;
  ui.pushAlpha(al);
  ui.pushScale(cx, top + fs * 0.6f, sc, sc);
  ui.pushRotate(cx, top + fs * 0.6f, rot * PIf / 180);
  float yt = top + (fs * 0.9f - ui.lineHeight(fs, UiFont::CondHeavy)) / 2;
  size_t nStars = 0;
  { std::vector<uint32_t> cps = utf8Decode(text); for (uint32_t cp : cps) nStars += cp == 0x2605; if (nStars != cps.size()) nStars = 0; }
  if (nStars) {
    // (the wanted level: the fonts have no star, so they are drawn: red in a white rim)
    const float s = fs * 0.78f, gap = fs * 0.06f, total = float(nStars) * s + float(nStars - 1) * gap;
    for (size_t i = 0; i < nStars; i++) {
      float sx = cx - total / 2 + float(i) * (s + gap), sy = top + (fs * 0.9f - s) / 2;
      ui.circle(sx + s / 2, sy + s / 2, s * 0.62f, hex(0x020814, 0.28f));
      star(ui, sx, sy, s, white);
    }
  } else {
    ui.textShadow(cx, yt, fs, UiFont::CondBold, text, UiAlign::Center, 0.08f, 0, 3 * d, 20 * d, hex(0x000a20, 0.7f));
    ui.text(cx, yt, fs, UiFont::CondBold, white, text, UiAlign::Center, 0.08f);
  }
  if (!sub.empty()) {
    float sy = top + fs * 0.9f + sfs * 0.35f;
    ui.textShadow(cx, sy, sfs, UiFont::BodyHeavy, sub, UiAlign::Center, 0.22f, 0, 2 * d, 8 * d, hex(0x000a28, 0.7f));
    ui.text(cx, sy, sfs, UiFont::BodyHeavy, white, sub, UiAlign::Center, 0.22f);
  }
  ui.popTransform();
  ui.popTransform();
  ui.popAlpha();
}

// The arrest, as a film would show it: the picture darkens between two black bars, blue and red light passes over the
// edges, the word fades in with its letters drawing together, a line under it says why.
void drawBusted(Ui& ui, const std::string& word, const std::string& sub, double age) {
  if (age < 0 || age > 3.55) return;
  const float d = ui.dpr(), W = float(ui.width()), H = float(ui.height()), vmin = std::min(W, H) / 100;
  const float in = easeOut(age / 0.5), out = float(std::clamp((3.5 - age) / 0.6, 0.0, 1.0));
  ui.pushAlpha(std::min(float(std::clamp(age / 0.2, 0.0, 1.0)), out));
  ui.rect(0, 0, W, H, hex(0x040a16, 0.46f * in));
  auto side = [&](bool left, const vec4& c, double ph) {
    const float k = std::pow(std::max(0.f, float(std::sin((age + ph) * 2 * PIf / 0.9))), 1.5f) * 0.55f;
    if (k > 0.01f) ui.gradientGrid(left ? 0 : W * 0.55f, 0, W * 0.45f, H, 12, 8, [&](float fx, float fy) {
      const float r = std::hypot(left ? fx : 1 - fx, (fy - 0.5f) * 0.9f);
      return a(c, k * std::pow(std::max(0.f, 1 - r), 1.8f));
    });
  };
  side(true, hex(0x2f6bff), 0);
  side(false, hex(0xff2a2a), 0.45);
  const float bar = H * 0.105f * in;
  ui.rect(0, 0, W, bar, hex(0x000000, 0.96f));
  ui.rect(0, H - bar, W, bar, hex(0x000000, 0.96f));
  const std::string up = uiw::upper(word);
  const float t = easeOut((age - 0.12) / 0.9), fs = std::clamp(12.5f * vmin, 46 * d, 170 * d), tr = 0.30f - 0.18f * t, cy = H * 0.5f - 2.5f * vmin;
  ui.pushAlpha(float(std::clamp((age - 0.12) / 0.45, 0.0, 1.0)));
  uiw::inkLH(ui, W / 2 + fs * tr / 2, cy - fs * 0.55f, fs * 1.1f, fs, UiFont::CondBold, white, up, UiAlign::Center, tr);
  ui.popAlpha();
  const float k2 = easeOut((age - 0.55) / 0.5), lw = 16 * vmin * k2;
  ui.rect(W / 2 - lw / 2, cy + fs * 0.60f, lw, std::max(1.f, 1.6f * d), hex(0xff5a47, k2));
  const float sfs = std::clamp(2.5f * vmin, 14 * d, 28 * d);
  float ly = cy + fs * 0.60f + 2 * vmin;
  for (const std::string& l : uiw::wrap(ui, sub, sfs, UiFont::BodySemi, std::min(W * 0.8f, 900 * d))) { uiw::inkLH(ui, W / 2, ly, sfs * 1.35f, sfs, UiFont::BodySemi, a(white, 0.92f * k2), l, UiAlign::Center); ly += sfs * 1.35f; }
  ui.popAlpha();
}

} // namespace sl
