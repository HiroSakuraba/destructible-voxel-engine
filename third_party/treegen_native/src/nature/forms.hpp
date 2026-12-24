// What can be drawn with the brush. Each function draws the whole plant. The species decides which one it is, by
// its form first, then by its collection, then by its kind: see `byForm`, `special` and `generators` in
// nature/geometry.js.
#pragma once
#include "nature/brush.hpp"

namespace treegen {

using Form = void (*)(Brush&);

// Every file of forms offers one of these: the function that draws a species, or null if it is none of its own.
// Those that go by the form:
Form paramoForm(const Row& nature);            // paramo.cpp
Form brazilForm(const Row& nature);            // brazil.cpp
Form thicketForm(const Row& nature);           // thicket.cpp
Form outcropForm(const Row& nature);           // outcrops.cpp
Form madagascarFlowerForm(const Row& nature);  // madagascar_flowers.cpp
Form madagascarWaterForm(const Row& nature);   // madagascar_water.cpp
Form understoryForm(const Row& nature);        // understory.cpp
Form ecuadorGroundForm(const Row& nature);     // ecuador_ground.cpp
Form ecuadorOrchidForm(const Row& nature);     // ecuador_orchids.cpp
Form ecuadorEpiphyteForm(const Row& nature);   // ecuador_epiphytes.cpp
Form ecuadorFernForm(const Row& nature);       // ecuador_ferns.cpp
// By the collection:
Form reefForm(const Row& nature);            // reef.cpp
Form tidelineForm(const Row& nature);        // tideline.cpp
Form marshForm(const Row& nature);           // marsh.cpp: marshes
Form woodlandFungusForm(const Row& nature);  // woodland_fungi.cpp: woodlandFungi
Form carpetForm(const Row& nature);          // carpets.cpp
Form epiphyteForm(const Row& nature);        // epiphytes.cpp, and two orchids of Brazil
Form edibleForm(const Row& nature);          // edible.cpp: berries and kitchen
// By the kind:
Form aridForm(const Row& nature);         // arid.cpp: cactus and succulent
Form canopyForm(const Row& nature);       // canopy.cpp: bamboo, tropical and climber
Form forestFloorForm(const Row& nature);  // forest_floor.cpp: fungus, moss and debris
Form gardenForm(const Row& nature);       // garden.cpp: herb, ornamental, scrub, plantation and landscaping
Form waterForm(const Row& nature);        // water.cpp: marine, aquatic and carnivorous

// A stem that forks again and again, for lichens and coral fungi: carpets.cpp.
void addTuft(Brush& b, const V3& root, double a, double length, double r, int depth, double lean, const Colour& tint);

}  // namespace treegen
