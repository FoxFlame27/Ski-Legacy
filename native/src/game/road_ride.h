// (debug: SKI_LEGACY_DEBUG=roadride) every road driven at 100 km/h on paper: where its surface has an edge, and how hard a
// car's body is shaken over it, standing on the ground under its middle (as until Dec 31 2026) and on its springs
#pragma once
namespace sl {
class World;
class Transport;
void roadRide(World& world, const Transport& transport);
}
