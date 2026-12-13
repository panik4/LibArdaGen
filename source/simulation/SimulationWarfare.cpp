#include "simulation/SimulationWarfare.h"
#include "simulation/SimulationDevelopment.h"
#include "simulation/SimulationDiplomacy.h"
#include "simulation/SimulationHoldingGeography.h"
#include "simulation/SimulationState.h"
#include "simulation/SimulationTerritory.h"

#include "RandNum.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <span>
#include <tuple>

namespace Arda::Simulation::detail {
double countryCountWarMultiplier(size_t initialCount, size_t currentCount,
                                 size_t targetCount, double progress) {
  const auto initial = static_cast<double>(std::max<size_t>(1, initialCount));
  const auto target = static_cast<double>(std::max<size_t>(1, targetCount));
  const auto desired =
      initial * std::pow(target / initial, std::clamp(progress, 0.0, 1.0));
  const auto ratio = static_cast<double>(currentCount) / desired;
  const auto pressure = std::clamp((ratio - 1.2) / 0.2, 0.0, 1.0) -
                        std::clamp((0.8 - ratio) / 0.2, 0.0, 1.0);
  return 1.0 + (pressure >= 0.0 ? 3.0 : 0.5) * pressure;
}
} // namespace Arda::Simulation::detail

namespace Arda::Simulation::warfare {
namespace {

using MaritimeReachability = std::vector<std::vector<bool>>;
using PolityReachability = std::vector<std::vector<PolityId>>;

bool chance(double probability) {
  return probability > 0.0 && RandNum::getRandom<double>(1.0) < probability;
}

double
landWarRangeForYear(const Arda::Simulation::Year simulationYear,
                    const Arda::Simulation::Configuration &configuration) {
  const auto centuriesSinceStart = std::max(
      0.0,
      static_cast<double>(simulationYear - configuration.startYear) / 100.0);
  return std::min(configuration.warMaximumDistance,
                  configuration.initialLandWarRange *
                      std::pow(1.0 + configuration.landWarRangeGrowthPerCentury,
                               centuriesSinceStart));
}

PolityReachability buildPolityReachability(
    const detail::NormalizedInput &normalized, const State &state,
    std::span<const PolityId> activePolities, double maritimeRange, Year year) {
  // Rows follow activePolities; target values retain their original polity IDs.
  PolityReachability reachability(activePolities.size());
  std::vector<unsigned char> seen(state.polities.size(), 0);
  for (std::size_t index = 0; index < activePolities.size(); ++index) {
    const auto polityId = activePolities[index];
    auto &targets = reachability[index];
    for (const auto sourceId : state::coastalProvincesOf(state, polityId)) {
      if (sourceId < 0)
        continue;
      const auto *source = state::findProvince(state, sourceId);
      if (!source || state::integrationAt(*source, year) < 0.6)
        continue;
      const auto routes = normalized.seaRoutesFrom.find(sourceId);
      if (routes == normalized.seaRoutesFrom.end())
        continue;
      for (const auto &route : routes->second) {
        if (route.distance > maritimeRange)
          break;
        const auto *target = state::findProvince(state, route.provinceId);
        if (!target || target->owner < 0 ||
            static_cast<std::size_t>(target->owner) >= state.polities.size() ||
            seen[static_cast<std::size_t>(target->owner)] ||
            !state::coastalProvincesOf(state, target->owner)
                 .contains(route.provinceId))
          continue;
        seen[static_cast<std::size_t>(target->owner)] = 1;
        targets.push_back(target->owner);
      }
    }
    std::sort(targets.begin(), targets.end());
    for (const auto target : targets)
      seen[static_cast<std::size_t>(target)] = 0;
  }
  return reachability;
}

bool hasMaritimeWarConnectionOneWay(PolityId left, PolityId right,
                                    const State &state,
                                    const MaritimeReachability &reachability) {
  const auto &coastalSources =
      Arda::Simulation::state::coastalProvincesOf(state, left);
  const auto &coastalTargets =
      Arda::Simulation::state::coastalProvincesOf(state, right);
  for (const auto sourceId : coastalSources) {
    if (sourceId < 0 ||
        static_cast<std::size_t>(sourceId) >= reachability.size())
      continue;
    const auto &reachableTargets =
        reachability[static_cast<std::size_t>(sourceId)];
    for (const auto targetId : coastalTargets)
      if (targetId >= 0 &&
          static_cast<std::size_t>(targetId) < reachableTargets.size() &&
          reachableTargets[static_cast<std::size_t>(targetId)])
        return true;
  }
  return false;
}

struct BorderOwners {
  std::vector<PolityId> discoveryOrder;
  std::vector<PolityId> sorted;

  bool contains(PolityId polityId) const {
    return std::binary_search(sorted.begin(), sorted.end(), polityId);
  }
};

BorderOwners gatherBorders(PolityId attacker,
                           std::span<const ProvinceId> territory,
                           const detail::NormalizedInput &normalized,
                           const State &state) {
  BorderOwners borders;
  std::set<PolityId> seen;
  for (const auto provinceId : territory) {
    const auto neighbours = normalized.neighbours.find(provinceId);
    if (neighbours == normalized.neighbours.end())
      continue;
    for (const auto neighbourId : neighbours->second) {
      const auto *neighbour = state::findProvince(state, neighbourId);
      if (neighbour && neighbour->owner >= 0 && neighbour->owner != attacker &&
          static_cast<std::size_t>(neighbour->owner) < state.polities.size() &&
          seen.insert(neighbour->owner).second)
        borders.discoveryOrder.push_back(neighbour->owner);
    }
  }
  borders.sorted.assign(seen.begin(), seen.end());
  return borders;
}

struct ConnectivityScratch {
  std::vector<unsigned char> removed;
  std::vector<uint32_t> visited;
  std::vector<ProvinceId> touched, frontier, component, boundary;
  uint32_t generation = 0;
};

// Each connected piece being removed joined its surviving boundary neighbours.
// It creates a new split exactly when those neighbours cease to be connected.
// Search only as far as needed to connect the boundary, ignoring other
// holdings.
bool removalPreservesComponents(
    std::span<const ProvinceId> removed,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces, ConnectivityScratch &scratch) {
  for (auto id : scratch.touched)
    scratch.removed[id] = 0;
  scratch.removed.resize(provinces.size(), 0);
  scratch.visited.resize(provinces.size(), 0);
  scratch.touched.clear();
  for (auto id : removed) {
    if (id < 0 || static_cast<size_t>(id) >= provinces.size() ||
        !provinces[id].initialized)
      continue;
    scratch.removed[id] = 1;
    scratch.touched.push_back(id);
  }
  for (auto seed : scratch.touched) {
    if (scratch.removed[seed] != 1)
      continue;
    const auto owner = provinces[seed].owner;
    scratch.component = {seed};
    scratch.boundary.clear();
    scratch.removed[seed] = 2;
    while (!scratch.component.empty()) {
      const auto id = scratch.component.back();
      scratch.component.pop_back();
      const auto adjacent = neighbours.find(id);
      if (adjacent == neighbours.end())
        continue;
      for (auto next : adjacent->second) {
        if (next < 0 || static_cast<size_t>(next) >= provinces.size() ||
            !provinces[next].initialized || provinces[next].owner != owner)
          continue;
        if (!scratch.removed[next])
          scratch.boundary.push_back(next);
        else if (scratch.removed[next] == 1) {
          scratch.removed[next] = 2;
          scratch.component.push_back(next);
        }
      }
    }
    auto &boundary = scratch.boundary;
    std::sort(boundary.begin(), boundary.end());
    boundary.erase(std::unique(boundary.begin(), boundary.end()),
                   boundary.end());
    if (boundary.size() < 2)
      continue;
    if (++scratch.generation == 0) {
      std::fill(scratch.visited.begin(), scratch.visited.end(), 0);
      ++scratch.generation;
    }
    const auto generation = scratch.generation;
    scratch.frontier = {boundary.front()};
    scratch.visited[boundary.front()] = generation;
    size_t reached = 1;
    for (size_t head = 0;
         head < scratch.frontier.size() && reached < boundary.size(); ++head) {
      const auto adjacent = neighbours.find(scratch.frontier[head]);
      if (adjacent == neighbours.end())
        continue;
      for (auto next : adjacent->second) {
        if (next < 0 || static_cast<size_t>(next) >= provinces.size() ||
            !provinces[next].initialized || provinces[next].owner != owner ||
            scratch.removed[next] || scratch.visited[next] == generation)
          continue;
        scratch.visited[next] = generation;
        scratch.frontier.push_back(next);
        reached += std::binary_search(boundary.begin(), boundary.end(), next);
      }
    }
    if (reached != boundary.size())
      return false;
  }
  return true;
}

struct SettlementGraph {
  struct Unit {
    size_t provinceBegin, provinceCount;
    size_t neighbourBegin = 0, neighbourCount = 0;
  };
  std::vector<Unit> units;
  std::vector<ProvinceId> provinces;
  std::vector<size_t> neighbours, provinceUnit;

