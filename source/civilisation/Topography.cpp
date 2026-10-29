#include "civilisation/Topography.h"
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "civilization/Location.h"
#include <map>
#include <unordered_map>

namespace Arda::Civilization {
void updateTopographyClassifications(
    const CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<ArdaRegion>> &regions) {
  // Define the topography types we care about and their thresholds
  struct TopoDef {
    TopographyType type;
    double provinceThreshold; // fraction of province pixels
    double regionThreshold;   // fraction of region pixels
  };

  const std::vector<TopoDef> topoDefs = {
      {TopographyType::CITY, 0.25, 0.25},
      {TopographyType::PORTCITY, 0.00, 0.00}, // any pixel triggers inclusion
      {TopographyType::MARSH, 0.50, 0.50},
      {TopographyType::WASTELAND, 0.50, 0.50},
      {TopographyType::FARMLAND, 0.50, 0.50},
      {TopographyType::MINE, 0.00, 0.00},
      {TopographyType::FORESTRY, 0.00, 0.00},
  };

  for (const auto &region : regions) {
    for (const auto &topoDef : topoDefs)
      region->topographyTypes.erase(topoDef.type);
    for (const auto &province : region->ardaProvinces) {
      for (const auto &topoDef : topoDefs)
        province->topographyTypes.erase(topoDef.type);
    }
  }

  // Process all regions
  for (auto &region : regions) {
    std::unordered_map<TopographyType, int> regionTotals;

    const auto regionSize = region->getNonOwningPixelView().size();

    // Process each province
    for (auto &province : region->ardaProvinces) {
      if (!province->isLand())
        continue;

      const int provSize = static_cast<int>(province->pixels.size());

      for (const auto &[type, provThresh, _] : topoDefs) {
        const int count = civLayer.countOfTypeInRange(province->pixels, type);
        regionTotals[type] += count;

        // Province classification
        const bool meetsThreshold =
            provThresh == 0.0 ? (count > 0) : (count > provSize * provThresh);

        if (meetsThreshold)
          province->topographyTypes.insert(type);
      }

      // City special case: combine with portcity pixels for density
      const int cityPixels =
          civLayer.countOfTypeInRange(province->pixels, TopographyType::CITY);
      const int portPixels = civLayer.countOfTypeInRange(
          province->pixels, TopographyType::PORTCITY);
      if (cityPixels + portPixels > provSize / 4) {
        province->topographyTypes.insert(TopographyType::CITY);
      }
    }

    // Region-level classification
    for (const auto &[type, _, regionThresh] : topoDefs) {
      const int total = regionTotals[type];
      const bool meetsThreshold = regionThresh == 0.0
                                      ? (total > 0)
                                      : (total > regionSize * regionThresh);

      if (meetsThreshold)
        region->topographyTypes.insert(type);
    }
  }
}

void applyCivilisationTopography(
    Arda::Civilization::CivilizationLayer &civLayer,
    const std::vector<std::shared_ptr<Arda::ArdaProvince>> &provinces) {

  using namespace Arda::Civilization;
  using namespace Fwg::Civilization;

  // Mapping from location types to topography types
  static const std::map<LocationType, TopographyType> typeMap = {
      {LocationType::City, TopographyType::CITY},
      {LocationType::Port, TopographyType::PORTCITY},
      {LocationType::Farm, TopographyType::FARMLAND},
      {LocationType::Mine, TopographyType::MINE},
      {LocationType::Forest, TopographyType::FORESTRY},
  };

  // Clear all relevant layers
  for (const auto &[_, topoType] : typeMap) {
    civLayer.clear(topoType);
  }

  // Apply topography by location type
  for (const auto &province : provinces) {
    // if (!province->isLand())
    //   continue;

    for (const auto &location : province->locations) {
      auto it = typeMap.find(location->type);
      if (it == typeMap.end())
        continue;

      for (int pix : location->pixels)
        civLayer.set(pix, it->second);
    }
  }
}

} // namespace Arda::Civilization
