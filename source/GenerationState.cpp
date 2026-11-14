#include "ArdaGen.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Arda {
void ArdaGen::setArdaAvailability(Fwg::Availability ArdaGenerationState::*field,
                                  Fwg::Availability value) {
  std::lock_guard lock(ardaStateMutex);
  ardaState.*field = value;
}
ArdaGenerationState ArdaGen::ardaStateSnapshot() const {
  std::lock_guard lock(ardaStateMutex);
  return ardaState;
}
bool ArdaGen::hasMappedAreas() const {
  const auto matches = [](const auto &mapped, const auto &base) {
    return mapped.size() == base.size() &&
           std::equal(mapped.begin(), mapped.end(), base.begin(),
                      [](const auto &a, const auto &b) {
                        return a && b && a.get() == b.get();
                      });
  };
  return !areaData.provinces.empty() && !areaData.regions.empty() &&
         matches(ardaData.areaData.provinces, areaData.provinces) &&
         matches(ardaData.areaData.regions, areaData.regions) &&
         matches(ardaData.areaData.continents, areaData.continents) &&
         std::all_of(ardaData.areaData.regions.begin(),
                     ardaData.areaData.regions.end(),
                     [&](const auto &region) {
                       return matches(region->ardaProvinces, region->provinces);
                     }) &&
         std::all_of(
             ardaData.areaData.continents.begin(),
             ardaData.areaData.continents.end(), [&](const auto &continent) {
               return matches(continent->ardaRegions, continent->regions) &&
                      matches(continent->ardaProvinces, continent->provinces);
             });
}
bool ArdaGen::hasDevelopmentData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().development == Fwg::Availability::Available &&
         std::all_of(ardaData.areaData.provinces.begin(),
                     ardaData.areaData.provinces.end(), [](const auto &p) {
                       return std::isfinite(p->averageDevelopment) &&
                              p->averageDevelopment >= 0;
                     });
}
bool ArdaGen::hasPopulationData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().population == Fwg::Availability::Available &&
         std::all_of(ardaData.areaData.provinces.begin(),
                     ardaData.areaData.provinces.end(), [](const auto &p) {
                       return std::isfinite(p->population) &&
                              p->population >= 0 &&
                              std::isfinite(p->worldPopulationShare);
                     });
}
bool ArdaGen::hasEconomyData() const {
  return hasDevelopmentData() && hasPopulationData() &&
         ardaStateSnapshot().economy == Fwg::Availability::Available &&
         std::all_of(ardaData.areaData.provinces.begin(),
                     ardaData.areaData.provinces.end(), [](const auto &p) {
                       return std::isfinite(p->gdp) && p->gdp >= 0 &&
                              std::isfinite(p->worldGdpShare);
                     });
}
bool ArdaGen::hasCultureData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().cultures == Fwg::Availability::Available &&
         !ardaData.civData.cultures.empty() &&
         std::all_of(ardaData.civData.cultures.begin(),
                     ardaData.civData.cultures.end(),
                     [](const auto &culture) { return bool(culture); });
}
bool ArdaGen::hasNaturalFeaturesData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().naturalFeatures == Fwg::Availability::Available &&
         ardaData.civLayer.tiles.size() <= provinceMap.size();
}
bool ArdaGen::hasLocationData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().locations == Fwg::Availability::Available &&
         std::all_of(areaData.regions.begin(), areaData.regions.end(),
                     [](const auto &region) {
                       return std::all_of(
                           region->locations.begin(), region->locations.end(),
                           [](const auto &location) { return bool(location); });
                     });
}
bool ArdaGen::hasSimulationData() const {
  return hasMappedAreas() &&
         ardaStateSnapshot().simulation == Fwg::Availability::Available &&
         !ardaData.simulationExport.provinces.empty();
}
bool ArdaGen::hasCivilisationData() const {
  return hasDevelopmentData() && hasPopulationData() && hasEconomyData() &&
         hasCultureData() && hasNaturalFeaturesData() && hasLocationData();
}
void ArdaGen::restoreArdaState(const ArdaGenerationState &state) {
  const auto flags = {state.development, state.population,      state.economy,
                      state.cultures,    state.naturalFeatures, state.locations,
                      state.simulation};
  for (auto flag : flags)
    if (flag != Fwg::Availability::Available &&
        flag != Fwg::Availability::Unavailable)
      throw std::invalid_argument("Invalid saved civilisation availability");
  {
    std::lock_guard lock(ardaStateMutex);
    ardaState = state;
  }
  const bool valid =
      (state.development != Fwg::Availability::Available ||
       hasDevelopmentData()) &&
      (state.population != Fwg::Availability::Available ||
       hasPopulationData()) &&
      (state.economy != Fwg::Availability::Available || hasEconomyData()) &&
      (state.cultures != Fwg::Availability::Available || hasCultureData()) &&
      (state.naturalFeatures != Fwg::Availability::Available ||
       hasNaturalFeaturesData()) &&
      (state.locations != Fwg::Availability::Available || hasLocationData()) &&
      (state.simulation != Fwg::Availability::Available || hasSimulationData());
  if (!valid) {
    std::lock_guard lock(ardaStateMutex);
    ardaState = {};
    throw std::invalid_argument(
        "Saved civilisation availability does not match its data");
  }
}
} // namespace Arda
