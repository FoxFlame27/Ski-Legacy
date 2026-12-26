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
/// a star not earned: its outline
void starRim(Ui& ui, float x, float y, float s, const vec4& c) {
  std::vector<vec2> p;
  for (int i = 0; i < 10; i++) {   // (drawn a little inside, so that both kinds are one size)
    const float t = float(i) * 0.62831853f, r = s * (i % 2 ? 0.2f : 0.42f);
    p.push_back(vec2(x + s * 0.5f + std::sin(t) * r, y + s * 0.52f - std::cos(t) * r));
  }
  ui.strokePath(p, std::max(1.f, s * 0.07f), c, true);
}
/// the little patrol car of POLICE_CAR_ICON (viewBox 26 x 13) on a bar of colour `ground`
void carIcon(Ui& ui, float x, float y, float w, float h, const vec4& c, const vec4& ground) {
  const float kx = w / 26, ky = h / 13;
  auto P = [&](float px, float py) { return vec2(x + px * kx, y + py * ky); };
  ui.polyAA({P(2, 9.9f), P(2, 6.6f), P(7, 4.8f), P(21, 4.9f), P(24.7f, 6.2f), P(24.7f, 9.9f)}, c);   // the body
  ui.polyAA({P(7, 4.8f), P(10, 1.5f), P(17.2f, 1.1f), P(20.9f, 4.9f)}, c);                              // the cabin
  ui.polyAA({P(9.6f, 4.9f), P(11.8f, 2.4f), P(14.2f, 2.4f), P(14.2f, 4.9f)}, ground);                   // the windows
  ui.polyAA({P(15.6f, 2.4f), P(17.7f, 2.4f), P(19.8f, 4.9f), P(15.6f, 4.9f)}, ground);
  for (float wx : {7.f, 19.2f}) { vec2 q = P(wx, 10.4f); ui.circle(q.x, q.y, 2.6f * kx, ground); ui.circle(q.x, q.y, 1.8f * kx, c); }
  ui.rect(x + 12.2f * kx, y - 0.4f * ky, 3 * kx, 1.5f * ky, uiw::live::blue);                              // the light bar
}
/// "SEEN \xC2\xB7 35 M" as a sentence
std::string say(const std::string& t) { return t.empty() ? t : t.substr(0, 1) + uiw::lower(t.substr(1)); }
/// a stack of bars flush with the picture's right edge, one leaning side down all of them
struct Stack {
  Ui& ui;
  float right, w, end;   // the edge, the width at the lower end, the y of that end
  float left(float yb) const { return right - w + uiw::LEAN * (end - yb); }
  void bar(float y, float h, const vec4& c) const { uiw::slab(ui, left(y + h), y, right - left(y + h), h, c, true, false); }
  /// the coloured edge down all of them, one piece from top to bottom
  void stripe(float y, const vec4& c) const { uiw::slab(ui, right - w, y, STRIPE * uiw::liveU(ui), end - y, c); }
  static constexpr float STRIPE = 11;
  /// where a bar's lettering starts: clear of its leaning side
  float text(float y, float pad) const { return left(y) + STRIPE * uiw::liveU(ui) + pad; }
};
} // namespace

