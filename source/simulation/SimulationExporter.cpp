#include "simulation/SimulationExporter.h"

#include "simulation/SimulationDiplomacy.h"
#include "simulation/SimulationState.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace Arda::Simulation {
namespace {

struct ProvinceExportMetrics {
  double maximumPopulationDensity = 0.0;
  double maximumDevelopment = 0.0;
};

ProvinceExportMetrics calculateProvinceExportMetrics(
    const State &state, const std::map<ProvinceId, size_t> &provinceAreas) {
  ProvinceExportMetrics metrics;
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    const auto area = provinceAreas.find(provinceId);
    const auto populationDensity =
        area != provinceAreas.end() && area->second > 0
            ? province->population / static_cast<double>(area->second)
            : 0.0;
    metrics.maximumPopulationDensity =
        std::max(metrics.maximumPopulationDensity, populationDensity);
    metrics.maximumDevelopment =
        std::max(metrics.maximumDevelopment, province->development);
  }
  return metrics;
}

void exportFormables(SimulationExport &exported, const State &state,
                     const std::map<ProvinceId, RegionId> &provinceRegions,
                     const SimulationPolityHistory &polityHistory) {
  for (const auto &[historicalPolityId, peakProvinceIds] :
       polityHistory.peakProvinceIds) {
    if (peakProvinceIds.empty())
      continue;
    if (!exported.polities.contains(historicalPolityId))
      continue;
    const auto historicalPolity = state::findPolity(state, historicalPolityId);
    if (!historicalPolity)
      continue;
    if (!exported.polities.at(historicalPolityId).provinceIds.empty())
      continue;
    std::set<PolityId> currentOwners;
    bool complete = true;
    for (auto id : peakProvinceIds) {
      const auto *province = state::findProvince(state, id);
      if (!province || province->owner == NoPolity) {
        complete = false;
        break;
      }
      currentOwners.insert(province->owner);
    }
    if (!complete || currentOwners.empty())
      continue;

    SimulationFormableExport formable;
    formable.historicalPolityId = historicalPolityId;
    formable.requiredProvinceIds = peakProvinceIds;
    formable.currentOwnerId =
        currentOwners.size() == 1 ? *currentOwners.begin() : NoPolity;
    formable.candidateOwnerIds.assign(currentOwners.begin(),
                                      currentOwners.end());
    for (const auto provinceId : peakProvinceIds) {
      const auto region = provinceRegions.find(provinceId);
      if (region != provinceRegions.end() && region->second >= 0 &&
          std::find(formable.requiredRegionIds.begin(),
                    formable.requiredRegionIds.end(),
                    region->second) == formable.requiredRegionIds.end())
        formable.requiredRegionIds.push_back(region->second);
    }
    exported.formables.emplace(historicalPolityId, std::move(formable));
  }
}

void appendRegion(SimulationTerritorySetExport &territory, RegionId regionId) {
  if (regionId >= 0 &&
      std::find(territory.regionIds.begin(), territory.regionIds.end(),
                regionId) == territory.regionIds.end())
    territory.regionIds.push_back(regionId);
}

struct OwnershipEpisode {
  PolityId polityId = NoPolity;
  Year startYear = StartYear;
  Year endYear = StartYear;
};

using OwnershipEpisodes = std::map<ProvinceId, std::vector<OwnershipEpisode>>;

