// The last hundred metres of the four runs that come down to Legacy Village (user, Dec 30 2026: "it should be very clear
// where the piste is"): each of them crossed the Legacy Express's two tracks at a place of its own. They now come together
// above the line and go over it in one lane, where it lies as high as the snow (world/ski_bridges, world/ski_crossing),
// and on to the gondola.
#pragma once
#include <nlohmann/json.hpp>

namespace sl {
/// in world.json as it was read: these runs' lines and the groomed stretches along them
void leadVillageRuns(nlohmann::json& world);
} // namespace sl
