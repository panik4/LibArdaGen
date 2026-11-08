#include "simulation/SimulationDiplomacy.h"
#include "RandNum.h"
#include "simulation/SimulationDevelopment.h"
#include "simulation/SimulationHoldingGeography.h"
#include "simulation/SimulationState.h"
#include "simulation/SimulationWarfare.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace Arda::Simulation::diplomacy {
namespace {
bool chance(double rate, double centuries) {
  const auto probability =
      1.0 - std::exp(-std::max(0.0, rate) * std::max(0.0, centuries));
  return probability > 0.0 && RandNum::getRandom<double>(1.0) < probability;
}
std::vector<bool> living(const State &state) {
  std::vector<bool> active(state.polities.size());
  for (const auto &province : state.provinces)
    if (province.initialized && province.owner >= 0 &&
        static_cast<size_t>(province.owner) < active.size())
      active[static_cast<size_t>(province.owner)] = true;
  return active;
}
Event subjectEvent(Year year, PolityId subject, PolityId overlord,
                   SubjectKind kind, double loyalty, const char *description) {
  Event event{year, EventType::SetSubjectRelation};
  event.polityId = subject;
  event.previousPolityId = overlord;
  event.parentId = static_cast<int>(kind);
  event.value = loyalty;
  event.description = description;
  return event;
}
Event allianceEvent(Year year, PolityId left, PolityId right, double commitment,
                    const char *description) {
  Event event{year, EventType::SetAlliance};
  event.polityId = left;
  event.previousPolityId = right;
  event.value = commitment;
  event.description = description;
  return event;
}
} // namespace

double politicalDistance(const Polity &left, const Polity &right) {
  double blocs = 0.0;
  for (size_t i = 0; i < PoliticalBlocCount; ++i)
    blocs += std::abs(left.politicalPower[i] - right.politicalPower[i]);
  const auto other =
      (std::abs(left.centralization - right.centralization) +
       std::abs(left.militaryInfluence - right.militaryInfluence) +
       std::abs(left.partyControl - right.partyControl)) /
      3.0;
  return std::clamp(0.25 * blocs + 0.5 * other, 0.0, 1.0);
}

ConcentrationAssessment
assessConcentration(const State &state, const Configuration &configuration,
                    Year year,
                    const std::map<ProvinceId, size_t> &provinceAreas) {
  ConcentrationAssessment result;
  result.pressure.resize(state.polities.size());
  std::map<PolityId, double> land, power;
  std::set<PolityId> owners;
  double totalLand = 0.0, totalPower = 0.0;
  const auto rootOf = [&](PolityId owner) {
    const auto relation = state.subjects.find(owner);
    return relation == state.subjects.end() ? owner : relation->second.overlord;
  };
  for (ProvinceId id = 0; id < static_cast<ProvinceId>(state.provinces.size());
       ++id) {
    const auto *province = state::findProvince(state, id);
    if (!province || province->owner < 0)
      continue;
    owners.insert(province->owner);
    const auto area = provinceAreas.find(id);
    const auto value =
        area == provinceAreas.end()
            ? 1.0
            : static_cast<double>(std::max<size_t>(1, area->second));
    land[rootOf(province->owner)] += value;
    totalLand += value;
  }
  for (const auto owner : owners) {
    const auto strength = state.polityStrengths.find(owner);
    if (strength == state.polityStrengths.end())
      continue;
    const auto value = std::max(0.0, strength->second.score);
    power[rootOf(owner)] += value;
    totalPower += value;
  }
  result.statistics.countryCount = owners.size();
  result.statistics.independentPowerCount = land.size();
  const auto topThree = [](const auto &values, double total) {
    std::vector<double> sorted;
    for (const auto &[id, value] : values)
      sorted.push_back(value);
    std::sort(sorted.rbegin(), sorted.rend());
    double sum = 0.0;
    for (size_t i = 0; i < std::min<size_t>(3, sorted.size()); ++i)
      sum += sorted[i];
    return total > 0.0 ? sum / total : 0.0;
  };
  result.statistics.topThreeLandShare = topThree(land, totalLand);
  result.statistics.topThreePowerShare = topThree(power, totalPower);
  const auto target = static_cast<double>(std::max<size_t>(
      1, std::min(configuration.targetPolityCount,
                  static_cast<size_t>(std::count_if(
                      state.provinces.begin(), state.provinces.end(),
                      [](const ProvinceState &province) {
                        return province.initialized;
                      })))));
  const auto landLimit = std::max(0.05, 1.0 / target);
  const auto powerLimit = std::max(0.25 / 3.0, 1.0 / target);
  const auto progress =
      configuration.targetYear <= configuration.startYear
          ? 1.0
          : std::clamp(static_cast<double>(year - configuration.startYear) /
                           static_cast<double>(configuration.targetYear -
                                               configuration.startYear),
                       0.0, 1.0);
  for (const auto owner : owners) {
    const auto root = rootOf(owner);
    const auto landRatio =
        totalLand > 0.0 ? land[root] / totalLand / landLimit : 0.0;
    const auto powerRatio =
        totalPower > 0.0 ? power[root] / totalPower / powerLimit : 0.0;
    result.pressure.at(owner) =
        progress * std::clamp(std::max(1.5 * std::max(0.0, landRatio - 1.0),
                                       powerRatio - 1.0),
                              0.0, 4.0);
  }
  return result;
}

