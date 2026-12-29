// The railway stations' lettering (the houses, platform roofs and boards themselves are models, public/models/rail/):
// the blue name boards, the departure displays with the minutes to the next train, timetable posters, track numbers and
// the clocks, whose hands show the game's time. Where each one hangs: native/tools/rail_station_kit.mjs (net.railSigns).
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class Renderer;
struct FontSet;

class RailSigns {
public:
  void init(gfx::Device& dev, const FontSet& fonts, const nlohmann::json& signs);
  /// seconds until the next train leaves station `id` (up: away from the village / clockwise); < 0: not known
  std::function<double(const std::string& id, bool express, bool up)> next;
  void update(double hours, const dvec3& cam);
  void submit(Renderer& r, const dvec3& cam) const;

private:
  struct Sign { std::string k; vec3 c, n; float w, h; int i; int track; };
  struct Clock { dvec3 at; vec3 n; float r; };
  struct Station {
    std::string id, name; int alt = 0; bool express = false;
    std::vector<std::vector<std::string>> rows;
    dvec3 origin{0}; std::vector<Sign> signs; std::vector<Clock> clocks;
    std::shared_ptr<Model> fixed, live; std::string shown; float liveAspect = 2.74f; dvec3 bmin{1e30}, bmax{-1e30};
  };
  void letter(Station& st);      // the name boards and what is the same everywhere
  void lines(const Station& st, std::string& key, std::vector<std::array<std::string, 3>>& rows) const;
  void display(Station& st, const std::vector<std::array<std::string, 3>>& rows);
  gfx::Device* dev_ = nullptr;
  const FontSet* fonts_ = nullptr;
  gfx::Texture shared_{};
  std::vector<Station> st_;
  std::shared_ptr<Model> hour_, minute_, second_;
  double hours_ = 0, wait_ = 0;
};

} // namespace sl