// The chase, top right: the stars and how near they are, one line that says what to do in the colour of how it stands,
// how long to stay out of their sight. Its leaning edge turns blue and red like the lights on the cars.
float drawPoliceHud(Ui& ui, const PoliceHudState& s) {
  using namespace uiw;
  const float u = liveU(ui), W = float(ui.width());
  Ui::Tabular tab(ui);
  const float w = 396 * u, pad = 12 * u, rx = W - 24 * u, y = 24 * u;
  const bool calm = s.stage >= 0, esc = !s.esc.empty(), lost = s.stateCls == "lost";
  const vec4 sc = s.stateCls == "hot" || s.hot ? live::red : lost ? live::green : live::yellow, si = sc.x + sc.y > 1.5f ? live::ink : live::white;
  const float ms = 22 * u, mh = 26 * u, ts = 18 * u, tlh = 22 * u, headH = 40 * u, stepH = calm ? 25 * u : 0, room = w - pad - Stack::STRIPE * u - 24 * u - LEAN * 130 * u;
  const std::vector<std::string> msg = wrap(ui, s.msg, ms, UiFont::CondBold, room);
  std::vector<std::string> tip = wrap(ui, s.tip, ts, UiFont::Cond, room);
  if (tip.size() > 3) tip.resize(3);
  // what else is out for you, in one line of its own (two when it is a lot)
  std::vector<std::string> facts;
  auto add = [&](const std::string& t) {
    if (t.empty()) return;
    const std::string both = facts.empty() ? t : facts.back() + " \xC2\xB7 " + t;
    if (!facts.empty() && ui.textWidth(both, ts, UiFont::CondBold) <= room) facts.back() = both; else facts.push_back(t);
  };
  if (s.air) add(s.heliCls == "lost" ? "Helicopter lost you" : s.heliCls == "come" ? "Helicopter on its way" : "Helicopter sees you");
  { std::string rb = say(s.rb); if (const size_t k = rb.find(" \xC2\xB7 "); k != std::string::npos) rb.replace(k, 4, " in "); add(rb); }   // ("Roadblock in 120 m")
  add(say(s.tyres));
  const float factH = facts.empty() ? 0 : 8 * u + tlh * float(facts.size());
  const float msgH = 10 * u + mh * float(msg.size()), tipH = tip.empty() ? 0 : 10 * u + tlh * float(tip.size()), escH = esc ? 48 * u : 0;
  const float e = easeOut(s.shownFor / 0.25);
  ui.pushTranslate((w + 40 * u) * (1 - e), 0);
  const Stack S{ui, W, w, y + headH + stepH + msgH + tipH + escH + factH};
  float ty = y;
  // the head: the stars and how near they are (before a chase: the car, how far off it is)
  S.bar(ty, headH, live::ink);
  // (hidden, the head says how far off they are; that they lost you stands under it)
  std::string near = say(s.near);
  if (const size_t k = near.find(" \xC2\xB7 "); s.search && k != std::string::npos) near = near.substr(k + 4) + " away";
  const float hx = S.text(ty, pad);
  if (calm) {
    carIcon(ui, hx, ty + headH / 2 - 10 * u, 38 * u, 19 * u, white, live::ink);
    ui.textLH(hx + 48 * u, ty, headH, 27 * u, UiFont::CondHeavy, white, "Polizei");
    ui.textLH(rx, ty, headH, 22 * u, UiFont::CondBold, live::onInk, say(s.near), UiAlign::Right);
  } else {
    const float st = 24 * u;
    const bool blink = s.search && std::fmod(s.now, 0.9) > 0.45;
    for (int i = 0; i < 5; i++) {
      const float sx = hx + float(i) * (st + 3 * u), sy = ty + (headH - st) / 2;
      if (i < s.stars && !blink) star(ui, sx, sy, st, white); else starRim(ui, sx, sy, st, live::onInk);
    }
    ui.textLH(rx, ty, headH, 21 * u, UiFont::CondBold, s.gain ? hex(0x4fd08a) : white, near, UiAlign::Right);
  }
  ty += headH;
  if (calm) {   // how far it has come: three blocks, the one it stands at lit
    static const char* STEP[3] = {"Noticed", "Stop", "Ticket"};
    S.bar(ty, stepH, live::ink2);
    const float x0 = S.left(ty + stepH) + Stack::STRIPE * u, bw = (W - x0) / 3;
    for (int i = 2; i >= 0; i--) if (i <= s.stage) slab(ui, x0 + (i ? bw * float(i) - 1 : 0), ty, bw + (i ? 1 : 0), stepH, i == s.stage ? live::yellow : live::onWhite, i == 0, i < 2);
    for (int i = 0; i < 3; i++) ui.textLH(x0 + bw * (float(i) + 0.5f) + LEAN * stepH / 2, ty, stepH, 18 * u, UiFont::CondBold, i == s.stage ? live::ink : i < s.stage ? live::white : live::onInk, STEP[i], UiAlign::Center);
    ty += stepH;
  }
  S.bar(ty, msgH, calm && !s.hot && !lost ? live::white : sc);
  float ly = ty + 5 * u;
  const bool onWhite = calm && !s.hot && !lost;
  for (const auto& l : msg) { keyedLH(ui, S.text(ty, pad), ly, mh, ms, UiFont::CondBold, onWhite ? live::ink : si, l, onWhite || si.x < 0.5f); ly += mh; }
  ty += msgH;
  if (!tip.empty()) {
    S.bar(ty, tipH, live::ink);
    ly = ty + 5 * u;
    for (const auto& l : tip) { ui.textLH(S.text(ty, pad), ly, tlh, ts, UiFont::Cond, white, l); ly += tlh; }
    ty += tipH;
  }
  if (esc) {   // out of their sight for so long and you are away
    S.bar(ty, escH, live::ink2);
    const float x0 = S.text(ty, pad);
    const float nw = ui.textLH(x0, ty + 3 * u, 23 * u, 19 * u, UiFont::Cond, white, s.gain ? "Stay hidden for" : "Hide for");
    const int fit = int((rx - ui.textWidth(s.esc, 22 * u, UiFont::CondItalic) - 8 * u - x0 - nw - 12 * u) / (29 * u));   // (as many of their cars as there is room for)
    for (int i = 0; i < std::min(s.cars, fit); i++) carIcon(ui, x0 + nw + 12 * u + float(i) * 29 * u, ty + 9 * u, 25 * u, 12.5f * u, live::onInk, live::ink2);
    ui.textLH(rx, ty + 3 * u, 23 * u, 22 * u, UiFont::CondItalic, white, s.esc, UiAlign::Right);
    scale(ui, x0, ty + 28 * u, rx - x0 - LEAN * 12 * u, 12 * u, 40, 10, float(std::clamp(s.frac, 0.0, 1.0)), hex(0x4fd08a), hex(0x59616d));
    ty += escH;
  }
  if (!facts.empty()) {
    S.bar(ty, factH, live::ink);
    ly = ty + 4 * u;
    for (const auto& l : facts) { ui.textLH(S.text(ty, pad), ly, tlh, ts, UiFont::CondBold, live::yellow, l); ly += tlh; }
    ty += factH;
  }
  S.stripe(y, calm || s.search || std::fmod(s.now, 0.9) < 0.45 ? live::blue : live::red);
  // their radio: the line types in on white, its name sitting on it as over everything that is said
  if (!s.radio.empty()) {
    const float fs = 18 * u, lh = 22 * u, k = float(std::clamp((5.2 - s.radioAge) / 0.2, 0.0, 1.0));
    const std::vector<std::string> ls = wrap(ui, s.radio, fs, UiFont::Cond, w - 60 * u);
    float tw = 0;
    for (const auto& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::Cond));
    const float nh = 25 * u, ns = 18 * u, tagW = ui.textWidth("Police radio", ns, UiFont::CondBold) + 26 * u;
    const float h = 8 * u + lh * float(ls.size()), bw = std::max(tw + 24 * u + 16 * u + LEAN * h, tagW + LEAN * (h + nh) + 12 * u), run = easeOut(s.radioAge / 0.25) * k;
    ty += 10 * u;
    ui.pushTranslate((bw + LEAN * h + 16 * u) * (1 - run), 0);
    slab(ui, W - bw + LEAN * h, ty, tagW, nh, live::blue);
    ui.textLH(W - bw + LEAN * (h + nh / 2) + tagW / 2, ty, nh, ns, UiFont::CondBold, white, "Police radio", UiAlign::Center);
    ty += nh;
    slab(ui, W - bw, ty, bw, h, live::white, true, false);
    float ry = ty + 4 * u;
    size_t left = size_t(s.radioAge * 60);
    for (const auto& l : ls) {
      size_t n = std::min(left, l.size());
      while (n < l.size() && (static_cast<unsigned char>(l[n]) & 0xC0) == 0x80) n++;
      ui.textLH(W - 24 * u - tw, ry, lh, fs, UiFont::Cond, live::ink, l.substr(0, n));
      left -= std::min(left, l.size());
      ry += lh;
    }
    ui.popTransform();
  }
  ui.popTransform();
  return y;
}