OwnershipEpisodes buildOwnershipEpisodes(const State &state,
                                         const EventStore &events) {
  OwnershipEpisodes episodes;
  std::map<ProvinceId, std::pair<PolityId, Year>> current;
  for (size_t index = 0; index < events.size(); ++index) {
    const auto type = events.header(index).type;
    const bool initializes = type == EventType::InitializeProvince;
    const bool transfers = type == EventType::TransferProvince ||
                           type == EventType::ConsolidateRegion ||
                           type == EventType::ColonizeProvince;
    if (!initializes && !transfers)
      continue;
    events.visit(index, [&]<EventType Type>(const EventHeader &header,
                                            const EventPayload<Type> &event) {
      if constexpr (Type == EventType::InitializeProvince ||
                    Type == EventType::TransferProvince ||
                    Type == EventType::ConsolidateRegion ||
                    Type == EventType::ColonizeProvince) {
        if constexpr (Type == EventType::InitializeProvince) {
          current[event.provinceId] = {event.polityId, header.year};
        } else {
          const auto currentOwner = current.find(event.provinceId);
          const auto previousOwner = currentOwner == current.end()
                                         ? event.previousPolityId
                                         : currentOwner->second.first;
          const auto startYear = currentOwner == current.end()
                                     ? header.year
                                     : currentOwner->second.second;
          if (previousOwner != NoPolity && previousOwner != event.polityId)
            episodes[event.provinceId].push_back(
                {previousOwner, startYear, header.year});
          current[event.provinceId] = {event.polityId, header.year};
        }
      }
    });
  }
  for (const auto &[provinceId, ownership] : current)
    if (ownership.first != NoPolity)
      episodes[provinceId].push_back(
          {ownership.first, ownership.second, state.year});
  return episodes;
}

void appendRegion(const std::map<ProvinceId, RegionId> &provinceRegions,
                  SimulationTerritorySetExport &territory,
                  ProvinceId provinceId) {
  const auto region = provinceRegions.find(provinceId);
  if (region != provinceRegions.end() && region->second >= 0 &&
      std::find(territory.regionIds.begin(), territory.regionIds.end(),
                region->second) == territory.regionIds.end())
    territory.regionIds.push_back(region->second);
}

