#pragma once
#include "civilization/Location.h"
#include "utils/PrerequisiteChecker.h"

namespace Arda {
class ArdaGen;
class PrerequisiteChecker {
public:
  static Fwg::PrerequisiteResult canPrepareScenario(const ArdaGen &,
                                                    const Fwg::Cfg &);
  static Fwg::Prerequisite mappedAreas(const ArdaGen &);
  static Fwg::Prerequisite development(const ArdaGen &);
  static Fwg::Prerequisite population(const ArdaGen &);
  static Fwg::Prerequisite economy(const ArdaGen &);
  static Fwg::Prerequisite cultures(const ArdaGen &);
  static Fwg::Prerequisite naturalFeatures(const ArdaGen &);
  static Fwg::Prerequisite locations(const ArdaGen &);
  static Fwg::Prerequisite simulation(const ArdaGen &);
  static Fwg::Prerequisite civilisation(const ArdaGen &);
  static Fwg::Prerequisite countries(const ArdaGen &);
  static Fwg::Prerequisite strategicRegions(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateDevelopment(const ArdaGen &,
                                                        const Fwg::Cfg &);
  static Fwg::PrerequisiteResult canLoadDevelopment(const ArdaGen &);
  static Fwg::PrerequisiteResult canDeriveDevelopment(const ArdaGen &);
  static Fwg::PrerequisiteResult canGeneratePopulation(const ArdaGen &,
                                                       const Fwg::Cfg &);
  static Fwg::PrerequisiteResult canLoadPopulation(const ArdaGen &);
  static Fwg::PrerequisiteResult canDerivePopulation(const ArdaGen &);
  static Fwg::PrerequisiteResult canEditPopulation(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateEconomy(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateCultures(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadCultures(const ArdaGen &);
  static Fwg::PrerequisiteResult canDeriveCultures(const ArdaGen &);
  static Fwg::PrerequisiteResult canSaveCultureGroupState(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadCultureGroupState(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateNaturalFeatures(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadNaturalFeatures(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateWastelands(const ArdaGen &,
                                                       const Fwg::Cfg &);
  static Fwg::PrerequisiteResult canGenerateCivilisation(const ArdaGen &,
                                                         const Fwg::Cfg &);
  static Fwg::PrerequisiteResult canClearLocations(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadLocations(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateLocations(const ArdaGen &,
                                                      const Fwg::Cfg &);
  static Fwg::PrerequisiteResult
  canGenerateLocationType(const ArdaGen &, const Fwg::Cfg &,
                          Fwg::Civilization::LocationType);
  static Fwg::PrerequisiteResult canGenerateCountries(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadCountries(const ArdaGen &);
  static Fwg::PrerequisiteResult canDeriveCountries(const ArdaGen &);
  static Fwg::PrerequisiteResult canGenerateStrategicRegions(const ArdaGen &);
  static Fwg::PrerequisiteResult canLoadStrategicRegions(const ArdaGen &);
};
} // namespace Arda
