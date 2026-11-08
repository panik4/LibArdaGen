#include "ArdaGen.h"
#include "civilisation/Topography.h"
#include "civilization/LocationGeneration.h"
#include "civilization/NavmeshGeneration.h"
#include "language/Language.h"
#include "rendering/ArdaVisualisation.h"
#include "rendering/Png.h"
#include "utils/Cfg.h"
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace Arda {
void ArdaGen::invalidateLocationData() {
  navmeshMap.clear();
  for (auto &region : ardaData.areaData.regions)
    region->significantLocations.clear();
  invalidateGameLocationData();
}

void ArdaGen::completeLocationUpdate(
    const std::vector<std::shared_ptr<Fwg::Civilization::Location>> &created) {
  using Fwg::Civilization::Location;
  std::set<const Location *> newObjects;
  for (const auto &location : created)
    newObjects.insert(location.get());
  resetGeneratedLanguageWords(ardaData.civData);
  for (const auto &region : ardaData.areaData.regions) {
    const auto culture = region->getPrimaryCulture();
    const auto language = culture ? culture->language : nullptr;
    if (language)
      for (const auto &location : region->locations)
        if (!newObjects.contains(location.get()))
          language->generatedWords.insert(
              Language::lowercaseWord(location->name));
  }
  for (const auto &region : ardaData.areaData.regions) {
    const auto culture = region->getPrimaryCulture();
    const auto language = culture ? culture->language : nullptr;
    std::set<std::string> used;
    for (const auto &location : region->locations)
      if (!newObjects.contains(location.get()))
        used.insert(location->name);
    for (const auto &location : region->locations) {
      if (!newObjects.contains(location.get()))
        continue;
      std::string name = language ? language->generateAreaName("") : "";
      if (name.empty())
        name = "region_" + std::to_string(region->ID) + "_location_" +
               std::to_string(location->ID);
      const auto base = name;
      for (int suffix = 1; !used.insert(name).second; ++suffix)
        name = base + "_" + std::to_string(suffix);
      location->name = std::move(name);
    }
  }
  Civilization::applyCivilisationTopography(ardaData.civLayer,
                                            ardaData.areaData.provinces);
  refreshTerrain();
  locationMap = Arda::Gfx::displayLocations(areaData.regions, worldMap);
  Fwg::Gfx::Png::save(locationMap,
                      Fwg::Cfg::Values().mapsPath + "world/locations.png");
}

void ArdaGen::clearLocations() {
  invalidateLocationData();
  Fwg::Civilization::Locations::clearLocations(areaData.regions);
  completeLocationUpdate({});
}

void ArdaGen::genLocations() {
  Fwg::Utils::Randomisation::resetRandomisation();
  invalidateLocationData();
  auto created = Fwg::Civilization::Locations::generateLocations(
      areaData.regions, terrainData, climateData, provinceMap, areaData,
      ardaConfig.locationConfig,
      Fwg::Cfg::Values().civilizationGenerationContext());
  completeLocationUpdate(created);
}

void ArdaGen::genLocationType(const Fwg::Civilization::LocationType &type) {
  using Fwg::Civilization::LocationType;
  if (type != LocationType::City && type != LocationType::Farm &&
      type != LocationType::Port && type != LocationType::Mine &&
      type != LocationType::Forest)
    throw std::invalid_argument("Unsupported location category");
  Fwg::Utils::Randomisation::resetRandomisation();
  invalidateLocationData();
  auto created = Fwg::Civilization::Locations::generateLocationCategory(
      areaData.regions, terrainData, climateData, provinceMap, areaData,
      ardaConfig.locationConfig, type,
      Fwg::Cfg::Values().civilizationGenerationContext());
  completeLocationUpdate(created);
}

bool ArdaGen::loadLocations(const Fwg::Gfx::Image &inputImage) {
  auto &cfg = Fwg::Cfg::Values();
  if (inputImage.width() != cfg.width || inputImage.height() != cfg.height ||
      inputImage.size() != cfg.processingArea ||
      !cfg.validateResolution(inputImage.width(), inputImage.height()))
    return false;
  using Fwg::Civilization::LocationType;
  const std::map<std::string, LocationType> colours = {
      {"urban", LocationType::City},
      {"agriculture", LocationType::Farm},
      {"portcity", LocationType::Port},
      {"mining", LocationType::Mine},
      {"forestry", LocationType::Forest}};
  std::map<LocationType, std::vector<int>> masks;
  for (const auto &[key, type] : colours) {
    auto &pixels = masks[type];
    const auto colour = cfg.topographyOverlayColours.at(key);
    for (int pixel = 0; pixel < inputImage.size(); ++pixel)
      if (inputImage[pixel] == colour)
        pixels.push_back(pixel);
  }
  invalidateLocationData();
  Fwg::Civilization::Locations::clearLocations(areaData.regions);
  std::vector<std::shared_ptr<Fwg::Civilization::Location>> created;
  for (const auto &[type, pixels] : masks) {
    auto detected = Fwg::Civilization::Locations::detectLocationsFromPixels(
        pixels, provinceMap, areaData, areaData.regions, type,
        cfg.civilizationGenerationContext());
    created.insert(created.end(), detected.begin(), detected.end());
  }
  completeLocationUpdate(created);
  return true;
}

void ArdaGen::genNavmesh(
    const std::vector<Fwg::Civilization::Locations::AreaLocationSet> &inputSet,
    const std::vector<std::shared_ptr<Fwg::Areas::Area>>
        &inputNavigationAreas) {
  Fwg::Utils::Randomisation::resetRandomisation();
  // no input means we default to all locations in a region
  if (inputSet.size() == 0) {
    Fwg::Civilization::Locations::ensureWaterNodes(
        areaData.regions, terrainData,
        Fwg::Cfg::Values().civilizationGenerationContext());
    std::vector<Fwg::Civilization::Locations::AreaLocationSet> defaultInputSet;
    for (auto &region : areaData.regions) {
      Fwg::Civilization::Locations::AreaLocationSet regionLocationSet;
      regionLocationSet.area = region;
      for (auto &location : region->locations) {
        regionLocationSet.locations.push_back(location);
      }
      defaultInputSet.push_back(regionLocationSet);
    }
    Fwg::Civilization::Locations::generateConnections(
        defaultInputSet, terrainData, climateData, inputNavigationAreas,
        Fwg::Cfg::Values().civilizationGenerationContext());
  } else {
    Fwg::Civilization::Locations::generateConnections(
        inputSet, terrainData, climateData, inputNavigationAreas,
        Fwg::Cfg::Values().civilizationGenerationContext());
  }
  // navmeshMap = Fwg::Gfx::displayConnections(areaData.regions, locationMap);
}
} // namespace Arda