  std::span<const ProvinceId> provincesOf(const Unit &unit) const {
    return std::span(provinces).subspan(unit.provinceBegin, unit.provinceCount);
  }
  std::span<const size_t> neighboursOf(const Unit &unit) const {
    return std::span(neighbours)
        .subspan(unit.neighbourBegin, unit.neighbourCount);
  }
};

SettlementGraph buildSettlementGraph(bool regions,
                                     const detail::NormalizedInput &normalized,
                                     const State &state) {
  SettlementGraph graph;
  graph.provinceUnit.resize(state.provinces.size(),
                            std::numeric_limits<size_t>::max());
  graph.provinces.reserve(state.provinces.size());
  graph.units.reserve(regions ? normalized.regions.size()
                              : normalized.provinces.size());
  const auto append = [&](std::span<const ProvinceId> provinces) {
    const auto first = graph.provinces.size();
    for (auto id : provinces)
      if (state::findProvince(state, id)) {
        graph.provinceUnit[id] = graph.units.size();
        graph.provinces.push_back(id);
      }
    if (graph.provinces.size() != first)
      graph.units.push_back({first, graph.provinces.size() - first});
  };
  if (!regions) {
    for (ProvinceId id = 0;
         id < static_cast<ProvinceId>(state.provinces.size()); ++id)
      if (state::findProvince(state, id))
        append(std::span(&id, 1));
  } else if (!normalized.regions.empty()) {
    for (const auto &[region, provinces] : normalized.regions)
      append(provinces);
  } else {
    // Direct warfare callers may supply province-region mappings without
    // materializing the normalized region lists.
    std::map<RegionId, std::vector<ProvinceId>> grouped;
    for (ProvinceId id = 0;
         id < static_cast<ProvinceId>(state.provinces.size()); ++id)
      if (state::findProvince(state, id))
        grouped[normalized.provinceRegions.at(id)].push_back(id);
    for (const auto &[region, provinces] : grouped)
      append(provinces);
  }
  graph.neighbours.reserve(graph.units.size() * 4);
  for (size_t index = 0; index < graph.units.size(); ++index) {
    auto &unit = graph.units[index];
    const auto first = graph.neighbours.size();
    for (auto id : graph.provincesOf(unit)) {
      const auto found = normalized.neighbours.find(id);
      if (found == normalized.neighbours.end())
        continue;
      for (auto next : found->second)
        if (state::findProvince(state, next)) {
          const auto target = graph.provinceUnit[next];
          if (target != index && target != std::numeric_limits<size_t>::max())
            graph.neighbours.push_back(target);
        }
    }
    auto begin = graph.neighbours.begin() + first;
    std::sort(begin, graph.neighbours.end());
    graph.neighbours.erase(std::unique(begin, graph.neighbours.end()),
                           graph.neighbours.end());
    unit.neighbourBegin = first;
    unit.neighbourCount = graph.neighbours.size() - first;
  }
  return graph;
}

} // namespace

double
expansionTargetWeakness(PolityId attacker, PolityId defender,
                        const std::map<PolityId, PolityStrength> &strengths) {
  if (defender == NoPolity)
    return 1.0;
  const auto attackerIt = strengths.find(attacker);
  const auto defenderIt = strengths.find(defender);
  if (attackerIt == strengths.end() || defenderIt == strengths.end())
    return 0.0;
  const auto attackerScore = std::max(1.0, attackerIt->second.score);
  const auto defenderScore = std::max(0.0, defenderIt->second.score);
  return std::clamp(
      attackerScore / std::max(1.0, attackerScore + defenderScore), 0.0, 1.0);
}

bool acquisitionPreservesComponents(
    std::span<const ProvinceId> acquired, PolityId recipient, bool landing,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces) {
  std::set<ProvinceId> remaining(acquired.begin(), acquired.end());
  size_t detached = 0;
  while (!remaining.empty()) {
    std::vector<ProvinceId> component{*remaining.begin()};
    remaining.erase(component.front());
    bool attached = false;
    for (size_t head = 0; head < component.size(); ++head) {
      auto adjacent = neighbours.find(component[head]);
      if (adjacent == neighbours.end())
        continue;
      for (auto next : adjacent->second) {
        if (remaining.erase(next))
          component.push_back(next);
        if (next >= 0 && static_cast<size_t>(next) < provinces.size() &&
            provinces[next].initialized && provinces[next].owner == recipient)
          attached = true;
      }
    }
    if (!attached && (!landing || ++detached > 1))
      return false;
    // A landing establishes one connected holding, never scattered pieces.
    if (landing && !remaining.empty())
      return false;
  }
  return true;
}

std::optional<PolityId> consolidationOwner(
    std::span<const ProvinceId> region,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces,
    std::span<const PolityId> excluded) {
  std::map<PolityId, size_t> counts;
  for (auto id : region)
    if (provinces[id].initialized && provinces[id].owner >= 0)
      ++counts[provinces[id].owner];
  std::vector<std::pair<PolityId, size_t>> candidates(counts.begin(),
                                                      counts.end());
  std::sort(candidates.begin(), candidates.end(), [](auto a, auto b) {
    return a.second != b.second ? a.second > b.second : a.first < b.first;
  });
  for (auto [owner, count] : candidates) {
    if (std::find(excluded.begin(), excluded.end(), owner) != excluded.end())
      continue;
    std::vector<ProvinceId> acquired;
    for (auto id : region)
      if (provinces[id].initialized && provinces[id].owner != owner)
        acquired.push_back(id);
    if (acquisitionPreservesComponents(acquired, owner, false, neighbours,
                                       provinces) &&
        remainsContiguousAfterConquest(acquired, neighbours, provinces))
      return owner;
  }
  return {};
}

bool remainsContiguousAfterConquest(
    std::span<const ProvinceId> removedProvinces,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces) {
  ConnectivityScratch scratch;
  return removalPreservesComponents(removedProvinces, neighbours, provinces,
                                    scratch);
}

bool remainsContiguousAfterConquest(
    PolityId owner, ProvinceId removedProvince,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces) {
  if (removedProvince < 0 ||
      static_cast<size_t>(removedProvince) >= provinces.size() ||
      !provinces[removedProvince].initialized ||
      provinces[removedProvince].owner != owner)
    return true;
  ConnectivityScratch scratch;
  return removalPreservesComponents(std::span(&removedProvince, 1), neighbours,
                                    provinces, scratch);
}

double provinceCenterDistance(const ArdaProvince &left,
                              const ArdaProvince &right) {
  const auto dx = static_cast<double>(left.position.widthCenter -
                                      right.position.widthCenter);
  const auto dy = static_cast<double>(left.position.heightCenter -
                                      right.position.heightCenter);
  return std::sqrt(dx * dx + dy * dy);
}

struct CapitalProvinces {
  const ArdaProvince *left = nullptr;
  const ArdaProvince *right = nullptr;
};

CapitalProvinces findCapitalProvinces(PolityId left, PolityId right,
                                      const State &state) {
  const auto *leftPolity = state::findPolity(state, left);
  const auto *rightPolity = state::findPolity(state, right);
  if (!leftPolity || !rightPolity || !leftPolity->capital ||
      !rightPolity->capital)
    return {};

  return {leftPolity->capital.get(), rightPolity->capital.get()};
}

double polityDistance(PolityId left, PolityId right, const State &state) {
  const auto capitals = findCapitalProvinces(left, right, state);
  if (!capitals.left || !capitals.right)
    return std::numeric_limits<double>::max();

  return provinceCenterDistance(*capitals.left, *capitals.right);
}

double maritimeRangeForYear(const Year year,
                            const Configuration &configuration) {
  const auto initialMaritimeRange = Fwg::Cfg::Values().width * 0.01;
  if (year < configuration.maritimeExpansionStartYear)
    return 0.0;
  const auto centuriesSinceStart = std::max(
      0.0,
      static_cast<double>(year - configuration.maritimeExpansionStartYear) /
          100.0);
  return std::max(
      1.0, initialMaritimeRange *
               std::pow(1.0 + configuration.maritimeRangeGrowthPerCentury,
                        centuriesSinceStart));
}

bool hasMaritimeWarConnection(PolityId left, PolityId right, const State &state,
                              const MaritimeReachability &reachability) {
  return hasMaritimeWarConnectionOneWay(left, right, state, reachability);
}

bool capitalsShareLandMass(PolityId left, PolityId right, const State &state) {
  const auto *leftPolity = state::findPolity(state, left);
  const auto *rightPolity = state::findPolity(state, right);
  const auto *leftCapital =
      leftPolity ? state::findProvince(state, leftPolity->capitalProvince)
                 : nullptr;
  const auto *rightCapital =
      rightPolity ? state::findProvince(state, rightPolity->capitalProvince)
                  : nullptr;
  if (!leftCapital || !rightCapital || leftCapital->landMassID < 0 ||
      rightCapital->landMassID < 0)
    return false;

  return leftCapital->landMassID == rightCapital->landMassID;
}

struct NavalDiagnostics {
  size_t differentLandmassPairs = 0;
  size_t navalConnections = 0;
  size_t navalRangeFailures = 0;
  size_t missingLandMassData = 0;
  size_t navalDefenderSelections = 0;
};

struct CapitalCacheEntry {
  const ArdaProvince *province = nullptr;
  ProvinceId provinceId = -1;
  int landMassID = -1;
};

std::vector<CapitalCacheEntry>
buildCapitalCache(const State &state,
                  std::span<const PolityId> activePolities) {
  std::vector<CapitalCacheEntry> cache(state.polities.size());
  for (const auto polityId : activePolities) {
    const auto *polity = state::findPolity(state, polityId);
    if (!polity)
      continue;
    const auto *province = state::findProvince(state, polity->capitalProvince);
    if (!province || !polity->capital)
      continue;
    cache[static_cast<std::size_t>(polityId)] = {
        polity->capital.get(), polity->capitalProvince, province->landMassID};
  }
  return cache;
}

PolityId selectDefender(
    PolityId attackerId,
    const std::vector<std::vector<ProvinceId>> &territories,
    std::span<const PolityId> activePolities, const BorderOwners &borders,
    const std::vector<char> &committed, const Configuration &configuration,
    const detail::NormalizedInput &normalized, const State &state,
    Year nextYear, double landWarRange, double maritimeRange,
    std::span<const PolityId> maritimeTargets, bool navalChecksEnabled,
    bool &representativePairLogged, NavalDiagnostics &diagnostics,
    const std::vector<CapitalCacheEntry> &capitalCache,
    ProvinceId &selectedObjective, const geography::Distances &cores,
    territory::HomeCosts &homeCosts, const SettlementGraph &graph) {
  PolityId defenderId = NoPolity;
  std::vector<std::pair<PolityId, double>> candidates;
  std::map<PolityId, ProvinceId> objectives;
  std::map<ProvinceId, double> landingDistances;
  if (navalChecksEnabled && maritimeRange > 0) {
    for (auto port : state::coastalProvincesOf(state, attackerId)) {
      const auto *source = state::findProvince(state, port);
      if (!source || source->owner != attackerId || !source->coastal ||
          state::integrationAt(*source, nextYear) < 0.6)
        continue;
      const auto routes = normalized.seaRoutesFrom.find(port);
      if (routes == normalized.seaRoutesFrom.end())
        continue;
      for (const auto &route : routes->second) {
        if (route.distance > maritimeRange)
          break;
        const auto *target = state::findProvince(state, route.provinceId);
        if (!target || !target->coastal)
          continue;
        auto [it, inserted] =
            landingDistances.emplace(route.provinceId, route.distance);
        if (!inserted)
          it->second = std::min(it->second, route.distance);
      }
    }
  }
  const std::span<const PolityId> candidateIds =
      nextYear < configuration.maritimeExpansionStartYear
          ? std::span<const PolityId>(borders.discoveryOrder)
          : activePolities;

  for (const auto candidateId : candidateIds) {
    const auto &candidateTerritory =
        territories[static_cast<std::size_t>(candidateId)];
    if (candidateId == attackerId ||
        committed[static_cast<std::size_t>(candidateId)] ||
        candidateTerritory.empty())
      continue;
    const auto attackerOverlord = diplomacy::overlordOf(state, attackerId);
    const auto candidateOverlord = diplomacy::overlordOf(state, candidateId);
    if (diplomacy::allied(state, attackerId, candidateId) ||
        attackerOverlord == candidateId || candidateOverlord == attackerId ||
        (attackerOverlord != NoPolity && attackerOverlord == candidateOverlord))
      continue;
    if (attackerId < 0 || candidateId < 0 ||
        static_cast<std::size_t>(attackerId) >= capitalCache.size() ||
        static_cast<std::size_t>(candidateId) >= capitalCache.size())
      continue;
    const auto &attackerCapital =
        capitalCache[static_cast<std::size_t>(attackerId)];
    const auto &candidateCapital =
        capitalCache[static_cast<std::size_t>(candidateId)];
    if (!attackerCapital.province || !candidateCapital.province)
      continue;
    const bool capitalsHaveDifferentLandmasses =
        attackerCapital.landMassID >= 0 && candidateCapital.landMassID >= 0 &&
        attackerCapital.landMassID != candidateCapital.landMassID;
    const auto directLandBorder = borders.contains(candidateId);

    bool maritimeConnection = false;
    if (navalChecksEnabled && maritimeRange > 0.0) {
      maritimeConnection = std::binary_search(
          maritimeTargets.begin(), maritimeTargets.end(), candidateId);
    }
    if (configuration.enableWarfareDiagnostics && navalChecksEnabled &&
        capitalsHaveDifferentLandmasses && !representativePairLogged) {
      const auto *attackerPolity = state::findPolity(state, attackerId);
      const auto *candidatePolity = state::findPolity(state, candidateId);
      if (!attackerPolity || !candidatePolity)
        continue;
      const auto &coastalSources = state::coastalProvincesOf(state, attackerId);
      const auto ownedCoastalSources = coastalSources.size();
      size_t ownedSourceRoutes = 0;
      double shortestOwnedRoute = std::numeric_limits<double>::max();
      for (const auto sourceId : coastalSources) {
        const auto routes = normalized.seaRoutesFrom.find(sourceId);
        if (routes == normalized.seaRoutesFrom.end())
          continue;
        ownedSourceRoutes += routes->second.size();
        for (const auto &route : routes->second)
          shortestOwnedRoute = std::min(shortestOwnedRoute, route.distance);
      }
      std::ostringstream message;
      message << "Naval representative pair in " << nextYear
              << ": attacker=" << attackerId << " defender=" << candidateId
              << " attackerCapital=" << attackerPolity->capitalProvince
              << " defenderCapital=" << candidatePolity->capitalProvince
              << " attackerLandMass=" << attackerCapital.landMassID
              << " defenderLandMass=" << candidateCapital.landMassID
              << " ownedCoastalSources=" << ownedCoastalSources
              << " ownedSourceRoutes=" << ownedSourceRoutes
              << " shortestOwnedRoute="
              << (ownedSourceRoutes == 0 ? 0.0 : shortestOwnedRoute)
              << " maritimeConnection="
              << (maritimeConnection ? "true" : "false");
      Fwg::Utils::Logging::logLine(message.str());
      representativePairLogged = true;
    }
    if (configuration.enableWarfareDiagnostics && navalChecksEnabled &&
        capitalsHaveDifferentLandmasses && !directLandBorder) {
      ++diagnostics.differentLandmassPairs;
      if (maritimeConnection)
        ++diagnostics.navalConnections;
      else
        ++diagnostics.navalRangeFailures;
    } else if (configuration.enableWarfareDiagnostics && navalChecksEnabled &&
               (attackerCapital.landMassID < 0 ||
                candidateCapital.landMassID < 0)) {
      ++diagnostics.missingLandMassData;
    }
    const auto geographicallyReachable =
        navalChecksEnabled ? (directLandBorder || maritimeConnection)
                           : directLandBorder;
    if (geographicallyReachable) {
      double bestScore = -1.0;
      ProvinceId best = -1;
      for (auto id : candidateTerritory) {
        double distance = std::numeric_limits<double>::infinity();
        double contact = 0, edges = 0;
        const auto adjacent = normalized.neighbours.find(id);
        if (adjacent != normalized.neighbours.end())
          for (auto next : adjacent->second) {
            ++edges;
            const auto found = cores.find(next);
            if (found != cores.end()) {
              ++contact;
              distance = std::min(
                  distance, found->second + geography::edge(next, id, state));
            }
          }
        double score = geography::cohesion(distance, landWarRange,
                                           edges ? contact / edges : 0.0);
        double seaObjectiveDistance = std::numeric_limits<double>::infinity();
        if (!directLandBorder && maritimeConnection) {
          const auto landing = landingDistances.find(id);
          if (landing != landingDistances.end()) {
            seaObjectiveDistance = landing->second;
            score = std::max(score, std::exp(-landing->second /
                                             std::max(1.0, maritimeRange)) *
                                        0.25);
          }
        }
        if (contact == 0 && score <= 0.0)
          continue;
        auto bundle = graph.provincesOf(graph.units[graph.provinceUnit[id]]);
        const std::vector<ProvinceId> individual{id};
        if (std::any_of(bundle.begin(), bundle.end(), [&](auto province) {
              const auto owner = state.provinces[province].owner;
              return owner != attackerId && owner != candidateId;
            }))
          bundle = individual;
        const auto acquisitionCost =
            contact > 0
                ? 1.0 + distance / std::max(1.0, landWarRange) + 1.0 -
                      contact / std::max(1.0, edges)
                : 1.5 + seaObjectiveDistance / std::max(1.0, maritimeRange);
        double factor;
        if (!directLandBorder &&
            std::all_of(bundle.begin(), bundle.end(), [&](auto province) {
              return state.provinces[province].owner == candidateId;
            })) {
          auto &cached = homeCosts.remoteFactors[candidateId];
          const auto unit = graph.provinceUnit[id];
          const auto found = cached.find(unit);
          factor = found == cached.end()
                       ? cached
                             .emplace(unit, territory::concessionFactor(
                                                bundle, attackerId, nextYear,
                                                landWarRange, maritimeRange,
                                                state, normalized, &homeCosts))
                             .first->second
                       : found->second;
        } else
          factor = territory::concessionFactor(bundle, attackerId, nextYear,
                                               landWarRange, maritimeRange,
                                               state, normalized, &homeCosts);
        const auto reclaim = territory::reconquestStrength(
            bundle, attackerId, nextYear, state, normalized);
        score *= 1.0 + 8.0 * reclaim;
        score /= territory::concessionCost(acquisitionCost, factor, reclaim);
        if (score > bestScore && (contact > 0 || score > 0)) {
          bestScore = score;
          best = id;
        }
      }
      if (best >= 0) {
        objectives[candidateId] = best;
        candidates.emplace_back(candidateId, (10.0 * directLandBorder + 1.0) *
                                                 std::max(1e-12, bestScore));
      }
    }
  }
  if (!candidates.empty()) {
    const auto totalWeight =
        std::accumulate(candidates.begin(), candidates.end(), 0.0,
                        [](double total, const auto &candidate) {
                          return total + candidate.second;
                        });
    auto selection = RandNum::getRandom<double>(totalWeight);
    for (const auto &[candidateId, weight] : candidates) {
      if (selection < weight) {
        defenderId = candidateId;
        selectedObjective = objectives.at(candidateId);
        break;
      }
      selection -= weight;
    }
  }
  return defenderId;
}

// One objective and fixed ownership for the lifetime of a campaign. Diplomatic
// events during alliance formation do not change these travel costs.
struct CampaignSupport {
  const State &state;
  const detail::NormalizedInput &normalized;
  Year year;
  double landRange, maritimeRange;
  ProvinceId objective;
  std::map<PolityId, geography::Distances> distances;

