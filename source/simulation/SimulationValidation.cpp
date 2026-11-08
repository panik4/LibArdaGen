#include "simulation/SimulationValidation.h"

#include "simulation/SimulationState.h"
#include "simulation/SimulationTerritory.h"
#include "simulation/SimulationWarfare.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Arda::Simulation::validation {

std::vector<ValidationError>
validateState(const State &state, const Configuration &configuration,
              const std::map<ProvinceId, RegionId> &provinceRegions, Year year,
              bool requireWholeRegions,
              const std::map<ProvinceId, std::vector<ProvinceId>> *neighbours,
              const detail::NormalizedInput *input) {
  std::vector<ValidationError> errors;
  std::map<PolityId, size_t> territorySizes;
  const auto territories = state::territoriesByPolity(state);
  const auto range = warfare::maritimeRangeForYear(year, configuration);
  if (input)
    for (PolityId owner = 0; owner < static_cast<PolityId>(territories.size());
         ++owner)
      for (const auto &h : territory::holdings(owner, territories[owner], year,
                                               range, state, *input))
        if (!h.supported)
          errors.push_back({year,
                            "Country has an unsupported detached holding",
                            h.provinces.front(),
                            {}});
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    if (province->owner == NoPolity ||
        !state::findPolity(state, province->owner))
      errors.push_back({year, "Province has no valid owner", provinceId, {}});
    if (province->culture < 0 || !state.cultures.contains(province->culture))
      errors.push_back({year, "Province has no valid culture", provinceId, {}});
    if (!province->culturePopulations.empty() &&
        state.dominantCultureOf(provinceId) != province->culture)
      errors.push_back({year,
                        "Province culture does not match its population",
                        provinceId,
                        {}});
    if (province->religion != NoReligion &&
        !state.religions.contains(province->religion))
      errors.push_back(
          {year, "Province has no valid religion", provinceId, {}});
    if (province->population < configuration.minimumPopulation)
      errors.push_back({year,
                        "Province population is below the configured minimum",
                        provinceId,
                        {}});
    ++territorySizes[province->owner];
    if (province->development < 0.0)
      errors.push_back(
          {year, "Province development is negative", provinceId, {}});
    if (province->carryingCapacity < configuration.minimumPopulation)
      errors.push_back(
          {year,
           "Province carrying capacity is below the configured minimum",
           provinceId,
           {}});
    const auto culturalPopulation = std::accumulate(
        province->culturePopulations.begin(),
        province->culturePopulations.end(), 0.0,
        [](double total, const auto &entry) { return total + entry.second; });
    if (std::abs(culturalPopulation - province->population) >
        std::max(0.001, province->population * 0.001))
      errors.push_back(
          {year,
           "Cultural populations do not sum to province population",
           provinceId,
           {}});
  }
  for (PolityId polityId = 0;
       polityId < static_cast<PolityId>(state.polities.size()); ++polityId) {
    const auto *polity = state::findPolity(state, polityId);
    if (!polity || polity->dissolvedYear || territorySizes[polityId] == 0)
      continue;
    const auto *capital = state::findProvince(state, polity->capitalProvince);
    if (!capital || capital->owner != polityId)
      errors.push_back({year, "Living polity has no valid capital", {}, {}});
  }
  for (const auto &[subject, relation] : state.subjects) {
    if (subject == relation.overlord || !territorySizes.contains(subject) ||
        !territorySizes.contains(relation.overlord) ||
        state.subjects.contains(relation.overlord) || relation.loyalty < 0.0 ||
        relation.loyalty > 1.0)
      errors.push_back({year, "Invalid subject relationship", {}, {}});
  }
  for (const auto &[pair, relation] : state.alliances) {
    if (pair.first >= pair.second || !territorySizes.contains(pair.first) ||
        !territorySizes.contains(pair.second) ||
        state.subjects.contains(pair.first) ||
        state.subjects.contains(pair.second) || relation.commitment < 0.0 ||
        relation.commitment > 1.0)
      errors.push_back({year, "Invalid alliance relationship", {}, {}});
  }
  const auto boomingSuperRegions =
      std::count_if(state.superRegions.begin(), state.superRegions.end(),
                    [](const auto &entry) {
                      return entry.second.phase == SuperRegionPhase::Booming;
                    });
  if (boomingSuperRegions > 2)
    errors.push_back({year, "More than two superregions are booming", {}, {}});
  if (requireWholeRegions) {
    std::map<RegionId, std::vector<ProvinceId>> regions;
    for (const auto &[id, region] : provinceRegions)
      if (state::findProvince(state, id))
        regions[region].push_back(id);
    std::set<RegionId> deferred;
    if (neighbours)
      for (const auto &[region, ids] : regions) {
        const auto owner =
            input ? territory::consolidationOwner(ids, year, range, state,
                                                  *input, territories)
                  : warfare::consolidationOwner(ids, *neighbours,
                                                state.provinces);
        if (!owner)
          deferred.insert(region);
      }
    std::map<RegionId, PolityId> owners;
    for (ProvinceId provinceId = 0;
         provinceId < static_cast<ProvinceId>(state.provinces.size());
         ++provinceId) {
      const auto *province = state::findProvince(state, provinceId);
      if (!province)
        continue;
      const auto region = provinceRegions.find(provinceId);
      if (region == provinceRegions.end())
        continue;
      const auto [owner, inserted] =
          owners.emplace(region->second, province->owner);
      if (!inserted && owner->second != province->owner &&
          !deferred.contains(region->second))
        errors.push_back(
            {year, "Region has split ownership", {}, region->second});
    }
  }
  return errors;
}

} // namespace Arda::Simulation::validation
