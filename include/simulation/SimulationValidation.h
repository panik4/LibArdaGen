#pragma once

#include "simulation/SimulationInternal.h"

namespace Arda::Simulation::validation {

std::vector<ValidationError>
validateState(const State &state, const Configuration &configuration,
              const std::map<ProvinceId, RegionId> &provinceRegions, Year year,
              bool requireWholeRegions,
              const std::map<ProvinceId, std::vector<ProvinceId>> *neighbours = nullptr,
              const detail::NormalizedInput *input = nullptr);

} // namespace Arda::Simulation::validation
