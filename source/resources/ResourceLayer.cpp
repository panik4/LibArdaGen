#include "resources/ResourceLayer.h"
#include "resources/ResourceGeneration.h"
namespace Arda::Resources {
std::vector<float> generateResourceLayer(const Utils::ResConfig &config,
                                         int seed,
                                         const Fwg::Areas::AreaData &areas,
                                         Fwg::Climate::ClimateData &climate) {
  std::vector<float> resPrev;
  if (config.random) {
    resPrev = Fwg::Resources::randomResourceLayer(
        config.name, static_cast<float>(config.noiseConfig.fractalFrequency),
        config.noiseConfig.tanFactor, config.noiseConfig.cutOff,
        config.noiseConfig.mountainBonus, seed);
  } else if (config.considerSea) {
    resPrev = Fwg::Resources::coastDependentLayer(
        config.name, static_cast<float>(config.oceanFactor),
        static_cast<float>(config.lakeFactor), areas.provinces);
  } else {
    resPrev = Fwg::Resources::climateDependentLayer(
        config.name, static_cast<float>(config.noiseConfig.fractalFrequency),
        config.noiseConfig.tanFactor, config.noiseConfig.mountainBonus,
        config.considerClimate, config.climateEffects, config.considerTrees,
        config.treeEffects, climate);
  }

  return resPrev;
}
} // namespace Arda::Resources