// The ticket: the officer's form, at the picture's right edge so that he stays in it; what is to pay is torn off below.
void drawTicket(Ui& ui, TicketView& v) {
  using namespace uiw;
  const float u = liveU(ui), W = float(ui.width());
  Ui::Tabular tab(ui);
  const float w = 372 * u, in = w - 44 * u, fs = 20 * u, lh = 24 * u, bh = 52 * u, head = 58 * u;
  std::vector<std::vector<std::string>> rows;
  float hr = 0;
  for (const auto& l : v.lines) { rows.push_back(wrap(ui, l.first, fs, UiFont::Cond, in - 80 * u)); hr += lh * float(rows.back().size()) + 8 * u; }
  const std::vector<std::string> note = v.note.empty() ? std::vector<std::string>() : wrap(ui, v.note, 18 * u, UiFont::Cond, in);
  const float foot = 40 * u, h = head + 12 * u + hr + 50 * u + float(note.size()) * 22 * u + (note.empty() ? 0 : 6 * u) + 14 * u + 2 * bh + foot;
  const float x = W - w, y = 24 * u, lx = x + 22 * u, rx = W - 22 * u;
  ui.pushTranslate((w + 20 * u) * (1 - easeOut(v.age / 0.25)), 0);
  ui.rect(x, y, w, h, live::white);
  ui.rect(x, y, w, head, live::blue);
  ui.textLH(lx, y, head, 38 * u, UiFont::CondHeavy, white, "Polizei");
  ui.textLH(rx, y + 9 * u, 20 * u, 18 * u, UiFont::Cond, white, "Legacy Village", UiAlign::Right);
  ui.textLH(rx, y + 29 * u, 20 * u, 18 * u, UiFont::CondBold, white, v.when, UiAlign::Right);
  float ty = y + head + 12 * u;
  const float line = std::max(1.f, std::round(u));
  for (size_t i = 0; i < rows.size(); i++) {   // (a form's ruled lines)
    ui.textLH(rx, ty, lh, fs, UiFont::CondBold, live::ink, v.lines[i].second, UiAlign::Right);
    for (const std::string& l : rows[i]) { ui.textLH(lx, ty, lh, fs, UiFont::Cond, live::ink, l); ty += lh; }
    ty += 4 * u;
    ui.rect(lx, ty, in, line, live::snow);
    ty += 4 * u;
  }
  ui.textLH(lx, ty, 50 * u, 24 * u, UiFont::CondBold, live::ink, "To pay");
  ui.textLH(rx, ty, 50 * u, 38 * u, UiFont::CondHeavy, live::red, v.total, UiAlign::Right);
  ty += 50 * u;
  for (const std::string& l : note) { ui.textLH(lx, ty, 22 * u, 18 * u, UiFont::Cond, live::onWhite, l); ty += 22 * u; }
  if (!note.empty()) ty += 6 * u;
  for (float px = x; px < W; px += 12 * u) ui.rect(px, ty + 6 * u, 7 * u, line, live::onWhite);
  ty += 14 * u;
  const bool on1 = v.focus == 1;   // (the second answer dark: the foot under it a tone lighter)
  for (int i = 0; i < 2; i++) {
    const bool on = v.focus == i;
    v.btn[i] = vec4(x, ty, w, bh);
    ui.rect(x, ty, w, bh, on ? live::ink : live::snow);
    if (on) slab(ui, x, ty, 9 * u, bh, live::red, false, true);
    const vec4 c = on ? live::white : live::ink;
    if (i == 0) { ui.textLH(lx, ty, bh, 26 * u, UiFont::CondBold, c, "Pay the fine"); ui.textLH(rx, ty, bh, 26 * u, UiFont::CondBold, c, v.total, UiAlign::Right); }
    else {
      ui.textLH(lx, ty + 4 * u, 25 * u, 24 * u, UiFont::CondBold, c, v.run);
      ui.textLH(lx, ty + 28 * u, 18 * u, 16.5f * u, UiFont::Cond, on ? live::onInk : live::onWhite, v.runSub);
    }
    ty += bh;
  }
  ui.rect(x, ty, w, foot, on1 ? live::ink2 : live::ink);
  float kx = lx;
  const float kh = 23 * u, ks = 18 * u;
  for (const auto& kk : {std::make_pair(v.selectKey, "Select"), std::make_pair(v.laterKey, "Not yet")}) {
    kx += key(ui, kx, ty + (foot - kh) / 2, kh, kk.first) + 7 * u;
    kx += ui.textLH(kx, ty, foot, ks, UiFont::Cond, white, kk.second) + 20 * u;
  }
  ui.popTransform();
}

