#pragma once

#include "simulation/SimulationInternal.h"

namespace Arda::Simulation::diplomacy {

struct ConcentrationAssessment {
  SimulationBalanceStatistics statistics;
  std::vector<double> pressure;
};
ConcentrationAssessment
assessConcentration(const State &state, const Configuration &configuration,
                    Year year,
                    const std::map<ProvinceId, size_t> &provinceAreas);
ConcentrationAssessment
assessConcentration(const State &state, const Configuration &configuration,
                    Year year, const detail::NormalizedInput &normalized);

double politicalDistance(const Polity &left, const Polity &right);
bool allied(const State &state, PolityId left, PolityId right);
PolityId overlordOf(const State &state, PolityId polity);
std::vector<double> allocateResources(const State &state,
                                      PolityId withheldSubject = NoPolity);
void update(Year year, double centuries, const Configuration &configuration,
            const detail::NormalizedInput &normalized, State &state,
            const detail::AppendEvent &append);
void cleanup(Year year, State &state, const detail::AppendEvent &append);
void delegateColonies(Year year, const Configuration &configuration,
                      const detail::NormalizedInput &normalized, State &state,
                      const detail::AppendEvent &append, PolityId &nextPolity);

} // namespace Arda::Simulation::diplomacy