void exportCoresAndClaims(SimulationExport &exported, const State &state,
                          const std::map<ProvinceId, RegionId> &provinceRegions,
                          const EventStore &events,
                          const SimulationPolityHistory &polityHistory,
                          const Configuration &configuration) {
  std::set<std::tuple<PolityId, RegionId, ClaimSource>> seenClaims;
  const auto addClaim = [&exported, &seenClaims](PolityId polityId,
                                                 RegionId regionId,
                                                 ClaimSource source) {
    if (polityId == NoPolity || regionId < 0)
      return;
    auto &records = exported.claimRecords;
    if (seenClaims.emplace(polityId, regionId, source).second)
      records.push_back({polityId, regionId, source});
    appendRegion(exported.claims[polityId], regionId);
  };

  const auto episodes = buildOwnershipEpisodes(state, events);
  Year coreDuration = configuration.coreOwnershipYears;
  if (state.year >= configuration.ideologicalTransitionStartYear)
    coreDuration = configuration.modernCoreOwnershipYears;
  else if (state.year >= configuration.industrialRevolutionStartYear)
    coreDuration = configuration.industrialCoreOwnershipYears;
  coreDuration = std::max<Year>(0, coreDuration);
  const auto claimDuration = std::max<Year>(0, configuration.coreClaimYears);
  for (const auto &[provinceId, provinceEpisodes] : episodes) {
    for (const auto &episode : provinceEpisodes) {
      if (episode.endYear - episode.startYear < coreDuration)
        continue;
      const auto region = provinceRegions.find(provinceId);
      if (region == provinceRegions.end())
        continue;
      auto &cores = exported.cores[episode.polityId];
      appendRegion(cores, region->second);
      const auto *province = state::findProvince(state, provinceId);
      if (episode.endYear < state.year &&
          state.year - episode.endYear <= claimDuration &&
          (!province || province->owner != episode.polityId)) {
        addClaim(episode.polityId, region->second,
                 ClaimSource::HistoricalOwnership);
      }
    }
  }

  std::map<RegionId, PolityId> currentRegionOwners;
  for (const auto &[provinceId, regionId] : provinceRegions) {
    const auto *province = state::findProvince(state, provinceId);
    if (province && province->owner != NoPolity)
      currentRegionOwners.try_emplace(regionId, province->owner);
  }
  std::set<RegionId> regionSimulationRegions;
  for (size_t index = 0; index < events.size(); ++index) {
    const auto &header = events.header(index);
    if (header.year >= configuration.regionOwnershipYear &&
        (header.type == EventType::ConsolidateRegion ||
         header.type == EventType::TransferProvince ||
         header.type == EventType::ColonizeProvince)) {
      events.visit(index,
                   [&]<EventType Type>(const EventHeader &,
                                       const EventPayload<Type> &payload) {
                     if constexpr (Type == EventType::ConsolidateRegion ||
                                   Type == EventType::TransferProvince ||
                                   Type == EventType::ColonizeProvince)
                       if (payload.regionId >= 0)
                         regionSimulationRegions.insert(payload.regionId);
                   });
    }
  }

  for (const auto &[regionId, historicalOwners] :
       polityHistory.historicalRegionOwners) {
    if (regionSimulationRegions.contains(regionId))
      continue;
    const auto currentOwner = currentRegionOwners.find(regionId);
    for (const auto historicalOwner : historicalOwners) {
      if (currentOwner != currentRegionOwners.end() &&
          historicalOwner == currentOwner->second)
        continue;
      addClaim(historicalOwner, regionId, ClaimSource::HistoricalOwnership);
    }
  }

  for (const auto &polity : state.polities) {
    if (!polity.initialized || !polity.dissolvedYear ||
        state.year - *polity.dissolvedYear > claimDuration)
      continue;
    const auto cores = exported.cores.find(polity.id);
    if (cores == exported.cores.end())
      continue;
    for (const auto regionId : cores->second.regionIds)
      addClaim(polity.id, regionId, ClaimSource::HistoricalOwnership);
  }

  std::map<PolityId, std::set<int>> landMasses;
  std::map<PolityId, std::set<int>> continents;
  std::map<PolityId, int> capitalLandMass;
  std::map<PolityId, CultureId> primaryCultures;
  for (const auto &[polityId, polityExport] : exported.polities) {
    primaryCultures[polityId] = polityExport.polity.primaryCulture;
    for (const auto provinceId : polityExport.provinceIds) {
      const auto *province = state::findProvince(state, provinceId);
      if (!province)
        continue;
      if (province->landMassID >= 0)
        landMasses[polityId].insert(province->landMassID);
      if (province->continentId >= 0)
        continents[polityId].insert(province->continentId);
    }
    const auto *capital =
        state::findProvince(state, polityExport.polity.capitalProvince);
    if (capital)
      capitalLandMass[polityId] = capital->landMassID;
  }
  for (const auto &[regionId, provinceIds] : exported.regions) {
    for (const auto &[polityId, polityExport] : exported.polities) {
      bool cultureMatch = false;
      bool capitalLandMassMatch = false;
      bool detachedLandMassMatch = false;
      bool continentMatch = false;
      for (const auto provinceId : provinceIds) {
        const auto *province = state::findProvince(state, provinceId);
        if (!province)
          continue;
        cultureMatch |= primaryCultures[polityId] >= 0 &&
                        province->culture == primaryCultures[polityId];
        capitalLandMassMatch |=
            capitalLandMass.contains(polityId) && province->landMassID >= 0 &&
            province->landMassID == capitalLandMass[polityId];
        detachedLandMassMatch |=
            province->landMassID >= 0 && capitalLandMass.contains(polityId) &&
            province->landMassID != capitalLandMass[polityId] &&
            landMasses[polityId].contains(province->landMassID);
        continentMatch |= province->continentId >= 0 &&
                          continents[polityId].contains(province->continentId);
      }
      if (cultureMatch)
        addClaim(polityId, regionId, ClaimSource::CultureUnification);
      if (capitalLandMassMatch)
        addClaim(polityId, regionId, ClaimSource::CapitalLandmassUnification);
      if (detachedLandMassMatch)
        addClaim(polityId, regionId, ClaimSource::DetachedLandmassUnification);
      if (continentMatch)
        addClaim(polityId, regionId, ClaimSource::ContinentUnification);
      (void)polityExport;
    }
  }
}

