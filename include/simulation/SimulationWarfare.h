#pragma once

#include "simulation/SimulationInternal.h"
#include <span>

namespace Arda::Simulation::warfare {

double provinceCenterDistance(const ArdaProvince &left,
                              const ArdaProvince &right);

double polityDistance(PolityId left, PolityId right, const State &state);

double maritimeRangeForYear(Year year, const Configuration &configuration);

double
expansionTargetWeakness(PolityId attacker, PolityId defender,
                        const std::map<PolityId, PolityStrength> &strengths);

// Existing disconnected possessions are allowed; the removal must not split
// the affected land component into additional pieces.
bool remainsContiguousAfterConquest(
    std::span<const ProvinceId> removedProvinces,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces);

bool remainsContiguousAfterConquest(
    PolityId owner, ProvinceId removedProvince,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces);

bool acquisitionPreservesComponents(
    std::span<const ProvinceId> acquired, PolityId recipient, bool landing,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces);

std::optional<PolityId> consolidationOwner(
    std::span<const ProvinceId> region,
    const std::map<ProvinceId, std::vector<ProvinceId>> &neighbours,
    const std::vector<ProvinceState> &provinces,
    std::span<const PolityId> excluded = {});

bool capitalsShareLandMass(PolityId left, PolityId right, const State &state);

void resolveWars(Year nextYear, double centuries,
                 const Configuration &configuration,
                 const detail::NormalizedInput &normalized, State &state,
                 const detail::AppendEvent &append, std::vector<WarEvent> &wars,
                 int &nextWarId, const EventStore &events,
                 std::span<const detail::AdministrationAssessment> administration = {});

} // namespace Arda::Simulation::warfare
