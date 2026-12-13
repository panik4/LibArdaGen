#include "ArdaGen.h"
#include "civilisation/Topography.h"
#include "civilization/LocationGeneration.h"
#include "civilization/NavmeshGeneration.h"
#include "language/Language.h"
#include "rendering/ArdaVisualisation.h"
#include "rendering/Png.h"
#include "utils/ArdaPrerequisiteChecker.h"
#include "utils/Cfg.h"
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace Arda {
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
  if (hasWorldImageData(Fwg::Cfg::Values())) {
    locationMap = Arda::Gfx::displayLocations(
        areaData.regions,
        Arda::Gfx::displayWorldMap(*this, Fwg::Cfg::Values()));
    Fwg::Gfx::Png::save(locationMap,
                        Fwg::Cfg::Values().mapsPath + "world/locations.png");
  }
  setArdaAvailability(&ArdaGenerationState::locations,
                      Fwg::Availability::Available);
}

void ArdaGen::clearLocations() {
  const auto prerequisites = PrerequisiteChecker::canClearLocations(*this);
  if (!prerequisites.ready()) {
    prerequisites.logMissing("clearing locations");
    return;
  }
  clearLocationValues();
  completeLocationUpdate({});
}

bool ArdaGen::genLocations() {
  Fwg::Utils::Randomisation::resetRandomisation();
  clearLocationValues();
  try {
    const auto prerequisites =
        PrerequisiteChecker::canGenerateLocations(*this, Fwg::Cfg::Values());
    if (!prerequisites.ready()) {
      prerequisites.logMissing("generating locations");
      return false;
    }
    auto created = Fwg::Civilization::Locations::generateLocations(
        areaData.regions, terrainData, climateData, provinceMap, areaData,
        ardaConfig.locationConfig,
        Fwg::Cfg::Values().civilizationGenerationContext());
    completeLocationUpdate(created);
    if (imageProgress && locationMap.size())
      imageProgress(locationMap, {});
    return true;
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Location generation failed: ", error.what());
    return false;
  }
}

bool ArdaGen::genLocationType(const Fwg::Civilization::LocationType &type) {
  using Fwg::Civilization::LocationType;
  if (type != LocationType::City && type != LocationType::Farm &&
      type != LocationType::Port && type != LocationType::Mine &&
      type != LocationType::Forest) {
    Fwg::Utils::Logging::logLine("Unsupported location category");
    return false;
  }
  Fwg::Utils::Randomisation::resetRandomisation();
  clearLocationValues(type);
  try {
    const auto prerequisites = PrerequisiteChecker::canGenerateLocationType(
        *this, Fwg::Cfg::Values(), type);
    if (!prerequisites.ready()) {
      prerequisites.logMissing("generating location category");
      return false;
    }
    auto created = Fwg::Civilization::Locations::generateLocationCategory(
        areaData.regions, terrainData, climateData, provinceMap, areaData,
        ardaConfig.locationConfig, type,
        Fwg::Cfg::Values().civilizationGenerationContext());
    completeLocationUpdate(created);
    return true;
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Location category generation failed: ",
                                 error.what());
    return false;
  }
}

bool ArdaGen::loadLocations(const Fwg::Gfx::Image &inputImage) {
  if (&inputImage == &locationMap) {
    const auto input = inputImage;
    return loadLocations(input);
  }
  clearLocationValues();
  try {
    auto &cfg = Fwg::Cfg::Values();
    const auto prerequisites = PrerequisiteChecker::canLoadLocations(*this);
    if (!prerequisites.ready()) {
      prerequisites.logMissing("loading locations");
      return false;
    }
    if (inputImage.width() != cfg.width || inputImage.height() != cfg.height ||
        inputImage.imageData.size() !=
            static_cast<size_t>(cfg.processingArea) ||
        !cfg.validateResolution(inputImage.width(), inputImage.height())) {
      Fwg::Utils::Logging::logLine("Location import requires mapped areas and "
                                   "an image matching map dimensions");
      return false;
    }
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
    std::vector<std::shared_ptr<Fwg::Civilization::Location>> created;
    for (const auto &[type, pixels] : masks) {
      auto detected = Fwg::Civilization::Locations::detectLocationsFromPixels(
          pixels, provinceMap, areaData, areaData.regions, type,
          cfg.civilizationGenerationContext());
      created.insert(created.end(), detected.begin(), detected.end());
    }
    completeLocationUpdate(created);
    return true;
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Location import failed: ", error.what());
    return false;
  }
}

void ArdaGen::genNavmesh(
    const std::vector<Fwg::Civilization::Locations::AreaLocationSet> &inputSet,
    const std::vector<std::shared_ptr<Fwg::Areas::Area>> &inputNavigationAreas,
    Fwg::Civilization::Locations::NetworkEnrichment enrichment) {
  Fwg::Utils::Randomisation::resetRandomisation();
  // no input means we default to all locations in a region
  std::vector<Fwg::Civilization::Locations::AreaLocationSet> defaultInputSet;
  if (inputSet.empty()) {
    Fwg::Civilization::Locations::ensureWaterNodes(
        areaData.regions, terrainData,
        Fwg::Cfg::Values().civilizationGenerationContext());
    defaultInputSet.reserve(areaData.regions.size());
    for (const auto &region : areaData.regions) {
      Fwg::Civilization::Locations::AreaLocationSet regionLocationSet;
      regionLocationSet.area = region;
      regionLocationSet.locations = region->locations;
      defaultInputSet.push_back(std::move(regionLocationSet));
    }
  }
  const auto &locations = inputSet.empty() ? defaultInputSet : inputSet;
  Fwg::Civilization::Locations::generateConnections(
      locations, terrainData, climateData, inputNavigationAreas,
      Fwg::Cfg::Values().civilizationGenerationContext(), enrichment);
  // navmeshMap = Fwg::Gfx::displayConnections(areaData.regions, locationMap);
}
} // namespace Arda
