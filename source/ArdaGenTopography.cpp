#include "ArdaGen.h"
#include "civilisation/NaturalFeatures.h"
#include "civilisation/Topography.h"
#include "rendering/ArdaVisualisation.h"
#include "rendering/Png.h"
#include "utils/Cfg.h"
#include "utils/Logging.h"
namespace Logging = Fwg::Utils::Logging;
namespace Arda {
Fwg::Gfx::Image ArdaGen::mapTerrain() {
  return Fwg::Gfx::Image(Fwg::Cfg::Values().width, Fwg::Cfg::Values().height, 24);
}

void ArdaGen::refreshTerrain() {
  Civilization::updateTopographyClassifications(ardaData.civLayer,
                                               ardaData.areaData.regions);
  typeMap = mapTerrain();
}

void ArdaGen::genNaturalFeatures() {
  Fwg::Utils::Randomisation::resetRandomisation();
  // Reset only the supported non-location features. Settlements are independent.
  ardaData.civLayer.clear(Civilization::TopographyType::MARSH);
  ardaData.civLayer.clear(Civilization::TopographyType::WASTELAND);
  // detect marshes
  // Arda::NaturalFeatures::detectMarshes(terrainData, climateData,
  //                                     ardaData.civLayer,
  //                                     Fwg::Cfg::Values());
  // genWastelands(Fwg::Cfg::Values());
  refreshTerrain();
}

bool ArdaGen::loadNaturalFeatures(Fwg::Cfg &config,
                                  const Fwg::Gfx::Image &inputFeatures) {
  if (!config.validateResolution(inputFeatures.width(), inputFeatures.height()) ||
      inputFeatures.width() != config.width ||
      inputFeatures.height() != config.height ||
      inputFeatures.size() != config.processingArea) {
    Logging::logLine("Topography image does not match map dimensions");
    return false;
  }
  // Decode separately so imports replace only non-location features.
  Civilization::CivilizationLayer imported;
  Arda::NaturalFeatures::loadNaturalFeatures(config, inputFeatures, imported);
  for (const auto type : {Civilization::TopographyType::MARSH,
                          Civilization::TopographyType::WASTELAND}) {
    ardaData.civLayer.clear(type);
    for (const int pixel : imported.getAll(type))
      ardaData.civLayer.set(pixel, type);
  }
  refreshTerrain();
  return true;
}

bool ArdaGen::genWastelands(Fwg::Cfg &config) {
  Arda::NaturalFeatures::detectWastelands(terrainData, climateData,
                                          ardaData.areaData.regions,
                                          ardaData.civLayer, config);
  auto worldOverlayMap = Arda::Gfx::displayWorldOverlayMap(
      climateData, worldMap, ardaData.civLayer, ardaConfig.civilizationConfig,
      config.colours.at("wasteland"));
  Fwg::Gfx::Png::save(worldOverlayMap, config.mapsPath + "worldOverlayMap.png",
                      true, LCT_RGBA, 8, 255, config.username);

  return true;
}
} // namespace Arda