ConcentrationAssessment
assessConcentration(const State &state, const Configuration &configuration,
                    Year year, const detail::NormalizedInput &normalized) {
  std::map<ProvinceId, size_t> areas;
  for (const auto &[id, environment] : normalized.environments)
    areas[id] = environment.area;
  return assessConcentration(state, configuration, year, areas);
}

bool allied(const State &state, PolityId left, PolityId right) {
  if (left == right)
    return false;
  return state.alliances.contains(std::minmax(left, right));
}

PolityId overlordOf(const State &state, PolityId polity) {
  const auto found = state.subjects.find(polity);
  return found == state.subjects.end() ? NoPolity : found->second.overlord;
}

std::vector<double> allocateResources(const State &state,
                                      PolityId withheldSubject) {
  const auto active = living(state);
  std::vector<double> resources(state.polities.size());
  for (size_t id = 0; id < resources.size(); ++id) {
    const auto strength = state.polityStrengths.find(static_cast<PolityId>(id));
    if (active[id] && strength != state.polityStrengths.end())
      resources[id] = std::max(0.0, strength->second.score);
  }
  for (const auto &[subject, relation] : state.subjects) {
    if (subject == withheldSubject || subject < 0 || relation.overlord < 0 ||
        static_cast<size_t>(subject) >= resources.size() ||
        static_cast<size_t>(relation.overlord) >= resources.size() ||
        !active[subject] || !active[relation.overlord])
      continue;
    const auto rate = relation.kind == SubjectKind::Tributary ? 0.10 : 0.20;
    const auto tribute =
        resources[subject] * rate * std::clamp(relation.loyalty, 0.0, 1.0);
    resources[subject] -= tribute;
    resources[relation.overlord] += tribute;
  }
  return resources;
}

void cleanup(Year year, State &state, const detail::AppendEvent &append) {
  const auto active = living(state);
  const auto valid = [&](PolityId id) {
    return id >= 0 && static_cast<size_t>(id) < active.size() && active[id] &&
           state::findPolity(state, id) && !state.polities[id].dissolvedYear;
  };
  std::vector<PolityId> removedSubjects;
  for (const auto &[subject, relation] : state.subjects)
    if (!valid(subject) || !valid(relation.overlord) ||
        subject == relation.overlord ||
        state.subjects.contains(relation.overlord))
      removedSubjects.push_back(subject);
  for (auto subject : removedSubjects) {
    const auto relation = state.subjects.at(subject);
    append(subjectEvent(year, subject, NoPolity, relation.kind, 0.0,
                        "subject released"));
  }
  std::vector<std::pair<PolityId, PolityId>> removedAlliances;
  for (const auto &[pair, alliance] : state.alliances)
    if (!valid(pair.first) || !valid(pair.second) ||
        state.subjects.contains(pair.first) ||
        state.subjects.contains(pair.second))
      removedAlliances.push_back(pair);
  for (const auto &[left, right] : removedAlliances)
    append(allianceEvent(year, left, right, -1.0, "alliance ended"));
}