// The cell: the time that is left, over what for and the way out.
void drawJail(Ui& ui, const JailView& v) {
  using namespace uiw;
  const float u = liveU(ui), W = float(ui.width());
  Ui::Tabular tab(ui);
  const float w = 372 * u, rx = W - 24 * u, y = 24 * u, headH = 72 * u, fs = 19 * u, lh = 23 * u, room = w - 24 * u - (Stack::STRIPE + 12) * u - LEAN * 100 * u;
  const std::vector<std::string> why = wrap(ui, v.reason, 21 * u, UiFont::CondBold, room), tip = wrap(ui, v.tip, fs, UiFont::Cond, room);
  const float textH = 10 * u + 25 * u * float(why.size()) + lh * float(tip.size()) + 12 * u;
  const Stack S{ui, W, w, y + headH + textH};
  ui.pushTranslate((w + 40 * u) * (1 - easeOut(v.age / 0.25)), 0);
  S.bar(y, headH, live::ink);
  const float hx = S.text(y, 12 * u);
  ui.textLH(hx, y + 4 * u, 46 * u, 27 * u, UiFont::CondHeavy, white, "In custody");
  ui.textLH(rx, y + 4 * u, 46 * u, 46 * u, UiFont::CondHeavy, white, v.left, UiAlign::Right);
  scale(ui, hx - LEAN * 40 * u, y + headH - 19 * u, rx - hx + LEAN * 28 * u, 12 * u, 40, 10, float(std::clamp(v.frac, 0.0, 1.0)), live::yellow, hex(0x4b535f));
  float ty = y + headH;
  S.bar(ty, textH, live::white);
  const float lx = S.text(ty, 12 * u);
  ty += 10 * u;
  for (const std::string& l : why) { ui.textLH(lx, ty, 25 * u, 21 * u, UiFont::CondBold, live::ink, l); ty += 25 * u; }
  for (const std::string& l : tip) { keyedLH(ui, lx, ty, lh, fs, UiFont::Cond, live::ink, l, true); ty += lh; }
  S.stripe(y, live::yellow);
  ui.popTransform();
}

