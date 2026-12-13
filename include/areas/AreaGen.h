#pragma once
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "areas/SuperRegion.h"
#include "utils/ArdaUtils.h"
#include <map>
namespace Arda::Areas {
// Refresh geometry and adjacency without changing membership or IDs.
// Outside centroids are reported as warnings, not structural failures.
bool refreshStrategicRegions(
    std::vector<std::shared_ptr<SuperRegion>> &superRegions,
    const std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    bool ignoreValidationFailures = false);
bool loadStrategicRegions(
    const Fwg::Gfx::Image &inputImage,
    std::function<std::shared_ptr<SuperRegion>()> factory,
    std::vector<std::shared_ptr<SuperRegion>> &superRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    const Fwg::Terrain::TerrainData &terrainData,
    bool ignoreValidationFailures = false);
bool generateStrategicRegions(
    std::function<std::shared_ptr<SuperRegion>()> factory,
    std::vector<std::shared_ptr<SuperRegion>> &superRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    const float &superRegionFactor, bool ignoreValidationFailures = false);
void saveRegions(std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
                 const std::string &mappingPath,
                 const Fwg::Gfx::Image &regionImage);

} // namespace Arda::Areas
