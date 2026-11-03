#pragma once

#include "simulation/SimulationInternal.h"
#include <span>

namespace Arda::Simulation::culture {

void integrate(Year nextYear, double centuries,
               const Configuration &configuration, State &state,
               const detail::AppendEvent &append,
               std::span<const detail::AdministrationAssessment> administration = {});

void evolveAndReligions(Year nextYear, double centuries,
                        const Configuration &configuration,
                        const detail::NormalizedInput &normalized, State &state,
                        const detail::AppendEvent &append,
                        CultureId &nextCulture, ReligionId &nextReligion);

} // namespace Arda::Simulation::culture
