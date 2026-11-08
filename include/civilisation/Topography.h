#pragma once
#include "civilisation/CivilisationLayer.h"
#include <memory>
#include <vector>

namespace Arda {
class ArdaProvince;
class ArdaRegion;
} // namespace Arda

namespace Arda::Civilization {
// Refresh generic classifications independently of game terrain conversion.
void updateTopographyClassifications(
    const CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<ArdaRegion>> &regions);

void applyCivilisationTopography(
    Arda::Civilization::CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<Arda::ArdaProvince>> &provinces);

} // namespace Arda::Civilization
