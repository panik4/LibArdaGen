#include "simulation/SimulationDevelopment.h"
#include "simulation/SimulationState.h"
#include "simulation/SimulationWarfare.h"

#include "RandNum.h"
#include "utils/Cfg.h"

#include <algorithm>
#include <cmath>

namespace Arda::Simulation::development {

double capacityEraMultiplier(const Configuration &configuration, Year year) {
  const auto compound = [](double multiplier, double rate, Year years) {
    return multiplier *
           std::pow(1.0 + rate,
                    static_cast<double>(std::max(0, years)) / 100.0);
  };
  double multiplier =
      compound(1.0, configuration.ancientCapacityGrowthPerCentury,
               std::min(year, configuration.renaissanceStartYear) -
                   configuration.startYear);
  if (year > configuration.renaissanceStartYear)
    multiplier =
        compound(multiplier, configuration.renaissanceCapacityGrowthPerCentury,
                 std::min(year, configuration.industrialRevolutionStartYear) -
                     configuration.renaissanceStartYear);
  if (year > configuration.industrialRevolutionStartYear)
    multiplier =
        compound(multiplier, configuration.industrialCapacityGrowthPerCentury,
                 year - configuration.industrialRevolutionStartYear);
  return multiplier;
}

double phaseMultiplier(RegionalPhase phase) {
  switch (phase) {
  case RegionalPhase::Boom:
    return 1.20;
  case RegionalPhase::Bust:
    return 0.80;
  case RegionalPhase::Neutral:
    return 1.0;
  }
  return 1.0;
}

double polityCapacityAt(const Configuration &configuration, Year year) {
  const auto compound = [](double multiplier, double rate, Year years) {
    return multiplier *
           std::pow(1.0 + rate,
                    static_cast<double>(std::max(0, years)) / 100.0);
  };
  const auto renaissanceStart =
      std::max(configuration.renaissanceStartYear, configuration.startYear);
  const auto industrialStart =
      std::max(configuration.industrialRevolutionStartYear, renaissanceStart);
  auto multiplier =
      compound(1.0, configuration.ancientPolityCapacityGrowthPerCentury,
               std::min(year, renaissanceStart) - configuration.startYear);
  multiplier = compound(multiplier,
                        configuration.renaissancePolityCapacityGrowthPerCentury,
                        std::min(year, industrialStart) - renaissanceStart);
  return compound(multiplier,
                  configuration.industrialPolityCapacityGrowthPerCentury,
                  year - industrialStart);
}

std::vector<detail::AdministrationAssessment>
assessAdministration(Year year, const Configuration &configuration,
                     const detail::NormalizedInput &normalized,
                     const State &state) {
  std::vector<detail::AdministrationAssessment> result(state.polities.size());
  std::vector<double> development(state.polities.size());
  std::vector<size_t> counts(state.polities.size());
  std::vector<const ArdaProvince *> capitals(state.polities.size());
  for (size_t id = 0; id < state.polities.size(); ++id)
    capitals[id] = state::capitalOf(state, static_cast<PolityId>(id)).get();
  double totalArea = 0.0, totalDevelopment = 0.0;
  size_t provinceCount = 0;
  for (ProvinceId id = 0; id < static_cast<ProvinceId>(state.provinces.size());
       ++id) {
    const auto *province = state::findProvince(state, id);
    if (!province)
      continue;
    const auto environment = normalized.environments.find(id);
    totalArea += environment == normalized.environments.end()
                     ? 1.0
                     : static_cast<double>(
                           std::max<size_t>(1, environment->second.area));
    totalDevelopment += std::max(0.0, province->development);
    ++provinceCount;
  }
  if (!provinceCount)
    return result;
  const auto meanArea = totalArea / static_cast<double>(provinceCount);
  const auto meanDevelopment =
      totalDevelopment / static_cast<double>(provinceCount);
  const auto targetCount = std::max<size_t>(
      1, std::min(configuration.targetPolityCount, provinceCount));
  const auto finalCapacity =
      std::max(1e-9, polityCapacityAt(configuration, configuration.targetYear));
  const auto eraFactor =
      std::max(0.0, polityCapacityAt(configuration, year)) / finalCapacity;
  const auto baseCapacity = 3.0 * static_cast<double>(provinceCount) /
                            static_cast<double>(targetCount) * eraFactor;
  for (ProvinceId id = 0; id < static_cast<ProvinceId>(state.provinces.size());
       ++id) {
    const auto *province = state::findProvince(state, id);
    if (!province || province->owner < 0 ||
        static_cast<size_t>(province->owner) >= result.size())
      continue;
    const auto owner = static_cast<size_t>(province->owner);
    const auto environment = normalized.environments.find(id);
    const auto area = environment == normalized.environments.end()
                          ? 1.0
                          : static_cast<double>(
                                std::max<size_t>(1, environment->second.area));
    double distanceFactor = 1.0;
    const auto geography = state.geography.find(id);
    if (capitals[owner] && geography != state.geography.end() &&
        geography->second)
      distanceFactor += warfare::provinceCenterDistance(*capitals[owner],
                                                        *geography->second) /
                        std::max(1.0, configuration.warMaximumDistance);
    result[owner].load += area / meanArea * distanceFactor *
                          (2.0 - state::integrationAt(*province, year));
    development[owner] += std::max(0.0, province->development);
    ++counts[owner];
  }
  std::vector<double> oversight(result.size());
  for (const auto &[subject, relation] : state.subjects)
    if (subject >= 0 && relation.overlord >= 0 &&
        static_cast<size_t>(subject) < result.size() &&
        static_cast<size_t>(relation.overlord) < result.size())
      oversight[relation.overlord] += result[subject].load * 0.15;
  for (size_t owner = 0; owner < result.size(); ++owner) {
    result[owner].load += oversight[owner];
    const auto *polity = state::findPolity(state, static_cast<PolityId>(owner));
    if (!polity || !counts[owner])
      continue;
    const auto relativeDevelopment =
        meanDevelopment > 0.0
            ? (development[owner] / static_cast<double>(counts[owner])) /
                  meanDevelopment
            : 1.0;
    result[owner].capacity =
        baseCapacity *
        (0.75 + 0.5 * std::clamp(polity->centralization, 0.0, 1.0)) *
        std::clamp(relativeDevelopment, 0.75, 1.25);
  }
  return result;
}

using detail::AppendEvent;
using detail::NormalizedInput;

bool chance(double probability) {
  return probability > 0.0 && RandNum::getRandom<double>(1.0) < probability;
}

void updateSuperRegionPhases(Year year, Year nextYear,
                             const Configuration &configuration, State &state,
                             const AppendEvent &append) {
  std::vector<SuperRegionId> ordered;
  for (const auto &[id, superRegion] : state.superRegions)
    ordered.push_back(id);
  if (nextYear >= configuration.persistentDevelopmentStartYear) {
    std::sort(ordered.begin(), ordered.end(),
              [&](const auto left, const auto right) {
                return state.superRegions.at(left).development >
                       state.superRegions.at(right).development;
              });
  } else if (!ordered.empty()) {
    std::rotate(ordered.begin(),
                ordered.begin() + RandNum::getRandom<int>(
                                      static_cast<int>(ordered.size()) - 1),
                ordered.end());
  }
  for (size_t index = 0; index < ordered.size(); ++index) {
    const auto phase =
        index < 2 ? SuperRegionPhase::Booming : SuperRegionPhase::Lagging;
    append({nextYear, EventType::SetSuperRegionPhase, -1, ordered[index],
            NoPolity, NoPolity, -1, NoReligion,
            static_cast<double>(static_cast<int>(phase)), 0.0,
            "superregional development cycle"});
  }
}

void updateRegionalPhases(Year year, Year nextYear,
                          const Configuration &configuration,
                          const NormalizedInput &normalized,
                          const AppendEvent &append) {
  for (const auto &[regionId, provinces] : normalized.regions) {
    const auto phase =
        static_cast<RegionalPhase>(RandNum::getRandom<int>(2) - 1);
    append({nextYear, EventType::SetRegionalPhase, -1, regionId, NoPolity,
            NoPolity, -1, NoReligion,
            static_cast<double>(static_cast<int>(phase)), 0.0,
            "regional boom or bust transition"});
  }
}

void updateProvinceGrowth(const Year nextYear, double centuries,
                          const Configuration &configuration,
                          const NormalizedInput &normalized, State &state,
                          const std::map<ProvinceId, double> &growthPotential,
                          const std::map<ProvinceId, double> &baseCapacity,
                          const AppendEvent &append) {
  const auto eraMultiplier = capacityEraMultiplier(configuration, nextYear);
  // Phases are fixed during growth; province and neighbour values remain live.
  std::map<SuperRegionId, double> superRegionMultipliers;
  const auto superRegionFactor = [&](SuperRegionId superRegionId) {
    if (const auto cached = superRegionMultipliers.find(superRegionId);
        cached != superRegionMultipliers.end())
      return cached->second;
    const auto superPhase = state.superRegions.at(superRegionId).phase;
    const bool bordersBoomingSuperRegion =
        std::any_of(state.superRegions.at(superRegionId).neighbours.begin(),
                    state.superRegions.at(superRegionId).neighbours.end(),
                    [&](const auto neighbourId) {
                      return state.superRegions.at(neighbourId).phase ==
                             SuperRegionPhase::Booming;
                    });
    const double superRegionMultiplier =
        (superPhase == SuperRegionPhase::Booming   ? 1.8
         : superPhase == SuperRegionPhase::Lagging ? 0.55
                                                   : 1.0) +
        (bordersBoomingSuperRegion && superPhase != SuperRegionPhase::Booming
             ? configuration.superRegionNeighbourInfluence
             : 0.0);
    superRegionMultipliers.emplace(superRegionId, superRegionMultiplier);
    return superRegionMultiplier;
  };
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    const auto potential = growthPotential.at(provinceId);
    const auto regionId = normalized.provinceRegions.at(provinceId);
    const auto phase = state.regionalPhases.contains(regionId)
                           ? state.regionalPhases.at(regionId)
                           : RegionalPhase::Neutral;
    const auto superRegionId = state.regionSuperRegions.at(regionId);
    const double superRegionMultiplier = superRegionFactor(superRegionId);
    const double capacity = baseCapacity.at(provinceId) * eraMultiplier *
                            (1.0 + province->development * 0.05) *
                            phaseMultiplier(phase) * superRegionMultiplier;
    const double densityFactor = std::clamp(
        1.0 - province->population / std::max(capacity, 1.0), 0.0, 1.0);
    const auto immigrationHeadroom = std::any_of(
        normalized.neighbours.at(provinceId).begin(),
        normalized.neighbours.at(provinceId).end(),
        [&](const auto neighbourId) {
          const auto *neighbour = state::findProvince(state, neighbourId);
          return neighbour &&
                 neighbour->carryingCapacity > neighbour->population;
        });
    const double phaseGrowth = phaseMultiplier(phase) * superRegionMultiplier;
    const double immigrationBonus = immigrationHeadroom ? 1.0 : 0.0;
    const double emigrationPenalty =
        normalized.neighbours.at(provinceId).empty() ? 0.0 : 0.25;
    const double gainChance = std::clamp(
        configuration.populationGrowthPerCentury * centuries * potential *
            densityFactor *
            (0.5 + phaseGrowth + immigrationBonus - emigrationPenalty),
        0.0, 1.0);
    auto population = province->population;
    if (chance(gainChance) && population < capacity)
      population = std::floor(population) + 1.0;
    population = std::max(configuration.minimumPopulation,
                          std::min(population, std::floor(capacity)));
    const double developmentChange =
        configuration.developmentGrowthPerCentury * potential *
        (1.0 + std::log1p(province->population) / 10.0) * centuries *
        (phase == RegionalPhase::Bust ? -0.35 : phaseMultiplier(phase)) *
        superRegionMultiplier;
    const double development =
        std::max(0.0, province->development + developmentChange);
    state.superRegions[superRegionId].development += developmentChange;
    append({nextYear, EventType::UpdateCarryingCapacity, provinceId, regionId,
            NoPolity, NoPolity, -1, NoReligion, capacity, eraMultiplier,
            "era-adjusted carrying capacity"});
    if (population != province->population) {
      append({nextYear, EventType::UpdatePopulation, provinceId, -1, NoPolity,
              NoPolity, -1, NoReligion, population, 0.0, "population growth"});
    }
    if (development != province->development) {
      append({nextYear, EventType::UpdateDevelopment, provinceId, -1, NoPolity,
              NoPolity, -1, NoReligion, development, 0.0,
              "development growth"});
    }
  }
}

void updatePolityStrengths(const Year nextYear, State &state,
                           const AppendEvent &append, bool onlyChanged) {
  std::map<PolityId, PolityStrength> strengths;
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    auto &strength = strengths[province->owner];
    strength.population += province->population;
    strength.development += province->development;
  }
  for (auto &[polityId, strength] : strengths) {
    strength.score = strength.population * 0.01 + strength.development * 10.0;
    if (onlyChanged) {
      const auto previous = state.polityStrengths.find(polityId);
      if (previous != state.polityStrengths.end() &&
          previous->second.population == strength.population &&
          previous->second.development == strength.development &&
          previous->second.score == strength.score)
        continue;
    }
    append({nextYear,
            EventType::UpdatePolityStrength,
            -1,
            -1,
            polityId,
            NoPolity,
            -1,
            NoReligion,
            strength.population,
            strength.development,
            "polity strength snapshot",
            -1,
            {},
            strength.score});
  }
}

} // namespace Arda::Simulation::development
