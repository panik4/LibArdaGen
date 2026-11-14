#include "ArdaGen.h"
#include "civilisation/NaturalFeatures.h"
#include "civilisation/Topography.h"
#include "rendering/ArdaVisualisation.h"
#include "rendering/Png.h"
#include "utils/ArdaPrerequisiteChecker.h"
#include "utils/Cfg.h"
#include "utils/Logging.h"
namespace Logging = Fwg::Utils::Logging;
namespace Arda {
void ArdaGen::mapTerrain() {}

void ArdaGen::refreshTerrain() {
  invalidateEconomy();
  Civilization::updateTopographyClassifications(ardaData.civLayer,
                                                ardaData.areaData.regions);
  mapTerrain();
  if (!refreshEconomy())
    throw std::runtime_error("Economy refresh failed after topography update");
}

bool ArdaGen::genNaturalFeatures() {
  invalidateNaturalFeatures();
  try {
    const auto prerequisites =
        PrerequisiteChecker::canGenerateNaturalFeatures(*this);
    if (!prerequisites.ready()) {
      prerequisites.logMissing("generating natural features");
      return false;
    }
    Fwg::Utils::Randomisation::resetRandomisation();
    // Reset only the supported non-location features. Settlements are
    // independent.
    // detect marshes
    // Arda::NaturalFeatures::detectMarshes(terrainData, climateData,
    //                                     ardaData.civLayer,
    //                                     Fwg::Cfg::Values());
    // genWastelands(Fwg::Cfg::Values());
    refreshTerrain();
    setArdaAvailability(&ArdaGenerationState::naturalFeatures,
                        Fwg::Availability::Available);
    return true;
  } catch (const std::exception &error) {
    Logging::logLine("Natural feature generation failed: ", error.what());
    return false;
  }
}

bool ArdaGen::loadNaturalFeatures(Fwg::Cfg &config,
                                  const Fwg::Gfx::Image &inputFeatures) {
  invalidateNaturalFeatures();
  try {
    const auto prerequisites =
        PrerequisiteChecker::canLoadNaturalFeatures(*this);
    if (!prerequisites.ready()) {
      prerequisites.logMissing("loading natural features");
      return false;
    }
    if (!config.validateResolution(inputFeatures.width(),
                                   inputFeatures.height()) ||
        inputFeatures.width() != config.width ||
        inputFeatures.height() != config.height ||
        inputFeatures.imageData.size() !=
            static_cast<size_t>(config.processingArea)) {
      Logging::logLine("Topography image does not match map dimensions");
      return false;
    }
    // Decode separately so imports replace only non-location features.
    Civilization::CivilizationLayer imported;
    Arda::NaturalFeatures::loadNaturalFeatures(config, inputFeatures, imported);
    for (const auto type : {Civilization::TopographyType::MARSH,
                            Civilization::TopographyType::WASTELAND}) {
      for (const int pixel : imported.getAll(type))
        ardaData.civLayer.set(pixel, type);
    }
    refreshTerrain();
    setArdaAvailability(&ArdaGenerationState::naturalFeatures,
                        Fwg::Availability::Available);
    return true;
  } catch (const std::exception &error) {
    Logging::logLine("Natural feature import failed: ", error.what());
    return false;
  }
}

bool ArdaGen::genWastelands(Fwg::Cfg &config) {
  invalidateNaturalFeatures();
  try {
    const auto prerequisites =
        PrerequisiteChecker::canGenerateWastelands(*this, config);
    if (!prerequisites.ready()) {
      prerequisites.logMissing("generating wastelands");
      return false;
    }
    const auto wastelands = Arda::NaturalFeatures::detectWastelands(
        terrainData, climateData, ardaData.areaData.regions, config);
    for (size_t pixel = 0; pixel < wastelands.size(); ++pixel)
      if (wastelands[pixel] > 0)
        ardaData.civLayer.set(static_cast<int>(pixel),
                              Civilization::TopographyType::WASTELAND);
    auto worldOverlayMap = Arda::Gfx::displayWorldOverlayMap(
        worldMap, ardaData.civLayer, ardaConfig.civilizationConfig,
        config.colours.at("wasteland"));
    Fwg::Gfx::Png::save(worldOverlayMap,
                        config.mapsPath + "worldOverlayMap.png", true, LCT_RGBA,
                        8, 255, config.username);

    refreshTerrain();
    setArdaAvailability(&ArdaGenerationState::naturalFeatures,
                        Fwg::Availability::Available);
    return true;
  } catch (const std::exception &error) {
    Logging::logLine("Wasteland generation failed: ", error.what());
    return false;
  }
}
} // namespace Arda
