// (debug: SKI_LEGACY_DEBUG=gotest) standing on your skis, after putting them on, after a crash, after a trick: does holding
// forward get you going, whichever way you stand and whatever the snow there is like? Physics only.
#pragma once
namespace sl {
class Player;
class World;
void goTest(Player& player, World& world);
class Npcs;
class BotRescue;
/// (debug: SKI_LEGACY_DEBUG=rescuesim) thirty skiers hit at over 100 km/h all over the resort, one after the other: does the
/// helicopter take every one of them, and how long does it need?
void rescueTest(Npcs& npcs, BotRescue& heli);
class PisteEdges;
/// (debug: SKI_LEGACY_DEBUG=softtest) on foot against one person, a row of people and a closed ring of them; on foot and on
/// skis against the piste's poles: nobody blocks you, nothing hurts you
void softTest(Player& player, World& world, PisteEdges& edges);
}