  const geography::Distances &get(PolityId owner) {
    const auto found = distances.find(owner);
    if (found != distances.end())
      return found->second;
    return distances
        .emplace(owner, geography::support(owner, objective, year, landRange,
                                           maritimeRange, state, normalized))
        .first->second;
  }
};

void formAlliances(PolityId attackerId, PolityId defenderId,
                   const std::vector<std::vector<ProvinceId>> &territories,
                   std::vector<char> &committed,
                   const Configuration &configuration, State &state, Year year,
                   const detail::AppendEvent &append, CampaignSupport &support,
                   std::vector<PolityId> &attackers,
                   std::vector<PolityId> &defenders) {
  attackers = {attackerId};
  defenders = {defenderId};
  committed[attackerId] = true;
  committed[defenderId] = true;
  const auto reachable = [&](PolityId candidate, PolityId) {
    return !support.get(candidate).empty();
  };
  const auto available = [&](PolityId id) {
    return id >= 0 && static_cast<size_t>(id) < territories.size() &&
           !committed[static_cast<size_t>(id)] && !territories[id].empty();
  };
  const auto addOverlord = [&](PolityId subject, std::vector<PolityId> &side) {
    const auto overlord = diplomacy::overlordOf(state, subject);
    if (available(overlord) && reachable(overlord, subject)) {
      side.push_back(overlord);
      committed[overlord] = true;
    }
  };
  addOverlord(defenderId, defenders);
  addOverlord(attackerId, attackers);
  const auto addAllies = [&](PolityId principal, bool defensive,
                             std::vector<PolityId> &side) {
    std::vector<std::pair<PolityId, double>> candidates;
    for (const auto &[pair, relation] : state.alliances) {
      if (pair.first == principal)
        candidates.emplace_back(pair.second, relation.commitment);
      else if (pair.second == principal)
        candidates.emplace_back(pair.first, relation.commitment);
    }
    for (const auto &[candidate, commitment] : candidates) {
      if (side.size() >= configuration.maximumWarAllianceMembers ||
          !available(candidate) || !reachable(candidate, principal))
        continue;
      const auto participation = commitment * (defensive ? 1.0 : 0.5);
      const bool accepts = chance(participation);
      Event update{year, EventType::SetAlliance};
      update.polityId = principal;
      update.previousPolityId = candidate;
      update.value =
          accepts ? std::min(1.0, commitment + 0.05) : commitment - 0.3;
      if (update.value < 0.25)
        update.value = -1.0;
      update.description = accepts ? "alliance honoured" : "alliance refused";
      append(std::move(update));
      if (accepts) {
        side.push_back(candidate);
        committed[candidate] = true;
      }
    }
  };
  addAllies(defenderId, true, defenders);
  addAllies(attackerId, false, attackers);
}

double
sideStrength(const State &state, CampaignSupport &support,
             const std::vector<PolityId> &side,
             const std::vector<std::vector<ProvinceId>> &territories, Year year,
             std::span<const detail::AdministrationAssessment> administration,
             std::span<const double> resources, bool naval = false) {
  return std::accumulate(
      side.begin(), side.end(), 0.0, [&](double total, PolityId polityId) {
        const auto strength = state.polityStrengths.find(polityId);
        const auto *polity = state::findPolity(state, polityId);
        double raw = 0.0, projected = 0.0;
        const auto &costs = support.get(polityId);
        for (const auto id : territories.at(polityId)) {
          const auto &province = state.provinces[id];
          const auto value =
              province.population * 0.01 + province.development * 10.0;
          const auto cost = costs.find(id);
          const auto reach =
              cost == costs.end() ? 0.0 : std::exp(-cost->second);
          raw += value;
          projected += value * reach *
                       (0.25 + 0.75 * state::integrationAt(province, year));
        }
        const auto factor = raw > 0.0 ? projected / raw : 1.0;
        const auto efficiency =
            polityId >= 0 &&
                    static_cast<size_t>(polityId) < administration.size()
                ? administration[static_cast<size_t>(polityId)].efficiency()
                : 1.0;
        const auto quality =
            polity
                ? (0.9 + 0.2 * std::clamp(polity->armyTradition, 0.0, 1.0)) *
                      (0.75 + 0.25 * std::clamp(polity->stability, 0.0, 1.0)) *
                      (naval ? 0.75 + 0.5 * std::clamp(polity->navyTradition,
                                                       0.0, 1.0)
                             : 1.0)
                : 1.0;
        return total +
               (strength == state.polityStrengths.end()
                    ? 0.0
                    : resources[static_cast<size_t>(polityId)] * factor *
                          efficiency * quality *
                          (polity ? state::readinessAt(*polity, year) : 1.0));
      });
}

void settleTransfers(
    Year nextYear, const Configuration &configuration,
    const detail::NormalizedInput &normalized, const State &state,
    const std::vector<std::vector<ProvinceId>> &territories,
    const std::vector<PolityId> &winners,
    const std::vector<PolityId> &inputLosers, int warId, double maritimeRange,
    const detail::AppendEvent &append, const EventStore &events, WarEvent &war,
    ConnectivityScratch &connectivity, const SettlementGraph &graph,
    std::span<const double> concentration, ProvinceId objective,
    PolityId assessedOwner, geography::Distances &assessment,
    territory::HomeCosts &homeCosts) {
  auto losers = inputLosers;
  std::set<PolityId> handledSmall;
  std::set<size_t> available;
  for (auto owner : losers)
    for (auto id : territories.at(owner))
      if (state.provinces[id].owner == owner)
        available.insert(graph.provinceUnit[id]);
  const auto loserCap = available.empty()
                            ? size_t{0}
                            : std::max<size_t>(1, (available.size() + 4) / 5);
  const auto budget =
      std::min(std::max<size_t>(1, graph.units.size() / 100), loserCap);
  const auto winnerPower = std::max(war.attackerPower, war.defenderPower);
  const auto loserPower = std::min(war.attackerPower, war.defenderPower);
  const auto decisiveness =
      winnerPower > 0.0
          ? std::clamp((winnerPower / std::max(1e-9, loserPower) - 1.0) / 2.0,
                       0.0, 1.0)
          : 0.0;
  const auto expectedUnits = static_cast<double>(budget) * decisiveness;
  size_t settlementUnits = static_cast<size_t>(expectedUnits);
  if (chance(expectedUnits - settlementUnits))
    ++settlementUnits;
  double capacity = 2.5 * static_cast<double>(settlementUnits);
  struct Front {
    bool started = false;
    std::map<size_t, size_t> depth;
  };
  std::map<PolityId, Front> fronts;
  auto recipients = winners;
  std::erase_if(recipients, [&](PolityId recipient) {
    const auto pressure = concentration[static_cast<size_t>(recipient)];
    return pressure > 0.0 && !chance(1.0 / (1.0 + pressure * pressure));
  });
  std::sort(recipients.begin(), recipients.end(), [&](auto left, auto right) {
    const auto score = [&](auto owner) {
      const auto found = state.polityStrengths.find(owner);
      return found == state.polityStrengths.end() ? 0.0 : found->second.score;
    };
    return score(left) != score(right) ? score(left) > score(right)
                                       : left < right;
  });
  for (auto owner : recipients)
    fronts.emplace(owner, Front{});
  std::map<PolityId, geography::Distances> coreDistances;
  for (auto owner : recipients)
    coreDistances.emplace(
        owner, owner == assessedOwner
                   ? std::move(assessment)
                   : geography::assess(owner, nextYear, state, normalized,
                                       territories.at(owner)));
  const auto landRange = landWarRangeForYear(nextYear, configuration);
  // Small donors negotiate a whole bundle: intermediate cuts need not be legal.
  const auto finalCapacity =
      development::polityCapacityAt(configuration, configuration.targetYear);
  const auto progress =
      std::clamp(development::polityCapacityAt(configuration, nextYear) /
                     std::max(1e-9, finalCapacity),
                 0.0, 1.0);
  const auto threshold = static_cast<size_t>(std::max(
      1.0,
      std::ceil((nextYear >= configuration.regionOwnershipYear ? 5.0 : 20.0) *
                progress)));
  size_t smallLandings = 0;
  for (const auto donor : losers) {
    std::set<size_t> donorUnits;
    for (auto id : territories.at(donor))
      if (state.provinces[id].owner == donor)
        donorUnits.insert(graph.provinceUnit[id]);
    if (donorUnits.empty() || donorUnits.size() > threshold)
      continue;
    const auto allowance = static_cast<size_t>(
        std::ceil(donorUnits.size() * (0.5 + 0.5 * decisiveness)));
    std::vector<ProvinceId> selected;
    bool selectedLanding = false;
    PolityId selectedRecipient = NoPolity;
    size_t selectedUnits = 0;
    double selectedCost = std::numeric_limits<double>::infinity();
    for (const auto recipient : recipients) {
      geography::Distances donorPaths;
      for (auto id : territories.at(donor))
        for (auto next : normalized.neighbours.at(id)) {
          auto entry = coreDistances.at(recipient).find(next);
          if (entry != coreDistances.at(recipient).end()) {
            const auto distance =
                entry->second + geography::edge(next, id, state);
            auto [it, added] = donorPaths.emplace(id, distance);
            if (!added)
              it->second = std::min(it->second, distance);
          }
        }
      geography::spread(donorPaths, donor, 1.0, state, normalized);
      std::set<std::vector<size_t>> seen;
      const auto consider = [&](const std::set<size_t> &bundle) {
        if (bundle.empty() || bundle.size() > allowance)
          return;
        const std::vector<size_t> key(bundle.begin(), bundle.end());
        if (!seen.insert(key).second)
          return;
        std::vector<ProvinceId> removed;
        for (auto unit : bundle)
          for (auto id : graph.provincesOf(graph.units[unit])) {
            if (state.provinces[id].owner != donor)
              return;
            removed.push_back(id);
          }
        bool contact = false;
        for (auto id : removed)
          for (auto next : normalized.neighbours.at(id))
            contact |= state.provinces[next].owner == recipient;
        const bool landing = !contact;
        double seaDistance = std::numeric_limits<double>::infinity();
        if (landing &&
            smallLandings < configuration.maximumWarMaritimeTransfers)
          for (auto id : removed) {
            const auto routes = normalized.seaRoutesTo.find(id);
            if (!state.provinces[id].coastal ||
                routes == normalized.seaRoutesTo.end())
              continue;
            for (const auto &route : routes->second) {
              const auto &source = state.provinces[route.provinceId];
              if (source.owner == recipient && source.coastal &&
                  state::integrationAt(source, nextYear) >= 0.6 &&
                  route.distance <= maritimeRange)
                seaDistance = std::min(seaDistance, route.distance);
            }
          }
        if ((landing && !std::isfinite(seaDistance)) ||
            !acquisitionPreservesComponents(removed, recipient, landing,
                                            normalized.neighbours,
                                            state.provinces) ||
            !removalPreservesComponents(removed, normalized.neighbours,
                                        state.provinces, connectivity) ||
            !territory::supportedTransfer(removed, recipient, nextYear,
                                          maritimeRange, state, normalized,
                                          territories))
          return;
        double geographicCost =
            landing ? removed.size() *
                          (0.5 + seaDistance / std::max(1.0, maritimeRange))
                    : 0;
        for (auto id : removed) {
          auto distance = donorPaths.find(id);
          geographicCost +=
              1.0 + (distance == donorPaths.end()
                         ? 1.0
                         : distance->second / std::max(1.0, landRange));
        }
        const auto cost =
            bundle.size() *
            territory::concessionCost(
                geographicCost / removed.size(),
                territory::concessionFactor(removed, recipient, nextYear,
                                            landRange, maritimeRange, state,
                                            normalized, &homeCosts),
                territory::reconquestStrength(removed, recipient, nextYear,
                                              state, normalized));
        if (cost > 2.5 * allowance)
          return;
        if (bundle.size() > selectedUnits ||
            (bundle.size() == selectedUnits && cost < selectedCost)) {
          selected = std::move(removed);
          selectedUnits = bundle.size();
          selectedCost = cost;
          selectedRecipient = recipient;
          selectedLanding = landing;
        }
      };
      for (auto seed : donorUnits) {
        std::set<size_t> bundle{seed};
        while (bundle.size() <= allowance) {
          consider(bundle);
          // Completing a cut by taking all but one surviving component can
          // preserve a coherent remnant where the cut alone would fail.
          auto remaining = donorUnits;
          for (auto unit : bundle)
            remaining.erase(unit);
          while (!remaining.empty()) {
            std::set<size_t> component{*remaining.begin()};
            std::vector<size_t> queue{*remaining.begin()};
            remaining.erase(queue.front());
            for (size_t head = 0; head < queue.size(); ++head)
              for (auto next : graph.neighboursOf(graph.units[queue[head]]))
                if (remaining.erase(next)) {
                  component.insert(next);
                  queue.push_back(next);
                }
            auto completed = donorUnits;
            for (auto unit : component)
              completed.erase(unit);
            consider(completed);
          }
          size_t nextUnit = graph.units.size();
          for (auto unit : bundle)
            for (auto next : graph.neighboursOf(graph.units[unit]))
              if (donorUnits.contains(next) && !bundle.contains(next)) {
                const auto distanceOf = [&](size_t unitIndex) {
                  double value = std::numeric_limits<double>::infinity();
                  for (auto id : graph.provincesOf(graph.units[unitIndex])) {
                    const auto found = donorPaths.find(id);
                    if (found != donorPaths.end())
                      value = std::min(value, found->second);
                  }
                  return value;
                };
                if (nextUnit == graph.units.size() ||
                    std::pair{distanceOf(next), next} <
                        std::pair{distanceOf(nextUnit), nextUnit})
                  nextUnit = next;
              }
          if (nextUnit == graph.units.size())
            break;
          bundle.insert(nextUnit);
        }
      }
      consider(donorUnits);
    }
    if (configuration.enableWarfareDiagnostics)
      Fwg::Utils::Logging::logLine(
          "Small-donor settlement: donor=", donor, " units=", donorUnits.size(),
          " allowance=", allowance, " transferred=", selectedUnits,
          " cost=", selectedCost,
          selected.empty() ? " (no legal affordable bundle)" : "");
    smallLandings += selectedLanding;
    for (auto id : selected) {
      const auto &province = state.provinces[id];
      Event transfer{nextYear,
                     EventType::TransferProvince,
                     id,
                     normalized.provinceRegions.at(id),
                     selectedRecipient,
                     donor,
                     -1,
                     NoReligion,
                     0.0,
                     0.0,
                     "war small-polity settlement"};
      transfer.warId = warId;
      transfer.overseas = selectedLanding;
      transfer.colony = province.colony;
      war.transferEventIndices.push_back(events.size());
      --homeCosts.counts[donor];
      ++homeCosts.counts[selectedRecipient];
      append(std::move(transfer));
    }
    homeCosts.distances.erase(donor);
    homeCosts.remoteFactors.erase(donor);
    if (selectedRecipient != NoPolity) {
      homeCosts.distances.erase(selectedRecipient);
      homeCosts.remoteFactors.erase(selectedRecipient);
      const auto current = state::territoriesByPolity(state);
      coreDistances[selectedRecipient] =
          geography::assess(selectedRecipient, nextYear, state, normalized,
                            current.at(selectedRecipient));
    }
    for (auto unit : donorUnits)
      available.erase(unit);
  }
  std::erase_if(losers,
                [&](PolityId owner) { return handledSmall.contains(owner); });
  if (losers.empty())
    return;
  const auto losing = [&](PolityId owner) {
    return std::find(losers.begin(), losers.end(), owner) != losers.end();
  };
  struct Candidate {
    size_t unit, depth;
    PolityId recipient;
    bool landing;
    double fraction, distance, cost;
    size_t foreign;
  };
  const auto rank = [](const Candidate &c) {
    return std::tuple{c.landing, -c.fraction, c.depth, c.foreign, c.distance};
  };
  std::set<std::pair<size_t, PolityId>> rejected;
  std::map<PolityId, std::vector<ProvinceId>> received;
  size_t acquired = 0, landings = smallLandings;
  while (acquired < settlementUnits) {
    std::vector<Candidate> best;
    // Started recipients only visit the expanding frontier. Before anchoring,
    // candidates are the losing side's currently available settlement units.
    std::set<size_t> considered;
    bool unstarted = false;
    for (const auto &[owner, front] : fronts) {
      unstarted |= !front.started;
      for (const auto &[unit, depth] : front.depth)
        if (available.contains(unit))
          considered.insert(unit);
    }
    if (unstarted) {
      const auto unit = graph.provinceUnit[objective];
      if (available.contains(unit))
        considered.insert(unit);
      else
        for (auto next : graph.neighboursOf(graph.units[unit]))
          if (available.contains(next))
            considered.insert(next);
    }
    for (auto unit : considered) {
      const auto &target = graph.units[unit];
      std::optional<Candidate> chosen;
      for (auto recipient : recipients) {
        auto &front = fronts.at(recipient);
        if (rejected.contains({unit, recipient}) ||
            (front.started && !front.depth.contains(unit)))
          continue;
        bool eligible = true, hasLoser = false, ownsPart = false;
        for (auto id : graph.provincesOf(target)) {
          const auto owner = state.provinces[id].owner;
          if (owner != recipient && !losing(owner))
            eligible = false;
          hasLoser |= losing(owner);
          ownsPart |= owner == recipient;
        }
        if (!eligible || !hasLoser)
          continue;
        size_t owned = 0, foreign = 0;
        for (auto neighbourUnit : graph.neighboursOf(target)) {
          bool recipientOwned = false, foreignOwned = false;
          for (auto id : graph.provincesOf(graph.units[neighbourUnit])) {
            recipientOwned |= state.provinces[id].owner == recipient;
            foreignOwned |= state.provinces[id].owner != recipient;
          }
          owned += recipientOwned;
          foreign += foreignOwned;
        }
        const bool landing = owned == 0 && !ownsPart;
        if (landing && (front.started ||
                        landings >= configuration.maximumWarMaritimeTransfers ||
                        maritimeRange <= 0.0))
          continue;
        double distance = 0.0;
        if (!landing) {
          distance = std::numeric_limits<double>::infinity();
          for (auto id : graph.provincesOf(target)) {
            const auto own = coreDistances.at(recipient).find(id);
            if (own != coreDistances.at(recipient).end())
              distance = std::min(distance, own->second);
            const auto adjacent = normalized.neighbours.find(id);
            if (adjacent == normalized.neighbours.end())
              continue;
            for (auto next : adjacent->second) {
              const auto found = coreDistances.at(recipient).find(next);
              if (found != coreDistances.at(recipient).end())
                distance = std::min(
                    distance, found->second + geography::edge(next, id, state));
            }
          }
        }
        if (landing) {
          distance = std::numeric_limits<double>::max();
          for (auto id : graph.provincesOf(target)) {
            const auto &destination = state.provinces[id];
            if (!destination.coastal)
              continue;
            const auto routes = normalized.seaRoutesTo.find(id);
            if (routes == normalized.seaRoutesTo.end())
              continue;
            for (const auto &route : routes->second) {
              if (route.distance > maritimeRange || route.distance >= distance)
                break;
              const auto *source = state::findProvince(state, route.provinceId);
              if (source && source->owner == recipient && source->coastal &&
                  state::integrationAt(*source, nextYear) >= 0.6) {
                distance = route.distance;
                break;
              }
            }
          }
          if (distance == std::numeric_limits<double>::max())
            continue;
        }
        const auto contact =
            static_cast<double>(owned) /
            std::max<size_t>(1, graph.neighboursOf(target).size());
        const auto reclaim = territory::reconquestStrength(
            graph.provincesOf(target), recipient, nextYear, state, normalized);
        const auto cost = territory::concessionCost(
            1.0 +
                distance / std::max(1.0, landing ? maritimeRange : landRange) +
                (landing ? 0.5 : 1.0 - contact),
            territory::concessionFactor(graph.provincesOf(target), recipient,
                                        nextYear, landRange, maritimeRange,
                                        state, normalized, &homeCosts),
            reclaim);
        if (cost > capacity && acquired > 0)
          continue;
        Candidate candidate{
            unit,
            front.started ? front.depth.at(unit) : 0,
            recipient,
            landing,
            (1.0 + 8.0 * reclaim) *
                geography::cohesion(
                    landing ? 0.0 : distance, landRange,
                    static_cast<double>(owned) /
                        std::max<size_t>(1, graph.neighboursOf(target).size())),
            distance,
            cost,
            foreign};
        // A recipient with a land frontier takes precedence over any landing;
        // within each category the strongest eligible winner receives the unit.
        if (!chosen || (chosen->landing && !landing))
          chosen = candidate;
        if (!landing)
          break;
      }
      if (!chosen)
        continue;
      if (best.empty() || rank(*chosen) < rank(best.front()))
        best = {*chosen};
      else if (rank(*chosen) == rank(best.front()))
        best.push_back(*chosen);
    }
    if (best.empty() && (acquired > 0 || recipients.empty()))
      break;
    const auto candidate =
        best.empty() ? Candidate{graph.provinceUnit[objective],
                                 0,
                                 recipients.front(),
                                 false,
                                 0.0,
                                 0.0,
                                 std::numeric_limits<double>::infinity(),
                                 0}
        : best.size() == 1
            ? best.front()
            : best[RandNum::getRandom<int>(static_cast<int>(best.size()) - 1)];
    if (acquired == 0 && !losers.empty()) {
      const auto donor = losers.front();
      const auto recipient = candidate.recipient;
      std::vector<ProvinceId> offer;
      double offerRate =
          candidate.cost /
          (1.0 + 8.0 * territory::reconquestStrength(
                           graph.provincesOf(graph.units[candidate.unit]),
                           recipient, nextYear, state, normalized));
      const auto recipientHoldings =
          territory::holdings(recipient, territories.at(recipient), nextYear,
                              maritimeRange, state, normalized);
      std::set<ProvinceId> homePorts;
      for (const auto &h : recipientHoldings)
        if (h.home)
          for (auto id : h.provinces)
            if (state.provinces[id].coastal &&
                state::integrationAt(state.provinces[id], nextYear) >= 0.6)
              homePorts.insert(id);
      for (const auto &h :
           territory::holdings(donor, territories.at(donor), nextYear,
                               maritimeRange, state, normalized)) {
        if (h.home)
          continue;
        const std::set<ProvinceId> members(h.provinces.begin(),
                                           h.provinces.end());
        std::set<size_t> units;
        bool whole = true;
        for (auto id : h.provinces)
          units.insert(graph.provinceUnit[id]);
        if (units.size() > settlementUnits)
          continue;
        for (auto unit : units)
          for (auto id : graph.provincesOf(graph.units[unit]))
            if (!members.contains(id))
              whole = false;
        if (!whole)
          continue;
        geography::Distances paths;
        double contacts = 0, edges = 0;
        for (auto id : h.provinces)
          for (auto next : normalized.neighbours.at(id)) {
            if (members.contains(next))
              continue;
            ++edges;
            const auto found = coreDistances.at(recipient).find(next);
            if (found != coreDistances.at(recipient).end()) {
              ++contacts;
              const auto value =
                  found->second + geography::edge(next, id, state);
              auto [it, inserted] = paths.emplace(id, value);
              if (!inserted)
                it->second = std::min(it->second, value);
            }
          }
        const bool landing = paths.empty();
        double seaDistance = std::numeric_limits<double>::infinity();
        ProvinceId landingProvince = -1;
        if (landing) {
          if (configuration.maximumWarMaritimeTransfers == 0 ||
              maritimeRange <= 0)
            continue;
          for (auto port : homePorts) {
            auto routes = normalized.seaRoutesFrom.find(port);
            if (routes == normalized.seaRoutesFrom.end())
              continue;
            for (const auto &route : routes->second) {
              if (route.distance > maritimeRange)
                break;
              if (route.distance < seaDistance &&
                  members.contains(route.provinceId) &&
                  state.provinces[route.provinceId].coastal) {
                seaDistance = route.distance;
                landingProvince = route.provinceId;
              }
            }
          }
          if (landingProvince < 0)
            continue;
          paths[landingProvince] = 0.0;
        }
        geography::spread(paths, donor, 1.0, state, normalized);
        double price = 0;
        for (auto unit : units) {
          double distance = 0;
          for (auto id : graph.provincesOf(graph.units[unit]))
            distance += paths.at(id);
          price += 1.0 +
                   distance / graph.units[unit].provinceCount /
                       std::max(1.0, landRange) +
                   (landing ? 0.5 + seaDistance / std::max(1.0, maritimeRange)
                            : 1.0 - contacts / std::max(1.0, edges));
        }
        const auto reclaim = territory::reconquestStrength(
            h.provinces, recipient, nextYear, state, normalized);
        price = units.size() *
                territory::concessionCost(price / units.size(),
                                          territory::concessionFactor(
                                              h.provinces, recipient, nextYear,
                                              landRange, maritimeRange, state,
                                              normalized, &homeCosts),
                                          reclaim);
        const auto priorityRate = price / units.size() / (1.0 + 8.0 * reclaim);
        if (price > capacity || priorityRate >= offerRate)
          continue;
        if (!acquisitionPreservesComponents(h.provinces, recipient, landing,
                                            normalized.neighbours,
                                            state.provinces) ||
            !removalPreservesComponents(h.provinces, normalized.neighbours,
                                        state.provinces, connectivity) ||
            !territory::supportedTransfer(h.provinces, recipient, nextYear,
                                          maritimeRange, state, normalized,
                                          territories))
          continue;
        offer = h.provinces;
        offerRate = priorityRate;
      }
      if (!offer.empty()) {
        const auto *home = state::findProvince(
            state, state.polities[recipient].capitalProvince);
        for (auto id : offer) {
          const auto &province = state.provinces[id];
          Event transfer{nextYear,
                         EventType::TransferProvince,
                         id,
                         normalized.provinceRegions.at(id),
                         recipient,
                         province.owner,
                         -1,
                         NoReligion,
                         0.0,
                         0.0,
                         "negotiated detached holding"};
          transfer.warId = warId;
          transfer.overseas = home && home->landMassID != province.landMassID;
          transfer.colony = province.colony;
          war.transferEventIndices.push_back(events.size());
          --homeCosts.counts[province.owner];
          ++homeCosts.counts[recipient];
          append(std::move(transfer));
        }
        homeCosts.distances.erase(donor);
        homeCosts.distances.erase(recipient);
        homeCosts.remoteFactors.erase(donor);
        homeCosts.remoteFactors.erase(recipient);
        return;
      }
    }
    if (best.empty())
      break;
    if (candidate.cost > capacity) {
      rejected.emplace(candidate.unit, candidate.recipient);
      continue;
    }
    std::vector<ProvinceId> removed;
    for (auto id : graph.provincesOf(graph.units[candidate.unit]))
      if (state.provinces[id].owner != candidate.recipient)
        removed.push_back(id);
    if (!acquisitionPreservesComponents(
            removed, candidate.recipient, candidate.landing,
            normalized.neighbours, state.provinces) ||
        !territory::supportedTransfer(
            removed, candidate.recipient, nextYear, maritimeRange, state,
            normalized, territories, received[candidate.recipient]) ||
        !removalPreservesComponents(removed, normalized.neighbours,
                                    state.provinces, connectivity)) {
      rejected.emplace(candidate.unit, candidate.recipient);
      continue;
    }
    for (auto id : removed) {
      const auto &province = state.provinces[id];
      --homeCosts.counts[province.owner];
      ++homeCosts.counts[candidate.recipient];
      homeCosts.distances.erase(province.owner);
      homeCosts.remoteFactors.erase(province.owner);
      Event transfer{nextYear,
                     EventType::TransferProvince,
                     id,
                     normalized.provinceRegions.at(id),
                     candidate.recipient,
                     province.owner,
                     -1,
                     NoReligion,
                     0.0,
                     0.0,
                     candidate.landing ? "war overseas settlement"
                                       : "war territorial settlement"};
      transfer.warId = warId;
      const auto *home = state::findProvince(
          state, state.polities[candidate.recipient].capitalProvince);
      transfer.overseas = home && home->landMassID != province.landMassID;
      transfer.colony = province.colony;
      const auto index = events.size();
      append(std::move(transfer));
      if (events.size() != index + 1)
        throw std::logic_error("Settlement append did not retain its transfer");
      war.transferEventIndices.push_back(index);
    }
    ++acquired;
    capacity -= candidate.cost;
    homeCosts.distances.erase(candidate.recipient);
    homeCosts.remoteFactors.erase(candidate.recipient);
    received[candidate.recipient].insert(received[candidate.recipient].end(),
                                         removed.begin(), removed.end());
    auto &distances = coreDistances.at(candidate.recipient);
    geography::Distances changed;
    bool fullSpread = false;
    if (candidate.landing)
      changed[graph.provincesOf(graph.units[candidate.unit]).front()] = 0.0;
    else {
      geography::Distances entries;
      for (auto id : graph.provincesOf(graph.units[candidate.unit])) {
        for (auto next : normalized.neighbours.at(id)) {
          const auto found = distances.find(next);
          if (found == distances.end())
            continue;
          const auto value = found->second + geography::edge(next, id, state);
          auto [it, inserted] = entries.emplace(id, value);
          if (!inserted)
            it->second = std::min(it->second, value);
        }
      }
      changed = std::move(entries);
    }
    for (auto [id, distance] : changed) {
      const auto previous = distances.find(id);
      // Partly owned regions can overwrite an existing label. Keep the old
      // full traversal in that case, including its handling of increased costs.
      fullSpread |= previous != distances.end() && distance > previous->second;
      distances[id] = distance;
    }
    geography::spread(distances, candidate.recipient, 1.0, state, normalized,
                      fullSpread ? nullptr : &changed);
    landings += candidate.landing;
    available.erase(candidate.unit);
    auto &front = fronts.at(candidate.recipient);
    front.started = true;
    front.depth.erase(candidate.unit);
    for (auto next : graph.neighboursOf(graph.units[candidate.unit]))
      if (available.contains(next)) {
        auto [it, inserted] = front.depth.emplace(next, candidate.depth + 1);
        if (!inserted)
          it->second = std::min(it->second, candidate.depth + 1);
      }
    // Connectivity and contact scores can change after a successful bundle.
    rejected.clear();
  }
  if (configuration.enableWarfareDiagnostics)
    Fwg::Utils::Logging::logLine("War settlement: units=", acquired,
                                 " budget=", budget, " landings=", landings);
}

void resolveWars(
    const Year nextYear, double centuries, const Configuration &configuration,
    const detail::NormalizedInput &normalized, State &state,
    const detail::AppendEvent &append, std::vector<WarEvent> &wars,
    int &nextWarId, const EventStore &events,
    std::span<const detail::AdministrationAssessment> administration) {
  const auto territories = Arda::Simulation::state::territoriesByPolity(state);
  const auto settlementGraph = buildSettlementGraph(
      nextYear >= configuration.regionOwnershipYear, normalized, state);
  std::vector<PolityId> activePolities;
  for (PolityId polityId = 0;
       polityId < static_cast<PolityId>(territories.size()); ++polityId)
    if (!territories[static_cast<std::size_t>(polityId)].empty())
      activePolities.push_back(polityId);

  const auto initialCount = std::count_if(
      state.polities.begin(), state.polities.end(), [&](const Polity &polity) {
        return polity.initialized &&
               polity.foundedYear == configuration.startYear;
      });
  const auto provinceCount = std::count_if(
      state.provinces.begin(), state.provinces.end(),
      [](const ProvinceState &province) { return province.initialized; });
  const auto progress =
      configuration.targetYear <= configuration.startYear
          ? 1.0
          : static_cast<double>(nextYear - configuration.startYear) /
                static_cast<double>(configuration.targetYear -
                                    configuration.startYear);
  const auto countMultiplier = detail::countryCountWarMultiplier(
      static_cast<size_t>(initialCount), activePolities.size(),
      std::min(configuration.targetPolityCount,
               std::max<size_t>(1, static_cast<size_t>(provinceCount))),
      progress);
  const auto desiredCount =
      static_cast<double>(
          std::max<size_t>(1, static_cast<size_t>(initialCount))) *
      std::pow(static_cast<double>(
                   std::max<size_t>(1, configuration.targetPolityCount)) /
                   static_cast<double>(
                       std::max<size_t>(1, static_cast<size_t>(initialCount))),
               std::clamp(progress, 0.0, 1.0));
  const auto countExcess =
      std::max(1.0, static_cast<double>(activePolities.size()) / desiredCount);

  std::vector<char> committed(state.polities.size(), false);
  ConnectivityScratch connectivity;
  const auto landWarRange = landWarRangeForYear(nextYear, configuration);
  const auto maritimeRange = maritimeRangeForYear(nextYear, configuration);
  // Transfers only involve already-committed polities. Queries between the
  // remaining uncommitted polities retain their phase-start coastal ownership.
  const auto maritimeReachability =
      maritimeRange > 0.0
          ? buildPolityReachability(normalized, state, activePolities,
                                    maritimeRange, nextYear)
          : PolityReachability{};
  const auto capitalCache = buildCapitalCache(state, activePolities);
  const auto resources = diplomacy::allocateResources(state);
  const auto concentration =
      administration.empty() ? std::vector<double>(state.polities.size())
                             : diplomacy::assessConcentration(
                                   state, configuration, nextYear, normalized)
                                   .pressure;
  NavalDiagnostics diagnostics;
  if (configuration.enableWarfareDiagnostics) {
    size_t stateCoastalProvinces = 0;
    for (const auto &province : state.provinces)
      if (province.initialized && province.coastal)
        ++stateCoastalProvinces;
    size_t routeCount = 0;
    size_t ownedSourceRoutes = 0;
    size_t ownedTargetRoutes = 0;
    size_t crossPolityRoutes = 0;
    size_t crossLandMassRoutes = 0;
    size_t crossLandMassCrossPolityRoutes = 0;
    bool crossLandMassSampleLogged = false;
    bool sampleLogged = false;
    for (const auto &[sourceId, routes] : normalized.seaRoutesFrom) {
      for (const auto &route : routes) {
        if (route.distance > maritimeRange)
          break;
        ++routeCount;
        const auto *source = state::findProvince(state, sourceId);
        const auto *target = state::findProvince(state, route.provinceId);
        if (!source || !target)
          continue;
        if (source->owner != NoPolity)
          ++ownedSourceRoutes;
        if (target->owner != NoPolity)
          ++ownedTargetRoutes;
        if (source->owner != NoPolity && target->owner != NoPolity &&
            source->owner != target->owner)
          ++crossPolityRoutes;
        if (source->landMassID >= 0 && target->landMassID >= 0 &&
            source->landMassID != target->landMassID) {
          ++crossLandMassRoutes;
          if (source->owner != NoPolity && target->owner != NoPolity &&
              source->owner != target->owner) {
            ++crossLandMassCrossPolityRoutes;
            if (!crossLandMassSampleLogged) {
              std::ostringstream crossLandMassSample;
              crossLandMassSample << "Cross-landmass route ownership sample in "
                                  << nextYear << ": source=" << sourceId
                                  << " sourceOwner=" << source->owner
                                  << " sourceLandMass=" << source->landMassID
                                  << " target=" << route.provinceId
                                  << " targetOwner=" << target->owner
                                  << " targetLandMass=" << target->landMassID
                                  << " distance=" << route.distance;
              Fwg::Utils::Logging::logLine(crossLandMassSample.str());
              crossLandMassSampleLogged = true;
            }
          }
        }
        if (!sampleLogged) {
          std::ostringstream sample;
          sample << "Naval route ownership sample in " << nextYear
                 << ": source=" << sourceId << " sourceOwner=" << source->owner
                 << " sourceCoastal=" << (source->coastal ? "true" : "false")
                 << " target=" << route.provinceId
                 << " targetOwner=" << target->owner
                 << " distance=" << route.distance;
          Fwg::Utils::Logging::logLine(sample.str());
          sampleLogged = true;
        }
      }
    }
    std::ostringstream message;
    message << "Naval evaluation in " << nextYear << ": range=" << maritimeRange
            << " stateProvinces=" << state.provinces.size()
            << " stateCoastalProvinces=" << stateCoastalProvinces
            << " routeSources=" << normalized.seaRoutesFrom.size()
            << " routeCount=" << routeCount
            << " ownedSourceRoutes=" << ownedSourceRoutes
            << " ownedTargetRoutes=" << ownedTargetRoutes
            << " crossPolityRoutes=" << crossPolityRoutes
            << " crossLandMassRoutes=" << crossLandMassRoutes
            << " crossLandMassCrossPolityRoutes="
            << crossLandMassCrossPolityRoutes;
    Fwg::Utils::Logging::logLine(message.str());
  }
  const auto navalChecksEnabled =
      nextYear >= configuration.maritimeExpansionStartYear;
  std::vector<PolityId> rebelliousSubjects;
  for (const auto &[subject, relation] : state.subjects)
    if (relation.loyalty < 0.35)
      rebelliousSubjects.push_back(subject);
  for (const auto subject : rebelliousSubjects) {
    const auto relation = state.subjects.at(subject);
    const auto overlord = relation.overlord;
    if (subject < 0 || overlord < 0 ||
        static_cast<size_t>(subject) >= territories.size() ||
        static_cast<size_t>(overlord) >= territories.size() ||
        territories[subject].empty() || territories[overlord].empty() ||
        committed[subject] || committed[overlord])
      continue;
    const auto own = state.polityStrengths.find(subject);
    const auto patron = state.polityStrengths.find(overlord);
    if (own == state.polityStrengths.end() ||
        patron == state.polityStrengths.end())
      continue;
    const auto ratio = own->second.score / std::max(1e-9, patron->second.score);
    const auto probability =
        1.0 - std::exp(-0.5 * std::max(0.0, ratio - 0.5) *
                       (1.0 - relation.loyalty) * std::max(0.0, centuries));
    if (!chance(probability))
      continue;
    ProvinceId interventionObjective = -1;
    double bestIntervention = std::numeric_limits<double>::infinity();
    const auto cores = geography::assess(overlord, nextYear, state, normalized,
                                         territories.at(overlord));
    for (auto id : territories[subject]) {
      for (auto next : normalized.neighbours.at(id)) {
        const auto found = cores.find(next);
        if (found != cores.end() && found->second < bestIntervention) {
          bestIntervention = found->second;
          interventionObjective = id;
        }
      }
    }
    if (interventionObjective < 0 && navalChecksEnabled) {
      for (auto id : territories[subject]) {
        if (!state.provinces[id].coastal)
          continue;
        const auto routes = normalized.seaRoutesTo.find(id);
        if (routes == normalized.seaRoutesTo.end())
          continue;
        for (const auto &route : routes->second) {
          const auto *port = state::findProvince(state, route.provinceId);
          if (route.distance <= maritimeRange &&
              route.distance < bestIntervention && port &&
              port->owner == overlord && port->coastal &&
              state::integrationAt(*port, nextYear) >= 0.6) {
            bestIntervention = route.distance;
            interventionObjective = id;
          }
        }
      }
    }
    const bool canIntervene = interventionObjective >= 0;
    bool independent = !canIntervene;
    WarEvent rebellion;
    if (canIntervene) {
      const auto rebelResources = diplomacy::allocateResources(state, subject);
      CampaignSupport support{state,
                              normalized,
                              nextYear,
                              landWarRange,
                              maritimeRange,
                              interventionObjective,
                              {}};
      const std::vector<PolityId> rebels{subject}, patrons{overlord};
      const auto rebelPower =
          sideStrength(state, support, rebels, territories, nextYear,
                       administration, rebelResources);
      const auto patronPower =
          sideStrength(state, support, patrons, territories, nextYear,
                       administration, rebelResources);
      independent = rebelPower >= patronPower;
      rebellion = {nextWarId++,
                   nextYear,
                   rebels,
                   patrons,
                   independent ? rebels : patrons,
                   independent ? patrons : rebels,
                   {}};
      rebellion.objective = CampaignObjective::Independence;
      rebellion.beneficiary = subject;
      rebellion.attackerPower = rebelPower;
      rebellion.defenderPower = patronPower;
      committed[overlord] = true;
    }
    committed[subject] = true;
    Event change{nextYear, EventType::SetSubjectRelation};
    change.polityId = subject;
    change.previousPolityId = independent ? NoPolity : overlord;
    change.parentId = static_cast<int>(relation.kind);
    change.value = independent ? 0.0 : 0.5;
    change.description =
        independent ? "subject independence" : "rebellion suppressed";
    if (canIntervene)
      rebellion.relationshipEventIndices.push_back(events.size());
    append(std::move(change));
    if (canIntervene)
      wars.push_back(std::move(rebellion));
  }
  territory::HomeCosts homeCosts;
  bool representativePairLogged = false;
  for (std::size_t activeIndex = 0; activeIndex < activePolities.size();
       ++activeIndex) {
    const auto attackerId = activePolities[activeIndex];
    const auto &attackerTerritory =
        territories[static_cast<std::size_t>(attackerId)];
    if (committed.at(attackerId) || attackerTerritory.empty())
      continue;
    const auto borders =
        gatherBorders(attackerId, attackerTerritory, normalized, state);
    const std::span<const PolityId> maritimeTargets =
        maritimeReachability.empty()
            ? std::span<const PolityId>{}
            : std::span<const PolityId>(maritimeReachability[activeIndex]);
    ProvinceId objectiveId = -1;
    auto coreDistances = geography::assess(attackerId, nextYear, state,
                                           normalized, attackerTerritory);
    const auto defenderId = selectDefender(
        attackerId, territories, activePolities, borders, committed,
        configuration, normalized, state, nextYear, landWarRange, maritimeRange,
        maritimeTargets, navalChecksEnabled, representativePairLogged,
        diagnostics, capitalCache, objectiveId, coreDistances, homeCosts,
        settlementGraph);
    if (defenderId == NoPolity)
      continue;
    if (configuration.enableWarfareDiagnostics && navalChecksEnabled &&
        attackerId >= 0 && defenderId >= 0 &&
        static_cast<std::size_t>(attackerId) < capitalCache.size() &&
        static_cast<std::size_t>(defenderId) < capitalCache.size()) {
      const auto &attackerCapital =
          capitalCache[static_cast<std::size_t>(attackerId)];
      const auto &defenderCapital =
          capitalCache[static_cast<std::size_t>(defenderId)];
      if (attackerCapital.province && defenderCapital.province &&
          attackerCapital.landMassID >= 0 && defenderCapital.landMassID >= 0 &&
          attackerCapital.landMassID != defenderCapital.landMassID &&
          !borders.contains(defenderId))
        ++diagnostics.navalDefenderSelections;
    }
    const auto warChanceMultiplier =
        nextYear < configuration.industrialRevolutionStartYear
            ? std::max(0.0, configuration.preIndustrialWarChanceMultiplier)
            : 1.0;
    const auto warProbability =
        1.0 - std::exp(-configuration.warChancePerCentury *
                       warChanceMultiplier * countMultiplier * centuries);
    if (!chance(warProbability))
      continue;

    std::vector<PolityId> attackers;
    std::vector<PolityId> defenders;
    CampaignSupport support{state,         normalized,  nextYear, landWarRange,
                            maritimeRange, objectiveId, {}};
    formAlliances(attackerId, defenderId, territories, committed, configuration,
                  state, nextYear, append, support, attackers, defenders);
    const bool navalObjective = !borders.contains(defenderId);
    const auto attackerPower =
        sideStrength(state, support, attackers, territories, nextYear,
                     administration, resources, navalObjective) *
        (0.85 + RandNum::getRandom<double>(0.3));
    const auto defenderPower =
        sideStrength(state, support, defenders, territories, nextYear,
                     administration, resources, navalObjective) *
        (0.85 + RandNum::getRandom<double>(0.3));
    const auto attackersWin = attackerPower >= defenderPower;
    const auto &winners = attackersWin ? attackers : defenders;
    const auto &losers = attackersWin ? defenders : attackers;
    const auto warId = nextWarId++;
    WarEvent war{warId, nextYear, attackers, defenders, winners, losers, {}};
    war.objective = navalObjective ? CampaignObjective::ColonialExpansion
                                   : CampaignObjective::TerritorialAcquisition;
    war.beneficiary = attackersWin ? attackerId : defenderId;
    war.attackerPower = attackerPower;
    war.defenderPower = defenderPower;
    const auto *attacker = state::findPolity(state, attackerId);
    const auto attackerStrength = state.polityStrengths.find(attackerId);
    const auto defenderStrength = state.polityStrengths.find(defenderId);
    const auto canSubjugate =
        attackersWin && attacker &&
        static_cast<size_t>(attackerId) < administration.size() &&
        administration[static_cast<size_t>(attackerId)].capacity > 0.0 &&
        !state.subjects.contains(attackerId) &&
        !state.subjects.contains(defenderId) &&
        attackerStrength != state.polityStrengths.end() &&
        defenderStrength != state.polityStrengths.end() &&
        defenderStrength->second.score <= 0.5 * attackerStrength->second.score;
    const auto subjugationChance =
        attacker ? std::clamp(0.15 + 0.7 * (1.0 - attacker->centralization),
                              0.15, 0.85) /
                       ((1.0 + concentration[attackerId] *
                                   concentration[attackerId]) *
                        countExcess * countExcess)
                 : 0.0;
    const auto decisiveSubjugation =
        defenderPower > 0.0 && attackerPower >= 2.0 * defenderPower;
    if (canSubjugate && decisiveSubjugation && chance(subjugationChance)) {
      war.objective = CampaignObjective::Subjugation;
      std::vector<PolityId> released;
      for (const auto &[subject, relation] : state.subjects)
        if (relation.overlord == defenderId)
          released.push_back(subject);
      for (const auto subject : released) {
        committed[static_cast<size_t>(subject)] = true;
        Event release{nextYear, EventType::SetSubjectRelation};
        release.polityId = subject;
        release.previousPolityId = NoPolity;
        release.description = "subject released after subjugation";
        war.relationshipEventIndices.push_back(events.size());
        append(std::move(release));
      }
      std::vector<std::pair<PolityId, PolityId>> broken;
      for (const auto &[pair, relation] : state.alliances)
        if (pair.first == defenderId || pair.second == defenderId)
          broken.push_back(pair);
      for (const auto &[left, right] : broken) {
        Event end{nextYear, EventType::SetAlliance};
        end.polityId = left;
        end.previousPolityId = right;
        end.value = -1.0;
        end.description = "alliance ended by subjugation";
        war.relationshipEventIndices.push_back(events.size());
        append(std::move(end));
      }
      Event subject{nextYear, EventType::SetSubjectRelation};
      subject.polityId = defenderId;
      subject.previousPolityId = attackerId;
      subject.parentId = static_cast<int>(
          navalObjective ? SubjectKind::ColonialAdministration
          : attacker->centralization < 0.35 ? SubjectKind::Tributary
                                            : SubjectKind::Dependent);
      subject.value = 0.7;
      subject.description = "subjugation";
      war.relationshipEventIndices.push_back(events.size());
      append(std::move(subject));
    } else {
      settleTransfers(nextYear, configuration, normalized, state, territories,
                      std::vector<PolityId>{war.beneficiary}, losers, warId,
                      maritimeRange, append, events, war, connectivity,
                      settlementGraph, concentration, objectiveId, attackerId,
                      coreDistances, homeCosts);
    }
    if (configuration.enableWarfareDiagnostics &&
        war.transferEventIndices.empty()) {
      std::ostringstream message;
      message << "War produced no territorial transfers in " << nextYear
              << ": attacker=" << attackerId << " defender=" << defenderId
              << " maritimeRange=" << maritimeRange;
      Fwg::Utils::Logging::logLine(message.str());
    }
    wars.push_back(std::move(war));
  }
  if (configuration.enableWarfareDiagnostics && navalChecksEnabled &&
      diagnostics.differentLandmassPairs > 0) {
    std::ostringstream message;
    message << "Naval war eligibility in " << nextYear
            << ": range=" << maritimeRange
            << " differentLandmassPairs=" << diagnostics.differentLandmassPairs
            << " connections=" << diagnostics.navalConnections
            << " rangeFailures=" << diagnostics.navalRangeFailures
            << " missingLandMassData=" << diagnostics.missingLandMassData
            << " defenderSelections=" << diagnostics.navalDefenderSelections;
    Fwg::Utils::Logging::logLine(message.str());
  }
}

} // namespace Arda::Simulation::warfare
