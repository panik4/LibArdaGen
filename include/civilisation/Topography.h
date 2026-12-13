#pragma once
#include "civilisation/CivilisationLayer.h"
#include <memory>
#include <vector>

namespace Arda {
class ArdaProvince;
class ArdaRegion;
} // namespace Arda

namespace Arda::Civilization {
void refreshForestCoverage(CivilizationLayer &layer,
                           const std::vector<float> &naturalCoverage);
std::vector<uint8_t> forestCoverageMask(const CivilizationLayer &layer,
                                        int size);
inline size_t countForestPixels(const std::vector<uint8_t> &mask,
                                const std::vector<int> &pixels) {
  size_t count = 0;
  for (int pixel : pixels)
    count += mask.at(static_cast<size_t>(pixel)) != 0;
  return count;
}
// Refresh generic classifications independently of game terrain conversion.
void updateTopographyClassifications(
    const CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<ArdaRegion>> &regions);

void applyCivilisationTopography(
    Arda::Civilization::CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<Arda::ArdaProvince>> &provinces);

} // namespace Arda::Civilization
