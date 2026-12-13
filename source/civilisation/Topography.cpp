#include "civilisation/Topography.h"
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "civilization/Location.h"
#include "climate/Vegetation.h"
#include "utils/Cfg.h"
#include <map>
#include <stdexcept>
#include <unordered_map>

namespace Arda::Civilization {
std::vector<uint8_t> forestCoverageMask(const CivilizationLayer &layer,
                                        int size) {
  if (size <= 0 || layer.tiles.size() > static_cast<size_t>(size))
    throw std::invalid_argument("Forest layer does not match map dimensions");
  if (layer.effectiveCanopy.empty())
    return std::vector<uint8_t>(size);
  if (layer.effectiveCanopy.size() != static_cast<size_t>(size))
    throw std::invalid_argument("Effective canopy dimensions do not match");
  const auto &config = Fwg::Cfg::Values();
  return Fwg::Climate::forestMask(layer.effectiveCanopy, config.climateConfig,
                                  config.climateGenerationContext());
}
void refreshForestCoverage(CivilizationLayer &layer,
                           const std::vector<float> &naturalCoverage) {
  layer.clearVegetation();
  layer.effectiveCanopy = naturalCoverage;
  for (size_t pixel = 0; pixel < naturalCoverage.size(); ++pixel) {
    float &cover = layer.effectiveCanopy[pixel];
    if (!std::isfinite(cover) || cover < 0 || cover > 1)
      throw std::invalid_argument("Invalid natural canopy");
    bool suppressed = false;
    for (const auto type : {TopographyType::CITY, TopographyType::PORTCITY,
                            TopographyType::FARMLAND, TopographyType::MINE,
                            TopographyType::FORESTRY})
      suppressed |= layer.has(static_cast<int>(pixel), type);
    if (suppressed)
      cover = 0;
    else if (layer.has(static_cast<int>(pixel), TopographyType::MARSH))
      cover *= 0.8f;
    layer.set(static_cast<int>(pixel),
              vegetationTypes[static_cast<size_t>(
                  Fwg::Climate::vegetationStructure(cover))]);
  }
}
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
      {TopographyType::OPEN_VEGETATION, 0.50, 0.50},
      {TopographyType::OPEN_WOODLAND, 0.50, 0.50},
      {TopographyType::WOODLAND, 0.50, 0.50},
      {TopographyType::CLOSED_FOREST, 0.50, 0.50},
  };

  for (const auto &region : regions) {
    const auto summarize = [&](auto &area) {
      area.effectiveVegetation = {};
      const auto pixels = area.getNonOwningPixelView();
      if (civLayer.effectiveCanopy.empty() || pixels.empty())
        return;
      for (int pixel : pixels) {
        const float cover =
            civLayer.effectiveCanopy.at(static_cast<size_t>(pixel));
        area.effectiveVegetation.meanCanopy += cover;
        area.effectiveVegetation.shares[static_cast<size_t>(
            Fwg::Climate::vegetationStructure(cover))] += 1;
      }
      area.effectiveVegetation.meanCanopy /= pixels.size();
      for (auto &share : area.effectiveVegetation.shares)
        share /= pixels.size();
    };
    summarize(*region);
    for (const auto &province : region->ardaProvinces)
      summarize(*province);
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