void exportProvinceData(SimulationExport &exported, const State &state,
                        const std::map<ProvinceId, RegionId> &provinceRegions,
                        const std::map<ProvinceId, size_t> &provinceAreas,
                        const ProvinceExportMetrics &metrics) {
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    const auto region = provinceRegions.find(provinceId);
    const auto regionId = region == provinceRegions.end() ? -1 : region->second;
    const auto area = provinceAreas.find(provinceId);
    const auto populationDensity =
        area != provinceAreas.end() && area->second > 0
            ? province->population / static_cast<double>(area->second)
            : 0.0;
    exported.provinces.emplace(
        provinceId,
        SimulationProvinceExport{
            provinceId, regionId, province->owner, province->culture,
            province->religion, province->population,
            metrics.maximumPopulationDensity > 0.0
                ? populationDensity / metrics.maximumPopulationDensity
                : 0.0,
            province->development,
            metrics.maximumDevelopment > 0.0
                ? province->development / metrics.maximumDevelopment
                : 0.0,
            province->overseas, province->colony});
    if (regionId >= 0)
      exported.regions[regionId].push_back(provinceId);
  }
}

void exportActiveCivilizationLineages(SimulationExport &exported,
                                      const State &state) {
  std::set<CultureId> activeCultures;
  std::set<ReligionId> activeReligions;
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    if (province->culture >= 0)
      activeCultures.insert(province->culture);
    if (province->religion != NoReligion)
      activeReligions.insert(province->religion);
  }

  for (auto culture = exported.cultures.begin();
       culture != exported.cultures.end();) {
    if (!activeCultures.contains(culture->first))
      culture = exported.cultures.erase(culture);
    else
      ++culture;
  }
  for (auto religion = exported.religions.begin();
       religion != exported.religions.end();) {
    if (!activeReligions.contains(religion->first))
      religion = exported.religions.erase(religion);
    else
      ++religion;
  }
}

void exportHistoricalOwnership(
    SimulationExport &exported, const State &state,
    const std::map<ProvinceId, RegionId> &provinceRegions,
    const SimulationPolityHistory &polityHistory) {
  for (const auto &[regionId, owners] : polityHistory.historicalRegionOwners) {
    auto &exportedOwners = exported.historicalRegionOwners[regionId];
    exportedOwners.assign(owners.begin(), owners.end());
  }

  const auto lineageRoot = [&state](PolityId polityId) {
    std::set<PolityId> visited;
    while (polityId != NoPolity && visited.insert(polityId).second) {
      const auto *polity = state::findPolity(state, polityId);
      if (!polity || !polity->predecessorId)
        break;
      polityId = *polity->predecessorId;
    }
    return polityId;
  };
  for (auto &[regionId, owners] : exported.historicalRegionOwners) {
    std::vector<PolityId> consolidatedOwners;
    for (const auto owner : owners) {
      const auto root = lineageRoot(owner);
      if (std::find(consolidatedOwners.begin(), consolidatedOwners.end(),
                    root) == consolidatedOwners.end())
        consolidatedOwners.push_back(root);
    }
    owners = std::move(consolidatedOwners);
  }

  for (const auto &[polityId, provinceIds] : polityHistory.peakProvinceIds) {
    auto &peakExport = exported.historicalPolityPeaks[polityId];
    peakExport.provinceIds = provinceIds;
    for (const auto provinceId : provinceIds) {
      const auto region = provinceRegions.find(provinceId);
      if (region != provinceRegions.end() &&
          std::find(peakExport.regionIds.begin(), peakExport.regionIds.end(),
                    region->second) == peakExport.regionIds.end())
        peakExport.regionIds.push_back(region->second);
    }
  }
}

struct HistoricalImportance {
  double consecutiveYears = 0.0;
  double longestSignificantYears = 0.0;
  std::optional<Year> lastRelevantYear;
};

