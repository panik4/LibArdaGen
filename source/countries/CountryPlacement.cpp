#include "countries/CountryPlacement.h"
#include "utils/RandUtils.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <queue>
#include <stdexcept>
#include <tuple>

namespace Arda::Countries {
namespace {
double distance(const ArdaRegion &a, const ArdaRegion &b, int width) {
  const int ax = a.position.weightedCenter % width;
  const int bx = b.position.weightedCenter % width;
  const int dx = std::abs(ax - bx);
  const int dy =
      a.position.weightedCenter / width - b.position.weightedCenter / width;
  return std::hypot(static_cast<double>(std::min(dx, width - dx)),
                    static_cast<double>(dy));
}
} // namespace

std::vector<int>
planCountryPlacement(const std::vector<std::shared_ptr<ArdaRegion>> &regions,
                     int countryCount, int width,
                     const CrossingNeighbours &crossings) {
  if (countryCount <= 0 || width <= 0)
    throw std::invalid_argument(
        "Country placement needs a positive count and width");

  // Canonical node order makes traversal and tie-breaking independent of input
  // order, pointer addresses and neighbour insertion order.
  std::map<int, size_t> byId;
  for (size_t i = 0; i < regions.size(); ++i) {
    const auto &region = regions[i];
    if (!region || region->ID < 0 || !byId.emplace(region->ID, i).second)
      throw std::invalid_argument("Invalid country placement region");
  }
  std::vector<size_t> nodes;
  for (const auto &[id, index] : byId)
    if (!regions[index]->isSea() && !regions[index]->isLake() &&
        !regions[index]->topographyTypes.contains(
            Civilization::TopographyType::WASTELAND))
      nodes.push_back(index);
  std::vector<int> owners(regions.size(), -1);
  if (nodes.empty())
    return owners;
  const size_t count =
      std::min(static_cast<size_t>(countryCount), nodes.size());

  std::vector<bool> eligible(regions.size(), false);
  for (const auto index : nodes)
    eligible[index] = true;
  std::vector<std::vector<size_t>> edges(regions.size());
  for (const auto index : nodes) {
    for (const auto &neighbour : regions[index]->neighbourRegions) {
      if (!neighbour || !byId.contains(neighbour->ID))
        throw std::invalid_argument("Invalid country placement neighbour");
      const auto target = byId.at(neighbour->ID);
      if (target != index && eligible[target])
        edges[index].push_back(target);
    }
    if (const auto found = crossings.find(regions[index]->ID);
        found != crossings.end())
      for (int id : found->second) {
        if (!byId.contains(id))
          throw std::invalid_argument("Invalid crossing region");
        const auto target = byId.at(id);
        if (target != index && eligible[target])
          edges[index].push_back(target);
      }
    std::sort(
        edges[index].begin(), edges[index].end(),
        [&](size_t a, size_t b) { return regions[a]->ID < regions[b]->ID; });
    edges[index].erase(std::unique(edges[index].begin(), edges[index].end()),
                       edges[index].end());
  }

  std::vector<std::vector<size_t>> components;
  std::vector<bool> visited(regions.size(), false);
  std::vector<double> areas;
  for (const auto start : nodes) {
    if (visited[start])
      continue;
    auto &component = components.emplace_back();
    component.push_back(start);
    visited[start] = true;
    double area = 0.0;
    for (size_t cursor = 0; cursor < component.size(); ++cursor) {
      const auto index = component[cursor];
      area += static_cast<double>(std::max(size_t{1}, regions[index]->size()));
      for (const auto next : edges[index])
        if (!visited[next]) {
          visited[next] = true;
          component.push_back(next);
        }
    }
    std::sort(component.begin(), component.end(), [&](size_t a, size_t b) {
      return regions[a]->ID < regions[b]->ID;
    });
    areas.push_back(area);
  }

  // Highest-average apportionment: no mandatory island seed. Small components
  // receive countries only when their area warrants one, with region capacity
  // preventing multiple countries from being allocated to a single region.
  std::vector<size_t> allocations(components.size(), 0);
  using Quota = std::pair<double, int>;
  std::priority_queue<Quota> quotas;
  for (size_t c = 0; c < components.size(); ++c)
    quotas.emplace(areas[c], -static_cast<int>(c));
  for (size_t seed = 0; seed < count; ++seed) {
    const auto c = static_cast<size_t>(-quotas.top().second);
    quotas.pop();
    ++allocations[c];
    if (allocations[c] < components[c].size())
      quotas.emplace(areas[c] / static_cast<double>(allocations[c] + 1),
                     -static_cast<int>(c));
  }

  using Step = std::tuple<double, int, size_t>;
  std::priority_queue<Step, std::vector<Step>, std::greater<Step>> growth;
  std::vector<double> nearestSeed(regions.size(),
                                  std::numeric_limits<double>::infinity());
  int nextCountry = 0;
  for (size_t c = 0; c < components.size(); ++c) {
    if (!allocations[c])
      continue;
    const auto &component = components[c];
    auto seed = Fwg::Utils::Random::selectRandom(component);
    for (size_t s = 0; s < allocations[c]; ++s) {
      growth.emplace(0.0, nextCountry++, seed);
      // Incrementally maintain distance to the nearest seed, then select the
      // farthest region. Distances follow land paths, not shortcuts over water.
      std::priority_queue<Step, std::vector<Step>, std::greater<Step>> spacing;
      nearestSeed[seed] = 0.0;
      spacing.emplace(0.0, regions[seed]->ID, seed);
      while (!spacing.empty()) {
        const auto [cost, id, index] = spacing.top();
        spacing.pop();
        if (cost > nearestSeed[index])
          continue;
        for (const auto target : edges[index]) {
          const double candidate =
              cost +
              std::max(1.0, distance(*regions[index], *regions[target], width));
          if (candidate < nearestSeed[target]) {
            nearestSeed[target] = candidate;
            spacing.emplace(candidate, regions[target]->ID, target);
          }
        }
      }
      if (s + 1 < allocations[c])
        seed = *std::max_element(component.begin(), component.end(),
                                 [&](size_t a, size_t b) {
                                   return nearestSeed[a] < nearestSeed[b];
                                 });
    }
  }

  // Positive costs ensure every claimed region has an already-owned parent.
  // Seeds all enter before expansion, so no country can consume another seed.
  while (!growth.empty()) {
    const auto [cost, country, index] = growth.top();
    growth.pop();
    if (owners[index] >= 0)
      continue;
    owners[index] = country;
    for (const auto target : edges[index])
      if (owners[target] < 0)
        growth.emplace(cost + std::max(1.0, distance(*regions[index],
                                                     *regions[target], width)),
                       country, target);
  }

  // Freeze mainland candidates: attaching one island must not extend a
  // country's reach for the next island in traversal order.
  std::vector<size_t> established;
  for (const auto index : nodes)
    if (owners[index] >= 0)
      established.push_back(index);
  for (size_t c = 0; c < components.size(); ++c) {
    if (allocations[c])
      continue;
    std::pair<double, int> best{std::numeric_limits<double>::infinity(), -1};
    for (const auto index : components[c])
      for (const auto candidate : established)
        best = std::min(best, std::pair{distance(*regions[index],
                                                 *regions[candidate], width),
                                        owners[candidate]});
    for (const auto index : components[c])
      owners[index] = best.second;
  }
  return owners;
}
} // namespace Arda::Countries
