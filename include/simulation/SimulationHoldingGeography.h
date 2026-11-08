#pragma once
#include "simulation/SimulationInternal.h"
#include "simulation/SimulationState.h"
#include "simulation/SimulationWarfare.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace Arda::Simulation::geography {
using Distances = std::map<ProvinceId, double>;
inline double edge(ProvinceId a, ProvinceId b, const State &state) {
  auto x = state.geography.find(a), y = state.geography.find(b);
  return x != state.geography.end() && y != state.geography.end() &&
                 x->second && y->second
             ? std::max(1.0,
                        warfare::provinceCenterDistance(*x->second, *y->second))
             : 1.0;
}
inline void spread(Distances &d, PolityId owner, double scale,
                   const State &state, const detail::NormalizedInput &input,
                   const Distances *changed = nullptr) {
  using Entry = std::pair<double, ProvinceId>;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
  // Existing shortest paths stay valid after adding territory. Only changed
  // labels need to propagate; initial construction still seeds every entry.
  for (auto [id, cost] : changed ? *changed : d)
    queue.emplace(cost, id);
  while (!queue.empty()) {
    auto [cost, id] = queue.top();
    queue.pop();
    if (cost != d.at(id))
      continue;
    auto adjacent = input.neighbours.find(id);
    if (adjacent == input.neighbours.end())
      continue;
    for (auto next : adjacent->second) {
      const auto *p = state::findProvince(state, next);
      if (!p || p->owner != owner)
        continue;
      const auto value = cost + edge(id, next, state) / std::max(1.0, scale);
      auto [it, inserted] = d.emplace(next, value);
      if (inserted || value < it->second) {
        it->second = value;
        queue.emplace(value, next);
      }
    }
  }
}
inline double cohesion(double distance, double range, double contact) {
  return std::exp(-distance / std::max(1.0, range)) * (0.25 + 0.75 * contact);
}
inline Distances assess(PolityId owner, Year year, const State &state,
                        const detail::NormalizedInput &input,
                        std::span<const ProvinceId> territory) {
  Distances result;
  std::set<ProvinceId> remaining;
  for (const auto id : territory) {
    const auto *p = state::findProvince(state, id);
    if (p && p->owner == owner && input.neighbours.contains(id))
      remaining.insert(id);
  }
  while (!remaining.empty()) {
    std::vector<ProvinceId> component{*remaining.begin()};
    remaining.erase(component.front());
    for (size_t head = 0; head < component.size(); ++head) {
      auto adjacent = input.neighbours.find(component[head]);
      if (adjacent == input.neighbours.end())
        continue;
      for (auto next : adjacent->second)
        if (remaining.erase(next))
          component.push_back(next);
    }
    double x = 0, y = 0, weight = 0, integration = 0;
    for (auto id : component) {
      integration = std::max(integration,
                             state::integrationAt(state.provinces[id], year));
      auto g = state.geography.find(id);
      if (g == state.geography.end() || !g->second)
        continue;
      auto env = input.environments.find(id);
      const double area = env == input.environments.end()
                              ? 1.0
                              : std::max<size_t>(1, env->second.area);
      x += area * g->second->position.widthCenter;
      y += area * g->second->position.heightCenter;
      weight += area;
    }
    ProvinceId core = component.front();
    double best = std::numeric_limits<double>::infinity();
    for (auto id : component) {
      if (state::integrationAt(state.provinces[id], year) <
          std::min(0.6, integration))
        continue;
      auto g = state.geography.find(id);
      double distance = 0;
      if (weight && g != state.geography.end() && g->second)
        distance = std::hypot(g->second->position.widthCenter - x / weight,
                              g->second->position.heightCenter - y / weight);
      if (distance < best || (distance == best && id < core)) {
        best = distance;
        core = id;
      }
    }
    result[core] = 0;
  }
  spread(result, owner, 1.0, state, input);
  return result;
}
inline Distances support(PolityId owner, ProvinceId objective, Year year,
                         double landRange, double seaRange, const State &state,
                         const detail::NormalizedInput &input) {
  Distances local;
  const auto *target = state::findProvince(state, objective);
  if (!target)
    return local;
  if (target->owner == owner)
    local[objective] = 0;
  else {
    auto adjacent = input.neighbours.find(objective);
    if (adjacent != input.neighbours.end())
      for (auto id : adjacent->second) {
        const auto *p = state::findProvince(state, id);
        if (p && p->owner == owner)
          local[id] = edge(id, objective, state) / std::max(1.0, landRange);
      }
  }
  spread(local, owner, landRange, state, input);
  if (seaRange <= 0)
    return local;
  Distances remote;
  auto ports = local;
  if (target->coastal)
    ports[objective] = 0;
  for (auto [port, cost] : ports) {
    const auto *destination = state::findProvince(state, port);
    if (!destination || !destination->coastal ||
        (destination->owner == owner &&
         state::integrationAt(*destination, year) < 0.6))
      continue;
    auto routes = input.seaRoutesTo.find(port);
    if (routes == input.seaRoutesTo.end())
      continue;
    for (const auto &route : routes->second) {
      if (route.distance > seaRange)
        break;
      const auto *source = state::findProvince(state, route.provinceId);
      if (!source || source->owner != owner || !source->coastal ||
          state::integrationAt(*source, year) < 0.6)
        continue;
      const auto value = cost + route.distance / std::max(1.0, seaRange);
      auto [it, inserted] = remote.emplace(route.provinceId, value);
      if (!inserted)
        it->second = std::min(it->second, value);
    }
  }
  spread(remote, owner, landRange, state, input);
  for (auto [id, cost] : remote) {
    auto [it, inserted] = local.emplace(id, cost);
    if (!inserted)
      it->second = std::min(it->second, cost);
  }
  return local;
}
} // namespace Arda::Simulation::geography
