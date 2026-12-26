#pragma once
#include <string>
#include <vector>
namespace sl {
class World; class Terrain; class Resort; class Scenery; class Transport; class SolidMap; class Player;
/// a place somebody on foot must be able to walk up to (a door, a lift, a stop): within r of (x, z)
struct ReachSpot { std::string name; double x = 0, z = 0, r = 2; };
/// (debug: SKI_LEGACY_DEBUG=standcheck, with --autotest) the height you stand at against the ground as it is drawn, all over
/// the village, along every road and every run; every wall and floor (Resort::standCheck); a walker sent against every
/// building from all sides, its body measured against the drawn triangles; and every door, lift and stop still in reach
void runStandCheck(World& world, Terrain& terrain, Resort& resort, Scenery& scenery, const Transport& transport, SolidMap& solids, Player& player, const std::vector<ReachSpot>& spots);
}
