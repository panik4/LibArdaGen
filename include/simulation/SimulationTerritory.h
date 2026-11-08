#pragma once
#include "simulation/SimulationInternal.h"
#include <span>

namespace Arda::Simulation::territory {
struct HomeCosts {
  std::map<PolityId, std::map<ProvinceId, double>> distances;
  std::map<PolityId, size_t> counts;
  // Homogeneous bundles have the same concession factor for every recipient
  // without a land border with their owner. Invalidated with owner changes.
  std::map<PolityId, std::map<size_t, double>> remoteFactors;
};
struct Holding {
  std::vector<ProvinceId> provinces;
  bool home = false;
  bool supported = false;
};
std::vector<Holding> holdings(PolityId owner,
                              std::span<const ProvinceId> provinces, Year year,
                              double maritimeRange, const State &state,
                              const detail::NormalizedInput &input,
                              bool projected = false);
bool supportedTransfer(std::span<const ProvinceId> bundle, PolityId recipient,
                       Year year, double maritimeRange, const State &state,
                       const detail::NormalizedInput &input,
                       const std::vector<std::vector<ProvinceId>> &territories,
                       std::span<const ProvinceId> received = {});
void prepareBorders(detail::NormalizedInput &input);
double concessionCost(double geographicCost, double factor,
                      double reconquest = 0.0);
double reconquestStrength(std::span<const ProvinceId> provinces,
                          PolityId recipient, Year year, const State &state,
                          const detail::NormalizedInput &input);
std::optional<PolityId>
consolidationOwner(std::span<const ProvinceId> region, Year year,
                   double maritimeRange, const State &state,
                   const detail::NormalizedInput &input,
                   const std::vector<std::vector<ProvinceId>> &territories);
double concessionFactor(std::span<const ProvinceId> provinces,
                        PolityId recipient, Year year, double landRange,
                        double maritimeRange, const State &state,
                        const detail::NormalizedInput &input,
                        HomeCosts *cache = nullptr);
void enforce(Year year, const Configuration &configuration,
             const detail::NormalizedInput &input, State &state,
             const detail::AppendEvent &append, PolityId &nextPolity);
} // namespace Arda::Simulation::territory