// What somebody says: a subtitle, the speaker's name on blue at its head.
void drawSaid(Ui& ui, const std::string& who, const std::string& text, double age, double dur) {
  using namespace uiw;
  if (age < 0 || age >= dur || text.empty()) return;
  const float u = liveU(ui), W = float(ui.width()), H = float(ui.height());
  const float k = std::min(easeOut(age / 0.18), float(std::clamp((dur - age) / 0.18, 0.0, 1.0)));
  const float fs = 23 * u, lh = 28 * u, nh = 26 * u, ns = 18 * u;
  const std::vector<std::string> ls = wrap(ui, text, fs, UiFont::Cond, std::min(W * 0.55f, 600 * u));
  const std::string name = say(who);
  float tw = 0;
  for (const std::string& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::Cond));
  const float h = 14 * u + lh * float(ls.size()), nw = ui.textWidth(name, ns, UiFont::CondBold) + 26 * u, w = std::max(tw + 40 * u + LEAN * h, nw + 40 * u), x = (W - w - LEAN * h) / 2, y = H - 46 * u - footTaken() - h;   // (on the foot line, or just over the prompt)
  ui.pushAlpha(k);
  slab(ui, x, y, w, h, live::ink);
  slab(ui, x + LEAN * h, y - nh, nw, nh, live::blue);
  ui.textLH(x + LEAN * h + (nw + LEAN * nh) / 2, y - nh, nh, ns, UiFont::CondBold, white, name, UiAlign::Center);
  float ty = y + 7 * u;
  for (const std::string& l : ls) { ui.textLH(x + LEAN * h + 18 * u, ty, lh, fs, UiFont::Cond, white, l); ty += lh; }
  ui.popAlpha();
}