void update(Year year, double centuries, const Configuration &configuration,
            const detail::NormalizedInput &normalized, State &state,
            const detail::AppendEvent &append) {
  cleanup(year, state, append);
  const auto concentration =
      assessConcentration(state, configuration, year, normalized);
  std::vector<PolityId> subjectIds;
  for (const auto &[subject, relation] : state.subjects)
    subjectIds.push_back(subject);
  for (const auto subject : subjectIds) {
    const auto relation = state.subjects.at(subject);
    const auto *overlord = state::findPolity(state, relation.overlord);
    const auto ownStrength = state.polityStrengths.find(subject);
    const auto overlordStrength = state.polityStrengths.find(relation.overlord);
    if (!overlord || ownStrength == state.polityStrengths.end() ||
        overlordStrength == state.polityStrengths.end())
      continue;
    const auto ratio =
        std::clamp(ownStrength->second.score /
                       std::max(1e-9, overlordStrength->second.score),
                   0.0, 1.0);
    const auto target = std::clamp(
        0.75 + 0.15 * overlord->stability - 0.55 * ratio -
            0.10 * overlord->centralization -
            0.15 * std::min(1.0, concentration.pressure[relation.overlord]),
        0.05, 0.95);
    const auto loyalty = relation.loyalty +
                         (target - relation.loyalty) *
                             (1.0 - std::exp(-std::max(0.0, centuries) / 2.0));
    if (loyalty != relation.loyalty)
      append(subjectEvent(year, subject, relation.overlord, relation.kind,
                          loyalty, "subject loyalty"));
  }
  std::set<std::pair<PolityId, PolityId>> ended;
  std::vector<std::pair<PolityId, PolityId>> pairs;
  for (const auto &[pair, relation] : state.alliances)
    pairs.push_back(pair);
  for (const auto &[left, right] : pairs) {
    const auto *a = state::findPolity(state, left);
    const auto *b = state::findPolity(state, right);
    if (a && b &&
        chance(0.5 * (1.0 + 4.0 * politicalDistance(*a, *b)), centuries)) {
      append(allianceEvent(year, left, right, -1.0, "alliance expired"));
      ended.emplace(left, right);
    }
  }
  std::set<std::pair<PolityId, PolityId>> neighbours;
  for (const auto &[id, adjacent] : normalized.neighbours) {
    const auto *province = state::findProvince(state, id);
    if (!province || province->owner < 0)
      continue;
    for (const auto next : adjacent) {
      const auto *other = state::findProvince(state, next);
      if (!other || other->owner < 0 || other->owner == province->owner)
        continue;
      neighbours.insert(std::minmax(province->owner, other->owner));
    }
  }
  std::vector<size_t> counts(state.polities.size());
  std::map<PolityId, std::set<PolityId>> adjacentOwners;
  for (const auto &[left, right] : neighbours) {
    adjacentOwners[left].insert(right);
    adjacentOwners[right].insert(left);
  }
  for (const auto &[pair, relation] : state.alliances) {
    ++counts.at(pair.first);
    ++counts.at(pair.second);
  }
  const auto limit = configuration.maximumWarAllianceMembers > 0
                         ? configuration.maximumWarAllianceMembers - 1
                         : 0;
  for (const auto &[left, right] : neighbours) {
    if (state.subjects.contains(left) || state.subjects.contains(right) ||
        allied(state, left, right) || ended.contains({left, right}) ||
        counts.at(left) >= limit || counts.at(right) >= limit)
      continue;
    const auto *a = state::findPolity(state, left);
    const auto *b = state::findPolity(state, right);
    if (!a || !b)
      continue;
    const auto strengthOf = [&](PolityId id) {
      const auto found = state.polityStrengths.find(id);
      return found == state.polityStrengths.end() ? 0.0 : found->second.score;
    };
    bool sharedThreat = false;
    for (const auto candidate : adjacentOwners[left])
      if (adjacentOwners[right].contains(candidate) &&
          strengthOf(candidate) >
              std::max(strengthOf(left), strengthOf(right))) {
        sharedThreat = true;
        break;
      }
    if (chance(0.125 * (sharedThreat ? 2.0 : 1.0) *
                   (1.0 - 0.5 * politicalDistance(*a, *b)),
               centuries)) {
      append(allianceEvent(year, left, right, 0.75, "alliance formed"));
      ++counts[left];
      ++counts[right];
    }
  }
}