std::map<PolityId, HistoricalImportance>
historicalImportance(const State &state, const EventStore &events,
                     const std::map<ProvinceId, size_t> &provinceAreas,
                     const Configuration &configuration) {
  struct Province {
    PolityId owner = NoPolity;
    double population = 0, development = 0;
  };
  std::map<ProvinceId, Province> provinces;
  struct Totals {
    double land = 0, strength = 0;
    size_t count = 0;
  };
  std::map<PolityId, Totals> totals;
  std::map<PolityId, HistoricalImportance> history;
  const auto areaOf = [&](ProvinceId id) {
    const auto area = provinceAreas.find(id);
    return area == provinceAreas.end()
               ? 1.0
               : static_cast<double>(std::max<size_t>(1, area->second));
  };
  const auto account = [&](ProvinceId id, const Province &province, int sign) {
    if (province.owner == NoPolity)
      return;
    auto &sum = totals[province.owner];
    sum.land += sign * areaOf(id);
    sum.strength +=
        sign * (province.population * 0.01 + province.development * 10.0);
    if (sign > 0)
      ++sum.count;
    else
      --sum.count;
  };
  const auto credit = [&](Year start, Year end) {
    if (end <= start)
      return;
    double land = 0, strength = 0;
    for (const auto &[id, sum] : totals)
      if (sum.count) {
        land += sum.land;
        strength += std::max(0.0, sum.strength);
      }
    for (const auto &[id, sum] : totals) {
      auto &importance = history[id];
      const auto landShare = sum.count && land > 0 ? sum.land / land : 0.0;
      const auto powerShare = sum.count && strength > 0
                                  ? std::max(0.0, sum.strength) / strength
                                  : 0.0;
      if (landShare >= 0.005 || powerShare >= 0.01)
        importance.consecutiveYears += static_cast<double>(end - start);
      else
        importance.consecutiveYears = 0.0;
      importance.longestSignificantYears = std::max(
          importance.longestSignificantYears, importance.consecutiveYears);
      if (landShare >= 0.001 || powerShare >= 0.002)
        importance.lastRelevantYear = end;
    }
  };
  Year year = configuration.startYear;
  for (size_t index = 0; index < events.size(); ++index) {
    const auto &header = events.header(index);
    if (header.year > state.year)
      break;
    if (header.year > year) {
      credit(year, header.year);
      year = header.year;
    }
    const auto type = header.type;
    if (type != EventType::InitializeProvince &&
        type != EventType::TransferProvince &&
        type != EventType::ConsolidateRegion &&
        type != EventType::ColonizeProvince &&
        type != EventType::UpdatePopulation &&
        type != EventType::UpdateDevelopment)
      continue;
    events.visit(index, [&]<EventType Type>(const EventHeader &,
                                            const EventPayload<Type> &event) {
      if constexpr (Type == EventType::InitializeProvince ||
                    Type == EventType::TransferProvince ||
                    Type == EventType::ConsolidateRegion ||
                    Type == EventType::ColonizeProvince ||
                    Type == EventType::UpdatePopulation ||
                    Type == EventType::UpdateDevelopment) {
        auto &province = provinces[event.provinceId];
        account(event.provinceId, province, -1);
        if constexpr (Type == EventType::InitializeProvince) {
          province = {event.polityId, event.value, event.secondaryValue};
        } else if constexpr (Type == EventType::UpdatePopulation)
          province.population = event.value;
        else if constexpr (Type == EventType::UpdateDevelopment)
          province.development = event.value;
        else
          province.owner = event.polityId;
        account(event.provinceId, province, 1);
      }
    });
  }
  credit(year, state.year);
  return history;
}

