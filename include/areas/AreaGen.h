#pragma once
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "areas/SuperRegion.h"
#include "utils/ArdaUtils.h"
#include <map>
namespace Arda::Areas {
struct StrategicRegionSettings {
  float islandAreaFraction = 0.25f;
  float coastalReach = 0.5f;
  float islandGap = 1.0f;
  float groupExtent = 2.0f;
  bool valid() const;
  template <class Archive> void serialize(Archive &ar, unsigned int) {
    ar & islandAreaFraction & coastalReach & islandGap & groupExtent;
  }
};
std::map<int, Fwg::Areas::AreaType> classifyStrategicRegionAreas(
    const std::vector<std::shared_ptr<ArdaRegion>> &regions, float factor,
    const StrategicRegionSettings &settings);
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
    const float &superRegionFactor, bool ignoreValidationFailures = false,
    const StrategicRegionSettings &settings = {});
void saveRegions(std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
                 const std::string &mappingPath,
                 const Fwg::Gfx::Image &regionImage);

} // namespace Arda::Areas
