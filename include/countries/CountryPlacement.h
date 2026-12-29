#pragma once
#include "areas/ArdaRegion.h"

namespace Arda::Countries {
using CrossingNeighbours = std::map<int, std::vector<int>>;
// Returns country indices in input order; water and wasteland receive -1.
// Does not modify geography or ownership. Country count is capped by eligible
// regions. Random choices use the caller's initialized random stream.
std::vector<int>
planCountryPlacement(const std::vector<std::shared_ptr<ArdaRegion>> &regions,
                     int countryCount, int width,
                     const CrossingNeighbours &crossings = {});
} // namespace Arda::Countries