void exportSignificantPolities(
    SimulationExport &exported, const State &state,
    const std::map<PolityId, HistoricalImportance> &importance) {
  constexpr Year recentCollapseYears = 100;
  std::set<PolityId> currentPolities;
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId)
    if (const auto *province = state::findProvince(state, provinceId);
        province && province->owner != NoPolity)
      currentPolities.insert(province->owner);

  for (PolityId polityId = 0;
       polityId < static_cast<PolityId>(state.polities.size()); ++polityId) {
    const auto *polity = state::findPolity(state, polityId);
    if (!polity)
      continue;
    const auto strength = state.polityStrengths.find(polityId);
    const bool recentlyDissolved =
        polity->dissolvedYear && *polity->dissolvedYear <= state.year &&
        state.year - *polity->dissolvedYear <= recentCollapseYears;
    const auto historical = importance.find(polityId);
    const auto retained =
        historical != importance.end() &&
        (historical->second.longestSignificantYears >= 100.0 ||
         (recentlyDissolved && historical->second.lastRelevantYear &&
          state.year - *historical->second.lastRelevantYear <= 100));
    const bool ownsFinalProvince = currentPolities.contains(polityId);
    if (!ownsFinalProvince && !retained)
      continue;

    SimulationPolityExport polityExport;
    polityExport.polity = *polity;
    if (strength != state.polityStrengths.end())
      polityExport.strength = strength->second;
    for (const auto &[provinceId, province] : exported.provinces) {
      if (province.polityId != polityId)
        continue;
      polityExport.provinceIds.push_back(provinceId);
      if (province.regionId >= 0 &&
          std::find(polityExport.regionIds.begin(),
                    polityExport.regionIds.end(),
                    province.regionId) == polityExport.regionIds.end())
        polityExport.regionIds.push_back(province.regionId);
    }
    const auto [exportedPolity, inserted] =
        exported.polities.emplace(polityId, std::move(polityExport));
    if (inserted && ownsFinalProvince) {
      auto &formStrength =
          exported.governmentFormStrength[exportedPolity->second.polity
                                              .governmentForm];
      ++formStrength.polityCount;
      formStrength.population += exportedPolity->second.strength.population;
      formStrength.development += exportedPolity->second.strength.development;
      formStrength.score += exportedPolity->second.strength.score;
      auto &directionStrength =
          exported.politicalDirectionStrength[politicalDirection(
              exportedPolity->second.polity.governmentForm)];
      directionStrength.development +=
          exportedPolity->second.strength.development;
    }
  }
  double totalDirectionDevelopment = 0.0;
  for (const auto &[direction, strength] : exported.politicalDirectionStrength)
    totalDirectionDevelopment += strength.development;
  if (totalDirectionDevelopment > 0.0)
    for (auto &[direction, strength] : exported.politicalDirectionStrength)
      strength.share = strength.development / totalDirectionDevelopment;
}

void exportPolityStatistics(SimulationExport &exported) {
  for (auto &[polityId, polityExport] : exported.polities) {
    auto &statistics = polityExport.statistics;
    const auto cores = exported.cores.find(polityId);
    if (cores != exported.cores.end())
      statistics.coreProvinceCount = cores->second.regionIds.size();

    std::set<RegionId> coreRegionIds;
    if (cores != exported.cores.end())
      coreRegionIds.insert(cores->second.regionIds.begin(),
                           cores->second.regionIds.end());
    for (const auto regionId : polityExport.regionIds)
      if (!coreRegionIds.contains(regionId))
        ++statistics.nonCoreProvinceCount;

    const auto claims = exported.claims.find(polityId);
    if (claims != exported.claims.end())
      statistics.claimProvinceCount = claims->second.regionIds.size();
  }

  for (const auto &entry : exported.formables) {
    const auto &formable = entry.second;
    for (auto candidate : formable.candidateOwnerIds) {
      const auto owner = exported.polities.find(candidate);
      if (owner == exported.polities.end())
        continue;
      ++owner->second.statistics.formableCount;
      ++owner->second.statistics.formableCountsByRequiredProvinceCount
            [formable.requiredProvinceIds.size()];
    }
  }
}

} // namespace

SimulationExport SimulationExporter::exportFinalState(
    const State &state, const std::map<ProvinceId, RegionId> &provinceRegions,
    const SimulationPolityHistory &polityHistory, const EventStore &events,
    const std::vector<WarEvent> &wars,
    const std::map<ProvinceId, size_t> &provinceAreas,
    const Configuration &configuration) {
  SimulationExport exported;
  exported.year = state.year;
  exported.balance = diplomacy::assessConcentration(state, configuration,
                                                    state.year, provinceAreas)
                         .statistics;
  exported.cultures = state.cultures;
  exported.religions = state.religions;
  exported.wars = wars;
  exported.subjects = state.subjects;
  exported.alliances = state.alliances;
  exportActiveCivilizationLineages(exported, state);

  const auto metrics = calculateProvinceExportMetrics(state, provinceAreas);
  exportProvinceData(exported, state, provinceRegions, provinceAreas, metrics);
  exportHistoricalOwnership(exported, state, provinceRegions, polityHistory);
  exportSignificantPolities(
      exported, state,
      historicalImportance(state, events, provinceAreas, configuration));
  exportCoresAndClaims(exported, state, provinceRegions, events, polityHistory,
                       configuration);
  exportFormables(exported, state, provinceRegions, polityHistory);
  exportPolityStatistics(exported);
  return exported;
}

} // namespace Arda::Simulation
