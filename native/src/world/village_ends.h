// The last hundred metres of the four runs that come down to Legacy Village (user, Dec 30 2026: "it should be very clear
// where the piste is"): each of them crossed the Legacy Express's two tracks at a place of its own. They come together
// above the line and go over it in one lane, over the gallery in front of the tunnel (Jan 1 2027, the user: "the train rails
// where you ski over look off ... there should be a diff way to cross it": world/ski_bridges), and on to the gondola.
#pragma once
#include "core/math.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace sl {
/// in world.json as it was read: these runs' lines and the groomed stretches along them
void leadVillageRuns(nlohmann::json& world);
/// these runs' new ends, point by point from where they leave the old line: x, z, how high the snow lies there, half the run's width
std::vector<std::vector<glm::dvec4>> villageEnds();
constexpr double VILLAGE_MOUTH = 272;   // the Express's tunnel at the village begins here (metres along its line): the runs go over the gallery in front of it
} // namespace sl
