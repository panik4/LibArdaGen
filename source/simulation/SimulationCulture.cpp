#include "simulation/SimulationCulture.h"
#include "simulation/SimulationState.h"

#include "RandNum.h"

#include <algorithm>
#include <cmath>

namespace Arda::Simulation::culture {
namespace {

using detail::AppendEvent;
using detail::NormalizedInput;

bool chance(double probability) {
  return probability > 0.0 && RandNum::getRandom<double>(1.0) < probability;
}

Fwg::Gfx::Colour randomColour() {
  return {static_cast<unsigned char>(RandNum::getRandom<int>(255)),
          static_cast<unsigned char>(RandNum::getRandom<int>(255)),
          static_cast<unsigned char>(RandNum::getRandom<int>(255))};
}

} // namespace

void integrate(
    const Year nextYear, double centuries, const Configuration &configuration,
    State &state, const AppendEvent &append,
    std::span<const detail::AdministrationAssessment> administration) {
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    const auto *owner = state::findPolity(state, province->owner);
    if (!owner || owner->primaryCulture < 0)
      continue;
    const auto primaryCulture = owner->primaryCulture;
    const auto administrativeEfficiency =
        province->owner >= 0 &&
                static_cast<size_t>(province->owner) < administration.size()
            ? administration[static_cast<size_t>(province->owner)].efficiency()
            : 1.0;
    const auto fraction =
        1.0 -
        std::exp(
            -std::max(0.0, centuries) *
            std::max(0.0, configuration.culturalIntegrationRatePerCentury) *
            std::clamp(owner->stability, 0.0, 1.0) *
            state::integrationAt(*province, nextYear) *
            (0.5 + 0.5 * administrativeEfficiency));
    const auto hasMinority = std::any_of(
        province->culturePopulations.begin(),
        province->culturePopulations.end(),
        [primaryCulture](const auto &entry) {
          return entry.first != primaryCulture && entry.second > 0.0;
        });
    if (fraction > 0.0 && hasMinority)
      append({nextYear, EventType::AssimilateProvinceCulture, provinceId, -1,
              NoPolity, NoPolity, primaryCulture, NoReligion, fraction, 0.0,
              "cultural assimilation"});
  }
}

void evolveAndReligions(const Year nextYear, double centuries,
                        const Configuration &configuration,
                        const NormalizedInput &normalized, State &state,
                        const AppendEvent &append, CultureId &nextCulture,
                        ReligionId &nextReligion) {
  if (nextYear < configuration.classicalStartYear)
    return;
  for (ProvinceId provinceId = 0;
       provinceId < static_cast<ProvinceId>(state.provinces.size());
       ++provinceId) {
    const auto *province = state::findProvince(state, provinceId);
    if (!province)
      continue;
    if (province->religion == NoReligion &&
        chance(configuration.religionEmergenceChance * centuries)) {
      const auto religionId = nextReligion++;
      append({nextYear, EventType::CreateReligion, provinceId, -1, NoPolity,
              NoPolity, -1, religionId, 0.0, 0.0, "religion emergence", -1,
              randomColour()});
      append({nextYear, EventType::SetReligion, provinceId, -1, NoPolity,
              NoPolity, -1, religionId, 0.0, 0.0, "religion adoption"});
    }
    if (province->religion != NoReligion &&
        chance(configuration.religionSplitChance * centuries)) {
      const auto religionId = nextReligion++;
      append({nextYear, EventType::CreateReligion, provinceId, -1, NoPolity,
              NoPolity, -1, religionId, 0.0, 0.0, "religion split",
              province->religion, randomColour()});
      append({nextYear, EventType::SetReligion, provinceId, -1, NoPolity,
              NoPolity, -1, religionId, 0.0, 0.0, "religion schism"});
    }
    for (const auto neighbourId : normalized.neighbours.at(provinceId)) {
      const auto *neighbour = state::findProvince(state, neighbourId);
      if (!neighbour)
        continue;
      if (province->religion == NoReligion &&
          neighbour->religion != NoReligion &&
          chance(configuration.religionSpreadChance * centuries)) {
        append({nextYear, EventType::SetReligion, provinceId, -1, NoPolity,
                NoPolity, -1, neighbour->religion, 0.0, 0.0,
                "religion spread"});
        break;
      }
      if (province->religion != NoReligion &&
          neighbour->religion != NoReligion &&
          province->religion != neighbour->religion &&
          chance(configuration.religionConversionChance * centuries)) {
        append({nextYear, EventType::SetReligion, provinceId, -1, NoPolity,
                NoPolity, -1, neighbour->religion, 0.0, 0.0,
                "religious consolidation"});
        break;
      }
      if (province->culture == neighbour->culture &&
          chance(configuration.cultureSplitChance * centuries)) {
        const auto cultureId = nextCulture++;
        append({nextYear, EventType::CreateCulture, provinceId, -1, NoPolity,
                NoPolity, cultureId, NoReligion, 0.0, 0.0, "culture split",
                province->culture, randomColour()});
        append({nextYear, EventType::SetCulture, provinceId, -1, NoPolity,
                NoPolity, cultureId, NoReligion, 0.0, 0.0,
                "cultural differentiation"});
        break;
      }
    }
  }
}

} // namespace Arda::Simulation::culture