void delegateColonies(Year year, const Configuration &configuration,
                      const detail::NormalizedInput &normalized, State &state,
                      const detail::AppendEvent &append, PolityId &nextPolity) {
  const auto territories = state::territoriesByPolity(state);
  const auto administration =
      development::assessAdministration(year, configuration, normalized, state);
  const auto areaOf = [&](ProvinceId id) {
    const auto found = normalized.environments.find(id);
    return found == normalized.environments.end()
               ? 1.0
               : static_cast<double>(std::max<size_t>(1, found->second.area));
  };
  double worldArea = 0.0;
  for (ProvinceId id = 0; id < static_cast<ProvinceId>(state.provinces.size());
       ++id)
    if (state::findProvince(state, id))
      worldArea += areaOf(id);
  const auto minimumArea =
      worldArea / (4.0 * static_cast<double>(std::max<size_t>(
                             1, configuration.targetPolityCount)));
  std::vector<bool> seen(state.provinces.size());
  const auto range = warfare::maritimeRangeForYear(year, configuration);
  for (PolityId owner = 0; owner < static_cast<PolityId>(territories.size());
       ++owner) {
    const auto *parent = state::findPolity(state, owner);
    if (!parent || state.subjects.contains(owner) || parent->dissolvedYear)
      continue;
    const auto *home = state::findProvince(state, parent->capitalProvince);
    if (!home || home->landMassID < 0)
      continue;
    const auto homeHolding = geography::support(
        owner, parent->capitalProvince, year, 1.0, 0.0, state, normalized);
    for (const auto seed : territories[owner]) {
      if (seen[seed])
        continue;
      std::vector<ProvinceId> component{seed};
      seen[seed] = true;
      double area = 0.0;
      bool overseas = true;
      ProvinceId coast = -1;
      std::set<RegionId> units;
      for (size_t head = 0; head < component.size(); ++head) {
        const auto id = component[head];
        const auto &province = state.provinces[id];
        area += areaOf(id);
        overseas &=
            province.landMassID >= 0 && province.landMassID != home->landMassID;
        if (province.coastal && state::integrationAt(province, year) >= 0.6 &&
            coast < 0)
          coast = id;
        if (year >= configuration.regionOwnershipYear) {
          const auto region = normalized.provinceRegions.find(id);
          if (region != normalized.provinceRegions.end())
            units.insert(region->second);
        } else
          units.insert(id);
        const auto adjacent = normalized.neighbours.find(id);
        if (adjacent == normalized.neighbours.end())
          continue;
        for (const auto next : adjacent->second) {
          const auto *neighbour = state::findProvince(state, next);
          if (neighbour && neighbour->owner == owner && !seen[next]) {
            seen[next] = true;
            component.push_back(next);
          }
        }
      }
      if (!overseas || coast < 0 || units.size() < 2 || area < minimumArea)
        continue;
      const std::set<ProvinceId> members(component.begin(), component.end());
      bool wholeRegions = true;
      if (year >= configuration.regionOwnershipYear)
        for (const auto region : units) {
          const auto found = normalized.regions.find(region);
          if (found == normalized.regions.end()) {
            wholeRegions = false;
            break;
          }
          for (const auto id : found->second)
            if (!members.contains(id) || state.provinces[id].owner != owner)
              wholeRegions = false;
        }
      if (!wholeRegions)
        continue;
      bool supplied = false;
      for (const auto source : state::coastalProvincesOf(state, owner)) {
        const auto *port = state::findProvince(state, source);
        if (!port || !homeHolding.contains(source) ||
            state::integrationAt(*port, year) < 0.6)
          continue;
        const auto routes = normalized.seaRoutesFrom.find(source);
        if (routes == normalized.seaRoutesFrom.end())
          continue;
        for (const auto &route : routes->second) {
          if (route.distance > range)
            break;
          if (members.contains(route.provinceId)) {
            supplied = true;
            break;
          }
        }
        if (supplied)
          break;
      }
      if (!supplied)
        continue;
      const auto homeGeography = state.geography.find(parent->capitalProvince);
      const auto colonyGeography = state.geography.find(coast);
      const bool distant =
          homeGeography != state.geography.end() &&
          colonyGeography != state.geography.end() && homeGeography->second &&
          colonyGeography->second &&
          warfare::provinceCenterDistance(*homeGeography->second,
                                          *colonyGeography->second) >=
              configuration.warMaximumDistance * 0.5;
      if (administration[owner].efficiency() >= 1.0 && !distant)
        continue;
      Event create{year, EventType::CreateSuccessorPolity};
      create.polityId = nextPolity++;
      const auto administrationId = create.polityId;
      create.parentId = owner;
      create.colour = parent->colour;
      create.governmentForm = parent->governmentForm;
      create.centralization = parent->centralization;
      create.stability = parent->stability;
      create.politicalPower = parent->politicalPower;
      create.desiredPoliticalPower = parent->desiredPoliticalPower;
      create.description = "colonial administration founded";
      append(std::move(create));
      for (const auto id : component) {
        Event transfer{year, EventType::TransferProvince};
        transfer.provinceId = id;
        transfer.regionId = normalized.provinceRegions.at(id);
        transfer.polityId = administrationId;
        transfer.previousPolityId = owner;
        transfer.colony = true;
        transfer.description = "colonial administration delegation";
        append(std::move(transfer));
      }
      append(subjectEvent(year, administrationId, owner,
                          SubjectKind::ColonialAdministration, 0.7,
                          "colonial administration established"));
      break;
    }
  }
}
} // namespace Arda::Simulation::diplomacy
