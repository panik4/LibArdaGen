#include "simulation/SimulationTerritory.h"
#include "simulation/SimulationHoldingGeography.h"
#include "simulation/SimulationRandom.h"
#include "utils/Cfg.h"
#include <unordered_map>

namespace Arda::Simulation::territory {
namespace {
geography::Distances homeTravelCosts(PolityId owner, Year year,
                                     double landRange, double maritimeRange,
                                     const State &state,
                                     const detail::NormalizedInput &input) {
  const auto *polity = state::findPolity(state, owner);
  geography::Distances local;
  if (!polity || polity->capitalProvince < 0)
    return local;
  local[polity->capitalProvince] = 0.0;
  geography::spread(local, owner, landRange, state, input);
  geography::Distances remote;
  if (maritimeRange > 0)
    for (auto [id, cost] : local) {
      const auto &port = state.provinces[id];
      if (!port.coastal || state::integrationAt(port, year) < 0.6)
        continue;
      const auto routes = input.seaRoutesFrom.find(id);
      if (routes == input.seaRoutesFrom.end())
        continue;
      for (const auto &route : routes->second) {
        if (route.distance > maritimeRange)
          break;
        const auto *destination = state::findProvince(state, route.provinceId);
        if (!destination || destination->owner != owner ||
            !destination->coastal)
          continue;
        const auto value = cost + route.distance / std::max(1.0, maritimeRange);
        auto [it, inserted] = remote.emplace(route.provinceId, value);
        if (!inserted)
          it->second = std::min(it->second, value);
      }
    }
  geography::spread(remote, owner, landRange, state, input);
  for (auto [id, cost] : remote) {
    auto [it, inserted] = local.emplace(id, cost);
    if (!inserted)
      it->second = std::min(it->second, cost);
  }
  return local;
}
} // namespace
std::vector<Holding> holdings(PolityId owner,
                              std::span<const ProvinceId> provinces, Year year,
                              double maritimeRange, const State &state,
                              const detail::NormalizedInput &input,
                              bool projected) {
  std::set<ProvinceId> remaining;
  for (auto id : provinces) {
    const auto *p = state::findProvince(state, id);
    if (p && (projected || p->owner == owner))
      remaining.insert(id);
  }
  const auto *polity = state::findPolity(state, owner);
  const auto members = remaining;
  ProvinceId capital = polity ? polity->capitalProvince : -1;
  if (!members.contains(capital)) {
    capital = -1;
    for (auto id : members)
      if (capital < 0 ||
          state.provinces[id].population > state.provinces[capital].population)
        capital = id;
  }
  std::vector<Holding> result;
  std::set<ProvinceId> ports;
  while (!remaining.empty()) {
    Holding h{{*remaining.begin()}};
    remaining.erase(h.provinces.front());
    for (size_t head = 0; head < h.provinces.size(); ++head) {
      const auto id = h.provinces[head];
      h.home |= capital == id;
      const auto adjacent = input.neighbours.find(id);
      if (adjacent == input.neighbours.end())
        continue;
      for (auto next : adjacent->second)
        if (remaining.erase(next))
          h.provinces.push_back(next);
    }
    h.supported = h.home;
    if (h.home)
      for (auto id : h.provinces) {
        const auto &province = state.provinces[id];
        const auto integration =
            province.owner == owner
                ? state::integrationAt(province, year)
                : state::integrationAfterConquest(province, owner, year);
        if (province.coastal && integration >= 0.6)
          ports.insert(id);
      }
    result.push_back(std::move(h));
  }
  if (result.size() <= 1)
    return result;
  std::set<ProvinceId> destinations;
  if (maritimeRange > 0)
    for (auto port : ports) {
      const auto routes = input.seaRoutesFrom.find(port);
      if (routes == input.seaRoutesFrom.end())
        continue;
      for (const auto &route : routes->second) {
        if (route.distance > maritimeRange)
          break;
        const auto *p = state::findProvince(state, route.provinceId);
        if (p && members.contains(route.provinceId) && p->coastal)
          destinations.insert(route.provinceId);
      }
    }
  for (auto &h : result)
    if (!h.home)
      for (auto id : h.provinces)
        if (destinations.contains(id)) {
          h.supported = true;
          break;
        }
  return result;
}

bool supportedTransfer(std::span<const ProvinceId> bundle, PolityId recipient,
                       Year year, double maritimeRange, const State &state,
                       const detail::NormalizedInput &input,
                       const std::vector<std::vector<ProvinceId>> &territories,
                       std::span<const ProvinceId> received) {
  std::set<ProvinceId> changed(bundle.begin(), bundle.end());
  std::set<PolityId> affected{recipient};
  for (auto id : bundle)
    affected.insert(state.provinces[id].owner);
  for (auto owner : affected) {
    std::set<ProvinceId> projected;
    if (owner >= 0 && static_cast<size_t>(owner) < territories.size())
      for (auto id : territories[owner])
        if (state.provinces[id].owner == owner && !changed.contains(id))
          projected.insert(id);
    if (owner == recipient) {
      projected.insert(bundle.begin(), bundle.end());
      projected.insert(received.begin(), received.end());
    }
    const std::vector<ProvinceId> ids(projected.begin(), projected.end());
    const auto after =
        holdings(owner, ids, year, maritimeRange, state, input, true);
    if (std::all_of(after.begin(), after.end(),
                    [](const auto &h) { return h.supported; }))
      continue;
    std::vector<ProvinceId> before;
    if (owner >= 0 && static_cast<size_t>(owner) < territories.size())
      for (auto id : territories[owner])
        if (state.provinces[id].owner == owner)
          before.push_back(id);
    if (owner == recipient)
      before.insert(before.end(), received.begin(), received.end());
    std::set<ProvinceId> unsupported;
    for (const auto &h :
         holdings(owner, before, year, maritimeRange, state, input))
      if (!h.supported)
        unsupported.insert(h.provinces.begin(), h.provinces.end());
    for (const auto &h : after)
      if (!h.supported)
        for (auto id : h.provinces)
          if (!unsupported.contains(id))
            return false;
  }
  return true;
}

void prepareBorders(detail::NormalizedInput &input) {
  for (const auto &[id, adjacent] : input.neighbours)
    for (auto next : adjacent)
      input.landBorders[std::minmax(id, next)] = 1.0;
  const int width = Fwg::Cfg::Values().width,
            height = Fwg::Cfg::Values().height;
  if (width <= 0 || height <= 0)
    return;
  std::unordered_map<int, ProvinceId> pixels;
  for (const auto &[id, p] : input.provinces)
    if (p)
      for (auto pixel : p->borderPixels)
        if (pixel >= 0 &&
            static_cast<int64_t>(pixel) < static_cast<int64_t>(width) * height)
          pixels.emplace(pixel, id);
  std::map<std::pair<ProvinceId, ProvinceId>, double> measured;
  for (auto [pixel, id] : pixels) {
    const int x = pixel % width, y = pixel / width;
    const int right = x + 1 < width ? pixel + 1 : pixel - x;
    for (auto next : {right, y + 1 < height ? pixel + width : -1}) {
      const auto found = pixels.find(next);
      if (found != pixels.end() && found->second != id) {
        const auto pair = std::minmax(id, found->second);
        if (input.landBorders.contains(pair))
          ++measured[pair];
      }
    }
  }
  for (auto [pair, length] : measured)
    input.landBorders[pair] = length;
}

std::optional<PolityId>
consolidationOwner(std::span<const ProvinceId> region, Year year,
                   double maritimeRange, const State &state,
                   const detail::NormalizedInput &input,
                   const std::vector<std::vector<ProvinceId>> &territories) {
  if (region.empty())
    return {};
  const auto first = state.provinces[region.front()].owner;
  if (first >= 0 && std::all_of(region.begin(), region.end(), [&](auto id) {
        return state.provinces[id].owner == first;
      }))
    return first;
  std::vector<PolityId> excluded;
  while (const auto owner = warfare::consolidationOwner(
             region, input.neighbours, state.provinces, excluded)) {
    if (supportedTransfer(region, *owner, year, maritimeRange, state, input,
                          territories))
      return owner;
    excluded.push_back(*owner);
  }
  return {};
}

double reconquestStrength(std::span<const ProvinceId> provinces,
                          PolityId recipient, Year year, const State &state,
                          const detail::NormalizedInput &input) {
  double total = 0.0, claims = 0.0;
  for (auto id : provinces) {
    const auto &province = state.provinces[id];
    if (province.owner == recipient)
      continue;
    const auto environment = input.environments.find(id);
    const double area = environment == input.environments.end()
                            ? 1.0
                            : static_cast<double>(std::max<size_t>(
                                  1, environment->second.area));
    total += area;
    claims += area * state::reconquestStrength(province, recipient, year);
  }
  return total > 0.0 ? claims / total : 0.0;
}

double concessionCost(double geographicCost, double factor, double reconquest) {
  // Resistance should distinguish concessions without making ordinary border
  // shifts unaffordable under a one-unit campaign budget. Preserve discounts
  // for compact and weakly attached territory, but bound the extra resistance.
  return (geographicCost * std::min(1.0, factor) +
          std::min(0.25, 0.25 * std::max(0.0, factor - 1.0))) /
         (1.0 + std::clamp(reconquest, 0.0, 1.0));
}

double concessionFactor(std::span<const ProvinceId> provinces,
                        PolityId recipient, Year year, double landRange,
                        double maritimeRange, const State &state,
                        const detail::NormalizedInput &input,
                        HomeCosts *cache) {
  std::set<ProvinceId> members;
  for (auto id : provinces)
    if (state.provinces[id].owner != recipient)
      members.insert(id);
  if (members.empty())
    return 1.0;
  std::map<PolityId, double> delta;
  double boundary = 0.0, area = 0.0, attachment = 0.0;
  bool capital = false, annexation = true;
  HomeCosts local;
  auto &context = cache ? *cache : local;
  auto &homeCosts = context.distances;
  if (context.counts.empty())
    for (const auto &p : state.provinces)
      if (p.initialized)
        ++context.counts[p.owner];
  std::map<PolityId, size_t> donors;
  for (auto id : members) {
    const auto &p = state.provinces[id];
    const auto *owner = state::findPolity(state, p.owner);
    if (!owner)
      continue;
    ++donors[p.owner];
    if (!homeCosts.contains(p.owner))
      homeCosts.emplace(p.owner, homeTravelCosts(p.owner, year, landRange,
                                                 maritimeRange, state, input));
    auto cost = homeCosts.at(p.owner).find(id);
    const auto remote =
        cost == homeCosts.at(p.owner).end() ? 1.0 : std::min(1.0, cost->second);
    double primary = 0.0, population = 0.0;
    for (auto [culture, count] : p.culturePopulations) {
      population += count;
      if (culture == owner->primaryCulture)
        primary += count;
    }
    const auto culture = population > 0
                             ? primary / population
                             : (p.culture == owner->primaryCulture ? 1.0 : 0.0);
    auto env = input.environments.find(id);
    const double weight = env == input.environments.end()
                              ? 1.0
                              : std::max<size_t>(1, env->second.area);
    attachment +=
        weight * std::clamp(0.5 + 0.5 * state::integrationAt(p, year) +
                                0.5 * culture - 0.5 * remote,
                            0.5, 1.5);
    area += weight;
    capital |= owner->capitalProvince == id;
    const auto adjacent = input.neighbours.find(id);
    if (adjacent == input.neighbours.end())
      continue;
    for (auto next : adjacent->second) {
      if (members.contains(next)) {
        const auto other = state.provinces[next].owner;
        if (id < next && other != p.owner) {
          const auto border = input.landBorders.find(std::minmax(id, next));
          const auto length =
              border == input.landBorders.end() ? 1.0 : border->second;
          delta[p.owner] -= length;
          delta[other] -= length;
        }
        continue;
      }
      const auto other = state.provinces[next].owner;
      const auto border = input.landBorders.find(std::minmax(id, next));
      const auto length =
          border == input.landBorders.end() ? 1.0 : border->second;
      boundary += length;
      delta[recipient] += other == recipient ? -length : length;
      delta[p.owner] += other == p.owner ? length : -length;
    }
  }
  if (capital)
    for (auto [owner, count] : donors)
      if (count != context.counts.at(owner))
        annexation = false;
  double positive = 0.0, combined = 0.0;
  for (auto [owner, change] : delta) {
    positive += std::max(0.0, change);
    combined += change;
  }
  const auto borderFactor =
      std::clamp(1.0 + 2.0 * positive / std::max(1.0, boundary) +
                     0.5 * std::min(0.0, combined) / std::max(1.0, boundary),
                 0.5, 3.0);
  // Fully integrated, culturally aligned home territory is the neutral case.
  const auto attachmentFactor = area > 0 ? attachment / area / 1.5 : 1.0;
  return attachmentFactor * borderFactor *
         (capital && !annexation ? 1.25 : 1.0);
}

void enforce(Year year, const Configuration &configuration,
             const detail::NormalizedInput &input, State &state,
             const detail::AppendEvent &append, PolityId &nextPolity) {
  const auto territories = state::territoriesByPolity(state);
  const auto range = warfare::maritimeRangeForYear(year, configuration);
  for (PolityId owner = 0; owner < static_cast<PolityId>(territories.size());
       ++owner) {
    if (territories[owner].empty())
      continue;
    const auto components =
        holdings(owner, territories[owner], year, range, state, input);
    if (std::all_of(components.begin(), components.end(),
                    [](const auto &h) { return h.supported; }))
      continue;
    const auto cores =
        geography::assess(owner, year, state, input, territories[owner]);
    for (const auto &h : components) {
      if (h.supported)
        continue;
      const auto parent = *state::findPolity(state, owner);
      const auto successor = nextPolity++;
      Event create{year, EventType::CreateSuccessorPolity};
      create.polityId = successor;
      create.parentId = owner;
      create.colour = random::colour();
      create.description = "unsupported holding independence";
      create.governmentForm = parent.governmentForm;
      create.centralizationAffinity = parent.centralizationAffinity;
      create.centralization = parent.centralization;
      create.stability = parent.stability;
      create.armyTradition = parent.armyTradition;
      create.navyTradition = parent.navyTradition;
      create.politicalPower = parent.politicalPower;
      create.desiredPoliticalPower = parent.desiredPoliticalPower;
      create.politicalTraits = parent.politicalTraits;
      create.politicalPressures = parent.politicalPressures;
      create.governmentPopularity = parent.governmentPopularity;
      create.militaryInfluence = parent.militaryInfluence;
      create.desiredMilitaryInfluence = parent.desiredMilitaryInfluence;
      create.partyControl = parent.partyControl;
      create.desiredPartyControl = parent.desiredPartyControl;
      create.politicalMovements = parent.politicalMovements;
      create.lastTraitEra = parent.lastTraitEra;
      create.lastGovernmentTransitionYear = parent.lastGovernmentTransitionYear;
      Event update = create;
      update.type = EventType::PolityUpdate;
      update.readiness = state::readinessAt(parent, year);
      append(std::move(create));
      append(std::move(update));
      ProvinceId capital = h.provinces.front();
      std::map<CultureId, double> cultures;
      for (auto id : h.provinces) {
        if (cores.at(id) == 0.0)
          capital = id;
        for (auto [culture, population] :
             state.provinces[id].culturePopulations)
          cultures[culture] += population;
        Event transfer{year, EventType::TransferProvince};
        transfer.provinceId = id;
        transfer.regionId = input.provinceRegions.at(id);
        transfer.previousPolityId = owner;
        transfer.polityId = successor;
        transfer.description = "unsupported holding independence";
        append(std::move(transfer));
      }
      Event setCapital{year, EventType::SetCapital};
      setCapital.polityId = successor;
      setCapital.provinceId = capital;
      append(std::move(setCapital));
      if (!cultures.empty()) {
        const auto primary =
            std::max_element(cultures.begin(), cultures.end(),
                             [](auto a, auto b) { return a.second < b.second; })
                ->first;
        append({year, EventType::SetPrimaryCulture, -1, -1, successor, NoPolity,
                primary});
      }
    }
  }
}
} // namespace Arda::Simulation::territory