void drawSpeedNotice(Ui& ui, int kmh, int limit, bool ok, double age, double left) {
  using namespace uiw;
  const float u = liveU(ui), W = float(ui.width());
  const float k = std::min(easeOut(age / 0.18), float(std::clamp(left / 0.18, 0.0, 1.0)));
  if (k < 0.01f) return;
  Ui::Tabular tab(ui);
  const std::string t = ok ? "Good, that is slow enough" : "A patrol car is watching, slow down", s = std::to_string(kmh) + " in a " + std::to_string(limit) + " zone";
  const float R = 21 * u, h = 44 * u, fs = 23 * u, tw = ui.textWidth(t, fs, UiFont::CondBold), s2 = 20 * u, sw = ui.textWidth(s, s2, UiFont::CondBold);
  const float w1 = R * 2 + 16 * u + tw + 22 * u, w2 = LEAN * h + sw + 26 * u, x = (W - w1 - w2 - LEAN * h) / 2, y = 134 * u, cx = x + LEAN * h / 2 + R + 6 * u, cy = y + h / 2;   // (under the sign and the messages)
  ui.pushAlpha(k);
  strap(ui, x, y, h, {{w1, live::ink}, {w2, ok ? live::green : live::yellow}}, true, true);
  ui.circle(cx, cy, R, white);
  ui.ring(cx, cy, R, R * 0.24f, live::red);
  ui.textLH(cx, cy - R, 2 * R, R * (limit > 99 ? 0.92f : 1.12f), UiFont::CondBold, live::ink, std::to_string(limit), UiAlign::Center);
  ui.textLH(cx + R + 12 * u, y, h, fs, UiFont::CondBold, white, t);
  ui.textLH(x + w1 + LEAN * h / 2 + 13 * u, y, h, s2, UiFont::CondBold, ok ? white : live::ink, s);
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
      const float rim = s * 0.16f;
      star(ui, sx - rim / 2, sy - rim / 2, s + rim, uiw::live::ink);
      star(ui, sx, sy, s, white);
    }
  } else {
    uiw::edgeText(ui, cx, yt + ui.lineHeight(fs, UiFont::CondHeavy) / 2, fs, UiFont::CondHeavy, white, text, UiAlign::Center);
  }
  if (!sub.empty()) {
    const std::string what = say(sub);
    const float bh = sfs * 1.7f, bw = ui.textWidth(what, sfs * 1.25f, UiFont::CondBold) + bh, by = top + fs * 0.98f;
    uiw::slab(ui, cx - bw / 2 - uiw::LEAN * bh / 2, by, bw, bh, uiw::live::red);
    ui.textLH(cx, by, bh, sfs * 1.25f, UiFont::CondBold, white, what, UiAlign::Center);
  }
  ui.popTransform();
  ui.popTransform();
  ui.popAlpha();
}

// The arrest: the picture darkens, a broad bar runs across it with the word, a blue and a red block taking turns at its
// ends; what for on white under it.
void drawBusted(Ui& ui, const std::string& word, const std::string& sub, double age) {
  using namespace uiw;
  if (age < 0 || age > 3.55) return;
  const float u = liveU(ui), W = float(ui.width()), H = float(ui.height());
  const float in = easeOut(age / 0.25), out = 1 - easeOut((age - 3.3) / 0.22), k = in * out;
  ui.rect(0, 0, W, H, hex(0x05070a, 0.5f * k));
  const std::string t = say(word);
  const float h = 128 * u, y = std::round(H * 0.5f - h * 0.62f), fs = 104 * u, lean = LEAN * h, end = 96 * u;
  ui.pushTranslate((age < 1 ? -1.f : 1.f) * (W + lean) * (1 - k), 0);
  ui.rect(-W, y, 3 * W, h, live::ink);
  const bool on = std::fmod(age, 0.7) < 0.35;
  slab(ui, -lean, y, end, h, on ? live::blue : live::ink2);
  slab(ui, end - lean + 10 * u, y, 26 * u, h, on ? live::blue : live::ink2);
  slab(ui, W - end, y, end + lean, h, on ? live::ink2 : live::red);
  slab(ui, W - end - 36 * u, y, 26 * u, h, on ? live::ink2 : live::red);
  ui.textLH(W / 2, y, h, fs, UiFont::CondHeavy, white, t, UiAlign::Center);
  ui.popTransform();
  const float k2 = easeOut((age - 0.2) / 0.22) * out;
  if (k2 > 0.01f) {
    const float s2 = 26 * u, lh = 32 * u;
    const std::vector<std::string> ls = wrap(ui, sub, s2, UiFont::CondBold, W * 0.7f);
    float tw = 0;
    for (const auto& l : ls) tw = std::max(tw, ui.textWidth(l, s2, UiFont::CondBold));
    const float bh = 12 * u + lh * float(ls.size()), bw = (tw + 48 * u) * k2, bx = W / 2 - bw / 2 - LEAN * bh / 2;
    slab(ui, bx, y + h, bw, bh, live::white);
    ui.pushClip(bx + LEAN * bh, y + h, std::max(0.f, bw - LEAN * bh), bh);
    float ly = y + h + 6 * u;
    for (const auto& l : ls) { ui.textLH(W / 2, ly, lh, s2, UiFont::CondBold, live::ink, l, UiAlign::Center); ly += lh; }
    ui.popClip();
  }
}

} // namespace sl
