#include "utils/ArdaPrerequisiteChecker.h"
#include "ArdaGen.h"
#include "utils/Cfg.h"
#include <algorithm>

namespace Arda {
using Fwg::PrerequisiteResult;
using Base = Fwg::PrerequisiteChecker;

PrerequisiteResult
PrerequisiteChecker::canPrepareScenario(const ArdaGen &g, const Fwg::Cfg &cfg) {
  return Base::check({Base::heightmap(g, cfg),
                      {"Climate Image", "Generate the climate image first",
                       g.hasClimateImageData(cfg)},
                      Base::provinceImage(g, cfg),
                      {"Region Image", "Generate the region image first",
                       g.hasRegionImageData(cfg)},
                      Base::worldImage(g, cfg),
                      Base::provinces(g, cfg),
                      Base::regions(g, cfg)});
}

Fwg::Prerequisite PrerequisiteChecker::mappedAreas(const ArdaGen &g) {
  return {"Mapped Areas", "Map areas to Arda data first", g.hasMappedAreas()};
}
Fwg::Prerequisite PrerequisiteChecker::development(const ArdaGen &g) {
  return {"Development", "Generate development first", g.hasDevelopmentData()};
}
Fwg::Prerequisite PrerequisiteChecker::population(const ArdaGen &g) {
  return {"Population", "Generate population first", g.hasPopulationData()};
}
Fwg::Prerequisite PrerequisiteChecker::economy(const ArdaGen &g) {
  return {"Economy", "Generate economy first", g.hasEconomyData()};
}
Fwg::Prerequisite PrerequisiteChecker::cultures(const ArdaGen &g) {
  return {"Cultures", "Generate cultures first", g.hasCultureData()};
}
Fwg::Prerequisite PrerequisiteChecker::naturalFeatures(const ArdaGen &g) {
  return {"Natural Features", "Generate natural features first",
          g.hasNaturalFeaturesData()};
}
Fwg::Prerequisite PrerequisiteChecker::locations(const ArdaGen &g) {
  return {"Locations", "Generate locations first", g.hasLocationData()};
}
Fwg::Prerequisite PrerequisiteChecker::simulation(const ArdaGen &g) {
  return {"Simulation", "Generate simulation output first",
          g.hasSimulationData()};
}
Fwg::Prerequisite PrerequisiteChecker::civilisation(const ArdaGen &g) {
  return {"Civilisation", "Complete civilisation generation first",
          g.hasCivilisationData()};
}
Fwg::Prerequisite PrerequisiteChecker::countries(const ArdaGen &g) {
  return {"Countries", "Generate countries first",
          !g.ardaData.countries.empty()};
}
Fwg::Prerequisite PrerequisiteChecker::strategicRegions(const ArdaGen &g) {
  return {"Strategic Regions", "Generate strategic regions first",
          !g.ardaData.areaData.superRegions.empty()};
}
PrerequisiteResult
PrerequisiteChecker::canGenerateDevelopment(const ArdaGen &g,
                                            const Fwg::Cfg &cfg) {
  return Base::check({mappedAreas(g), Base::habitability(g, cfg)});
}
PrerequisiteResult PrerequisiteChecker::canLoadDevelopment(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canDeriveDevelopment(const ArdaGen &g) {
  return Base::check({simulation(g)});
}
PrerequisiteResult
PrerequisiteChecker::canGeneratePopulation(const ArdaGen &g,
                                           const Fwg::Cfg &cfg) {
  return Base::check(
      {mappedAreas(g), development(g), Base::habitability(g, cfg)});
}
PrerequisiteResult PrerequisiteChecker::canLoadPopulation(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canDerivePopulation(const ArdaGen &g) {
  return Base::check({simulation(g)});
}
PrerequisiteResult PrerequisiteChecker::canEditPopulation(const ArdaGen &g) {
  return Base::check({population(g)});
}
PrerequisiteResult PrerequisiteChecker::canGenerateEconomy(const ArdaGen &g) {
  return Base::check({development(g), population(g)});
}
PrerequisiteResult PrerequisiteChecker::canGenerateCultures(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canLoadCultures(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canDeriveCultures(const ArdaGen &g) {
  return Base::check({simulation(g)});
}
PrerequisiteResult
PrerequisiteChecker::canSaveCultureGroupState(const ArdaGen &g) {
  return Base::check({cultures(g)});
}
PrerequisiteResult
PrerequisiteChecker::canLoadCultureGroupState(const ArdaGen &g) {
  return Base::check({cultures(g)});
}
PrerequisiteResult
PrerequisiteChecker::canGenerateNaturalFeatures(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult
PrerequisiteChecker::canLoadNaturalFeatures(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult
PrerequisiteChecker::canGenerateWastelands(const ArdaGen &g,
                                           const Fwg::Cfg &cfg) {
  return Base::check({mappedAreas(g), Base::habitability(g, cfg),
                      Base::climate(g, cfg), Base::worldImage(g, cfg)});
}
PrerequisiteResult
PrerequisiteChecker::canGenerateCivilisation(const ArdaGen &g,
                                             const Fwg::Cfg &cfg) {
  return Base::check({mappedAreas(g),
                      {"Mapped Continents", "Map continents before simulation",
                       !g.ardaData.areaData.continents.empty()},
                      Base::climate(g, cfg),
                      Base::habitability(g, cfg),
                      Base::annualPrecipitation(g, cfg),
                      Base::temperature(g, cfg)});
}
PrerequisiteResult PrerequisiteChecker::canClearLocations(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canLoadLocations(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canGenerateLocationType(
    const ArdaGen &g, const Fwg::Cfg &cfg,
    Fwg::Civilization::LocationType type) {
  using Fwg::Civilization::LocationType;
  const auto &options = g.ardaConfig.locationConfig;
  const int count = type == LocationType::City   ? options.citiesPerRegion
                    : type == LocationType::Port ? options.portsPerRegion
                    : type == LocationType::Farm ? options.agriculturePerRegion
                    : type == LocationType::Forest ? options.forestryPerRegion
                                                   : options.miningPerRegion;
  if (count <= 0)
    return Base::check({mappedAreas(g)});
  const auto input =
      type == LocationType::Forest ? Base::forests(g, cfg)
      : type == LocationType::Mine
          ? Fwg::Prerequisite{"Landform IDs", "Generate landforms before mines",
                              g.terrainData.landFormIds.size() ==
                                  static_cast<size_t>(cfg.processingArea)}
          : Fwg::Prerequisite{"Arable Land",
                              "Generate arable land before locations",
                              g.hasArableLandData(cfg)};
  return Base::check({mappedAreas(g), development(g), input});
}
PrerequisiteResult
PrerequisiteChecker::canGenerateLocations(const ArdaGen &g,
                                          const Fwg::Cfg &cfg) {
  using Fwg::Civilization::LocationType;
  PrerequisiteResult result;
  for (const auto type :
       {LocationType::City, LocationType::Port, LocationType::Farm,
        LocationType::Mine, LocationType::Forest}) {
    const auto category = canGenerateLocationType(g, cfg, type);
    for (const auto &missing : category.missing) {
      if (std::none_of(
              result.missing.begin(), result.missing.end(),
              [&](const auto &entry) { return entry.name == missing.name; }))
        result.missing.push_back(missing);
    }
  }
  return result;
}
PrerequisiteResult PrerequisiteChecker::canGenerateCountries(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canLoadCountries(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult PrerequisiteChecker::canDeriveCountries(const ArdaGen &g) {
  return Base::check({mappedAreas(g),
                      simulation(g),
                      {"Simulation Polities",
                       "Generate simulation polities before deriving countries",
                       !g.ardaData.simulationExport.polities.empty()}});
}
PrerequisiteResult
PrerequisiteChecker::canGenerateStrategicRegions(const ArdaGen &g) {
  return Base::check({mappedAreas(g)});
}
PrerequisiteResult
PrerequisiteChecker::canLoadStrategicRegions(const ArdaGen &g) {
  return Base::check({mappedAreas(g), Base::landforms(g, Fwg::Cfg::Values())});
}
} // namespace Arda
