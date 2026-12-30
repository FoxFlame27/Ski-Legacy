// What this computer's graphics chip can draw, told roughly from its name: only for the first guesses (which preset a
// new player starts with, how large the 3D is drawn in the first seconds). What it really does is found out while you
// play (engine/dynres.h).
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace sl {
enum class GpuClass { Small, Modest, Good, Strong };   // (older chips inside the processor / a MacBook Air, small cards / mid-range / large cards)

inline GpuClass gpuClass(const std::string& renderer) {
  std::string n; n.reserve(renderer.size());
  for (char c : renderer) n += char(std::tolower(static_cast<unsigned char>(c)));
  auto has = [&](const char* k) { return n.find(k) != std::string::npos; };
  // the number behind a word: "rtx 3060" -> 3060
  auto num = [&](const char* k) {
    size_t i = n.find(k);
    if (i == std::string::npos) return -1;
    i += std::string(k).size();
    while (i < n.size() && !std::isdigit(static_cast<unsigned char>(n[i]))) { if (n[i] != ' ' && n[i] != '-') return -1; i++; }
    return i < n.size() ? std::atoi(n.c_str() + i) : -1;
  };
  if (has("apple")) return has("ultra") || has("max") ? GpuClass::Strong : has(" pro") ? GpuClass::Good : GpuClass::Modest;
  if (has("nvidia") || has("geforce") || has("quadro") || has("rtx") || has("gtx")) {
    if (const int k = num("rtx"); k > 0) return k % 100 >= 60 || k >= 5000 || k < 1000 ? GpuClass::Strong : GpuClass::Good;
    if (const int k = num("gtx"); k > 0) return k >= 1660 || (k >= 1060 && k < 1600) || k == 980 ? GpuClass::Good : GpuClass::Modest;
    return has(" gt ") || has("nvs") ? GpuClass::Small : GpuClass::Modest;
  }
  if (has("radeon") || has("amd")) {
    if (const int k = num("rx"); k > 0) return k >= 6600 && k % 1000 >= 600 ? GpuClass::Strong : k >= 5500 || (k >= 570 && k < 1000) ? GpuClass::Good : GpuClass::Modest;
    if (has("vega 56") || has("vega 64") || has("radeon vii") || num("radeon pro") >= 5300) return GpuClass::Good;
    if (has("780m") || has("880m") || has("890m") || has("680m") || has("760m") || has("radeon pro")) return GpuClass::Modest;
    return GpuClass::Small;
  }
  if (has("intel")) return has("arc(tm) a") || has("arc a") || has("arc(tm) b") || has("arc b") ? GpuClass::Good : has("arc") || has("xe") ? GpuClass::Modest : GpuClass::Small;
  return GpuClass::Small;   // (a renderer in software, a phone's chip, one with no name)
}
inline const char* gpuClassName(GpuClass g) { return g == GpuClass::Small ? "small" : g == GpuClass::Modest ? "modest" : g == GpuClass::Good ? "good" : "strong"; }
} // namespace sl
