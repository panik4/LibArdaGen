#include "ArdaGen.h"
#include "civilisation/Topography.h"
#include <algorithm>

namespace Arda {
void ArdaGen::clearLocationValues(
    std::optional<Fwg::Civilization::LocationType> type) {
  invalidateLocationData();
  if (!type)
    Fwg::Civilization::Locations::clearLocations(areaData.regions);
  else
    for (const auto &region : areaData.regions) {
      if (!region)
        continue;
      const auto matches = [type](const auto &location) {
        return location &&
               (location->type == *type ||
                (*type == Fwg::Civilization::LocationType::Port &&
                 location->type == Fwg::Civilization::LocationType::WaterPort));
      };
      std::erase_if(region->locations, matches);
      for (const auto &province : region->provinces)
        if (province)
          std::erase_if(province->locations, matches);
    }
  Civilization::applyCivilisationTopography(ardaData.civLayer,
                                            ardaData.areaData.provinces);
  Civilization::updateTopographyClassifications(ardaData.civLayer,
                                                ardaData.areaData.regions);
  invalidateEconomy();
}
void ArdaGen::invalidateLocationData() {
  setArdaAvailability(&ArdaGenerationState::locations,
                      Fwg::Availability::Unavailable);
  navmeshMap.clear();
  locationMap.clear();
  for (const auto &region : areaData.regions)
    if (region)
      for (const auto &location : region->locations)
        if (location)
          location->connections.clear();
  for (const auto &region : ardaData.areaData.regions)
    if (region)
      region->significantLocations.clear();
  invalidateGameLocationData();
}
bool ArdaGen::loadPopulation(Fwg::Cfg &config, const std::string &path) {
  invalidatePopulation();
  try {
    return loadPopulation(config, Fwg::IO::Reader::readGenericImage(
                                      path, config.imageReadContext()));
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Population import failed: ", error.what());
    return false;
  }
}
bool ArdaGen::loadNaturalFeatures(Fwg::Cfg &config, const std::string &path) {
  invalidateNaturalFeatures();
  try {
    return loadNaturalFeatures(config, Fwg::IO::Reader::readGenericImage(
                                           path, config.imageReadContext()));
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Natural feature import failed: ",
                                 error.what());
    return false;
  }
}
bool ArdaGen::loadCultures(const std::string &path) {
  invalidateCultures();
  const auto &config = Fwg::Cfg::Values();
  try {
    return loadCultures(
        Fwg::IO::Reader::readGenericImage(path, config.imageReadContext()));
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Culture import failed: ", error.what());
    return false;
  }
}
bool ArdaGen::loadLocations(const std::string &path) {
  clearLocationValues();
  const auto &config = Fwg::Cfg::Values();
  try {
    return loadLocations(
        Fwg::IO::Reader::readGenericImage(path, config.imageReadContext()));
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Location import failed: ", error.what());
    return false;
  }
}
void ArdaGen::invalidateEconomy() {
  setArdaAvailability(&ArdaGenerationState::economy,
                      Fwg::Availability::Unavailable);
  economyDataChanged();
  for (const auto &p : ardaData.areaData.provinces)
    if (p)
      p->gdp = p->worldGdpShare = 0;
  for (const auto &r : ardaData.areaData.regions)
    if (r)
      r->gdp = r->worldEconomicActivityShare = r->importanceScore =
          r->relativeImportance = 0;
  for (const auto &c : ardaData.areaData.continents)
    if (c)
      c->totalEconomicActivity = c->worldEconomicActivityShare = 0;
  ardaData.civData.worldEconomicActivitySum = ardaData.worldEconomicActivity =
      0;
  ardaStats.totalWorldGdp = 0;
}
void ArdaGen::invalidateDevelopment() {
  setArdaAvailability(&ArdaGenerationState::development,
                      Fwg::Availability::Unavailable);
  invalidateEconomy();
  for (const auto &p : ardaData.areaData.provinces)
    if (p)
      p->averageDevelopment = 0;
  for (const auto &r : ardaData.areaData.regions)
    if (r)
      r->averageDevelopment = 0;
}
void ArdaGen::invalidatePopulation() {
  setArdaAvailability(&ArdaGenerationState::population,
                      Fwg::Availability::Unavailable);
  invalidateEconomy();
  for (const auto &p : ardaData.areaData.provinces)
    if (p)
      p->population = p->populationDensity = p->worldPopulationShare = 0;
  for (const auto &r : ardaData.areaData.regions)
    if (r)
      r->totalPopulation = r->worldPopulationShare = 0;
  for (const auto &c : ardaData.areaData.continents)
    if (c)
      c->worldPopulationShare = 0;
  ardaData.civData.worldPopulationFactorSum = ardaStats.totalWorldPopulation =
      0;
}
void ArdaGen::invalidateCultures() {
  setArdaAvailability(&ArdaGenerationState::cultures,
                      Fwg::Availability::Unavailable);
  onCulturesInvalidated();
  for (const auto &p : ardaData.areaData.provinces)
    if (p) {
      p->cultures.clear();
      p->religions.clear();
    }
  ardaData.civData.cultures.clear();
  ardaData.civData.religions.clear();
  ardaData.civData.cultureGroups.clear();
  ardaData.civData.languageGroups.clear();
  ardaData.civData.languages.clear();
}
void ArdaGen::invalidateNaturalFeatures() {
  setArdaAvailability(&ArdaGenerationState::naturalFeatures,
                      Fwg::Availability::Unavailable);
  ardaData.civLayer.clear(Civilization::TopographyType::MARSH);
  ardaData.civLayer.clear(Civilization::TopographyType::WASTELAND);
  for (const auto &p : ardaData.areaData.provinces)
    if (p) {
      p->topographyTypes.erase(Civilization::TopographyType::MARSH);
      p->topographyTypes.erase(Civilization::TopographyType::WASTELAND);
    }
  for (const auto &r : ardaData.areaData.regions)
    if (r) {
      r->topographyTypes.erase(Civilization::TopographyType::MARSH);
      r->topographyTypes.erase(Civilization::TopographyType::WASTELAND);
    }
  invalidateEconomy();
}
bool ArdaGen::refreshEconomy() {
  try {
    if (hasDevelopmentData() && hasPopulationData()) {
      Fwg::Utils::Randomisation::resetRandomisation();
      ardaConfig.calculateTargetWorldGdp();
      Civilization::generateEconomyData(
          ardaData.civData, ardaData.areaData.provinces,
          ardaData.areaData.regions, ardaData.areaData.continents,
          ardaConfig.targetWorldGdp);
      setArdaAvailability(&ArdaGenerationState::economy,
                          Fwg::Availability::Available);
    }
    gatherStatistics();
    return true;
  } catch (const std::exception &error) {
    Fwg::Utils::Logging::logLine("Economy refresh failed: ", error.what());
    return false;
  }
}
void ArdaGen::onAreasInvalidated() {
  {
    std::lock_guard lock(ardaStateMutex);
    ardaState = {};
  }
  invalidateGameAreas();
  resetSimulationDerivedData();
  invalidateLocationData();
  Fwg::Civilization::Locations::clearLocations(areaData.regions);
  for (const auto &province : ardaData.areaData.provinces) {
    if (!province)
      continue;
    province->averageDevelopment = 0;
    province->populationDensity = 0;
    province->population = 0;
    province->worldPopulationShare = 0;
    province->gdp = 0;
    province->worldGdpShare = 0;
    province->cultures.clear();
    province->religions.clear();
    province->topographyTypes.clear();
  }
  for (const auto &region : ardaData.areaData.regions) {
    if (!region)
      continue;
    region->averageDevelopment = 0;
    region->totalPopulation = 0;
    region->worldPopulationShare = 0;
    region->gdp = 0;
    region->worldEconomicActivityShare = 0;
    region->importanceScore = 0;
    region->relativeImportance = 0;
    region->topographyTypes.clear();
  }
  ardaData.civData = {};
  for (const auto &continent : ardaData.areaData.continents)
    if (continent) {
      continent->developmentModifier = 1;
      continent->totalEconomicActivity = continent->worldPopulationShare =
          continent->worldEconomicActivityShare = 0;
    }
  ardaData.worldEconomicActivity = 0;
  ardaData.areaData = {};
  ardaData.civLayer = {};
  ardaStats = {};
  superRegionMap.clear();
  countryMap.clear();
}
void ArdaGen::onProvinceWeatherInvalidated() {
  for (const auto &region : ardaData.areaData.superRegions)
    if (region)
      region->weatherMonths.clear();
}
void ArdaGen::onProvinceWeatherRefreshed() {
  for (const auto &region : ardaData.areaData.superRegions)
    if (region)
      region->refreshWeather();
}
} // namespace Arda
