#include "rendering/ArdaVisualisation.h"
#include "ArdaGen.h"
#include "civilisation/Topography.h"
#include "climate/ClimateGeneration.h"
#include "simulation/SimulationState.h"

namespace Arda::Gfx {
Fwg::Gfx::Image displayPolities(
    const Simulation::State &state,
    const std::map<Simulation::ProvinceId, std::shared_ptr<ArdaProvince>>
        &provinces,
    const Fwg::Gfx::Image &baseMap) {
  auto image = baseMap;
  for (const auto &[id, province] : provinces) {
    if (!province)
      continue;
    const auto *entry = Simulation::state::findProvince(state, id);
    const auto *owner =
        entry ? Simulation::state::findPolity(state, entry->owner) : nullptr;
    if (!owner)
      continue;
    for (int pixel : province->pixels)
      if (pixel >= 0 && static_cast<size_t>(pixel) < image.size())
        image.setColourAtIndex(pixel, owner->colour);
  }
  return image;
}
Fwg::Gfx::Image displayWorldMap(const ArdaGen &generator,
                                const Fwg::Cfg &config, bool includeRivers) {
  if (!generator.hasWorldImageData(config))
    return {};
  Fwg::Gfx::Image seasonal(config.width, config.height, 24);
  Fwg::Climate::Ecology::seasonalMaps(
      generator.climateData, seasonal, config.climateConfig,
      config.climateGenerationContext(), {},
      generator.ardaData.civLayer.effectiveCanopy);
  Fwg::Gfx::Climate::applyGroundAppearance(
      seasonal, generator.climateData, true, config.climateConfig,
      config.climateGenerationContext(), &generator.terrainData, false,
      config.seedConfig);
  const Fwg::Climate::ClimateData noRivers;
  return Fwg::Gfx::displayWorldMap(
      includeRivers && generator.hasRiversData(config) ? generator.climateData
                                                       : noRivers,
      seasonal, generator.terrainData.sobelData,
      generator.terrainData.elevationMeters, "", config.visualizationContext());
}
Fwg::Gfx::Image displayDevelopment(
    const std::vector<std::shared_ptr<Arda::ArdaProvince>> provinces) {
  auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image averageDevelopment(config.width, config.height, 24);
  for (const auto &province : provinces) {
    for (const auto pixel : province->getNonOwningPixelView()) {
      averageDevelopment.setColourAtIndex(
          pixel, (unsigned char)(province->averageDevelopment * 255.0f));
    }
  }
  if (config.debugLevel > 5)
    Fwg::Gfx::Png::save(averageDevelopment,
                        config.mapsPath + "world//development.png");
  return averageDevelopment;
}
Fwg::Gfx::Image displayPopulation(
    const std::vector<std::shared_ptr<Arda::ArdaProvince>> provinces) {
  const auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image populationMap(config.width, config.height, 24);
  populationMap.fill(Fwg::Gfx::Colour(0, 0, 0));
  for (const auto &prov : provinces) {
    if (prov->isSea())
      continue;
    for (const auto pixel : prov->getNonOwningPixelView()) {
      populationMap.setColourAtIndex(pixel, config.colours.at("population") *
                                                prov->populationDensity);
    }
  }
  return populationMap;
}
Fwg::Gfx::Image
displayTopography(const Arda::Civilization::CivilizationLayer &civLayer,
                  Fwg::Gfx::Image worldMap) {
  auto cityIndices = civLayer.getAll(Arda::Civilization::TopographyType::CITY);
  auto portcityIndices =
      civLayer.getAll(Arda::Civilization::TopographyType::PORTCITY);
  auto farmIndices =
      civLayer.getAll(Arda::Civilization::TopographyType::FARMLAND);
  auto marshIndices =
      civLayer.getAll(Arda::Civilization::TopographyType::MARSH);
  for (const auto pix : cityIndices) {
    worldMap.setColourAtIndex(
        pix, Fwg::Cfg::Values().topographyOverlayColours.at("urban"));
  }
  for (const auto pix : portcityIndices) {
    worldMap.setColourAtIndex(
        pix, Fwg::Cfg::Values().topographyOverlayColours.at("portcity"));
  }
  for (const auto pix : farmIndices) {
    worldMap.setColourAtIndex(
        pix, Fwg::Cfg::Values().topographyOverlayColours.at("agriculture"));
  }
  for (const auto pix : marshIndices) {
    worldMap.setColourAtIndex(
        pix, Fwg::Cfg::Values().topographyOverlayColours.at("marsh"));
  }
  return worldMap;
}
Fwg::Gfx::Image displayCultureGroups(
    const std::vector<std::shared_ptr<ArdaProvince>> &ardaProvinces) {
  auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image cultureMap(config.width, config.height, 24);
  for (auto &ardaProvince : ardaProvinces) {
    if (ardaProvince->isSea() || ardaProvince->isLake())
      continue;
    for (auto &culture : ardaProvince->cultures) {
      for (const auto pix : ardaProvince->getNonOwningPixelView()) {
        cultureMap.setColourAtIndex(pix,
                                    culture.first->cultureGroup->getColour());
      }
    }
  }

  Fwg::Gfx::Png::save(cultureMap,
                      Fwg::Cfg::Values().mapsPath + "world/cultureGroups.png");
  return cultureMap;
}

Fwg::Gfx::Image displayCultures(
    const std::vector<std::shared_ptr<ArdaProvince>> &ardaProvinces) {
  auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image cultureMap(config.width, config.height, 24);
  // now write the cultures to the culture map
  for (auto &ardaProvince : ardaProvinces) {
    if (ardaProvince->isSea() || ardaProvince->isLake())
      continue;
    for (auto &culture : ardaProvince->cultures) {
      for (const auto pix : ardaProvince->getNonOwningPixelView()) {
        cultureMap.setColourAtIndex(pix, culture.first->colour);
      }
    }
  }

  Fwg::Gfx::Png::save(cultureMap,
                      Fwg::Cfg::Values().mapsPath + "world/cultures.png");
  return cultureMap;
}

Fwg::Gfx::Image displayReligions(
    const std::vector<std::shared_ptr<ArdaProvince>> &ardaProvinces) {
  auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image religionMap(config.width, config.height, 24);
  // now write the cultures to the culture map
  for (auto &ardaProvince : ardaProvinces) {
    if (ardaProvince->isSea() || ardaProvince->isLake())
      continue;
    for (auto &religion : ardaProvince->religions) {
      for (const auto pix : ardaProvince->getNonOwningPixelView()) {
        religionMap.setColourAtIndex(pix, religion.first->colour);
      }
    }
  }

  Fwg::Gfx::Png::save(religionMap,
                      Fwg::Cfg::Values().mapsPath + "world/religions.png");
  return religionMap;
}

Fwg::Gfx::Image displayLanguageGroups(
    const std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions) {
  auto &config = Fwg::Cfg::Values();
  Fwg::Gfx::Image languageMap(config.width, config.height, 24);

  return Fwg::Gfx::Image();
}

Fwg::Gfx::Image
displayLocations(std::vector<std::shared_ptr<Fwg::Areas::Region>> &regions,
                 Fwg::Gfx::Image worldMap) {
  const auto &overlayColours = Fwg::Cfg::Values().topographyOverlayColours;
  for (auto &region : regions) {
    for (auto &location : region->locations) {
      const char *colourKey = nullptr;
      switch (location->type) {
      case Fwg::Civilization::LocationType::Farm:
        colourKey = "agriculture";
        break;
      case Fwg::Civilization::LocationType::Forest:
        colourKey = "forestry";
        break;
      case Fwg::Civilization::LocationType::Mine:
        colourKey = "mining";
        break;
      case Fwg::Civilization::LocationType::Port:
        colourKey = "portcity";
        break;
      case Fwg::Civilization::LocationType::WaterPort:
        colourKey = "waterPort";
        break;
      case Fwg::Civilization::LocationType::WaterNode:
        colourKey = "waterNode";
        break;
      case Fwg::Civilization::LocationType::City:
        colourKey = "urban";
        break;
      default:
        continue;
      }
      for (auto pixel : location->pixels) {
        worldMap.setColourAtIndex(pixel, overlayColours.at(colourKey));
      }
    }
  }
  return worldMap;
}

Fwg::Gfx::Image displayConnections(
    const std::vector<std::shared_ptr<Fwg::Areas::Region>> &regions,
    Fwg::Gfx::Image connectionMap) {
  auto &config = Fwg::Cfg::Values();
  // now visualise connections again
  for (auto &region : regions) {
    for (auto &loc : region->locations) {
      for (auto &conn : loc->connections) {
        if (conn.second.source.expired() || conn.second.destination.expired() ||
            conn.second.startPixel < 0 || conn.second.endPixel < 0 ||
            conn.second.startPixel >= connectionMap.size() ||
            conn.second.endPixel >= connectionMap.size())
          continue;
        for (int x = 0; x < conn.second.connectingPixels.size(); x++) {
          connectionMap.setColourAtIndex(conn.second.connectingPixels[x],
                                         {255, 255, 255 - x});
        }
        // Paint sourceLoc and destLoc
        connectionMap.setColourAtIndex(conn.second.startPixel, {0, 255, 255});
        connectionMap.setColourAtIndex(conn.second.endPixel, {255, 0, 0});
      }
    }
  }

  Fwg::Gfx::Png::save(connectionMap, config.mapsPath + "world/connections.png");
  return connectionMap;
}

Fwg::Gfx::Image
displayWorldOverlayMap(const Fwg::Gfx::Image &worldMap,
                       const Arda::Civilization::CivilizationLayer &civLayer,
                       const Arda::Civilization::CivilizationConfig &config,
                       const Fwg::Gfx::Colour &wastelandColour) {
  Fwg::Utils::Logging::logLine("Visualising World Overlay Map");

  // overlay the wasteland on the world map
  Fwg::Gfx::Image overlayMap(worldMap);
  for (size_t i = 0; i < civLayer.wastelandChance.size(); i++) {
    if (civLayer.wastelandChance[i] > config.wastelandThreshold) {
      overlayMap.setColourAtIndex(
          i, overlayMap[i] * 0.5f +
                 wastelandColour * (0.5f * civLayer.wastelandChance[i]));
    }
  }

  return overlayMap;
}

Fwg::Gfx::Image generateStrategicRegionTemplate(
    const std::vector<std::shared_ptr<Fwg::Areas::Region>> &regions) {
  const auto &cfg = Fwg::Cfg::Values();
  Fwg::Gfx::Image resultImage(cfg.width, cfg.height, 24);
  const Fwg::Areas::AreaGenerationContext areaContext(
      cfg.areaConfig, cfg.width, cfg.height, cfg.baseArea,
      cfg.terrainConfig.landPercentage);
  Fwg::Gfx::regionMap(regions, resultImage, areaContext);
  Fwg::Gfx::applyAreaBorders(resultImage, regions, {255, 255, 255});

  Fwg::Gfx::Png::save(
      resultImage, cfg.mapsPath + "areas/strategicRegionTemplate.png", false);
  return resultImage;
}

Fwg::Gfx::Image visualiseStrategicRegions(
    Fwg::Gfx::Image &superRegionMap,
    const std::vector<std::shared_ptr<Arda::SuperRegion>> &superRegions,
    const int ID) {
  if (!superRegionMap.initialised()) {
    superRegionMap = Fwg::Gfx::Image(Fwg::Cfg::Values().width,
                                     Fwg::Cfg::Values().height, 24);
  }
  if (ID > -1) {
    auto &strat = superRegions[ID];
    for (auto &reg : strat->ardaRegions) {
      for (auto &prov : reg->ardaProvinces) {
        for (auto &pix : prov->pixels) {
          superRegionMap.setColourAtIndex(pix, strat->colour);
        }
      }
      for (auto &pix : reg->borderPixels) {
        superRegionMap.setColourAtIndex(pix, strat->colour * 0.5);
      }
    }
  } else {
    for (auto &strat : superRegions) {

      for (auto &reg : strat->ardaRegions) {
        for (auto &prov : reg->ardaProvinces) {
          for (auto &pix : prov->pixels) {
            superRegionMap.setColourAtIndex(pix, strat->colour);
          }
        }
        for (auto &pix : reg->borderPixels) {
          if (strat->centerOutsidePixels) {
            superRegionMap.setColourAtIndex(pix,
                                            Fwg::Gfx::Colour(255, 255, 255));
          } else {
            superRegionMap.setColourAtIndex(pix, strat->colour * 0.5);
          }
        }
      }
    }
    Fwg::Gfx::Png::save(superRegionMap,
                        Fwg::Cfg::Values().mapsPath + "areas/superRegions.png");
  }
  return superRegionMap;
}

Fwg::Gfx::Image
visualiseRegions(const std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions) {
  auto regionMap =
      Fwg::Gfx::Image(Fwg::Cfg::Values().width, Fwg::Cfg::Values().height, 24);

  for (const auto &region : ardaRegions) {
    for (const auto pix : region->getNonOwningPixelView()) {
      regionMap.setColourAtIndex(pix, region->colour);
    }
  }
  return regionMap;
}

Fwg::Gfx::Image visualiseCountries(
    const std::map<std::string, std::shared_ptr<Country>> &countries) {
  Fwg::Utils::Logging::logLine("Drawing borders");
  auto &config = Fwg::Cfg::Values();
  auto countryBmp = Fwg::Gfx::Image(config.width, config.height, 24);

  for (auto &country : countries) {
    for (auto &region : country.second->ownedRegions) {
      auto countryColour = country.second->colour;
      // Fill provinces
      for (const auto &prov : region->ardaProvinces) {
        for (const auto pix : prov->getNonOwningPixelView()) {
          countryBmp.setColourAtIndex(pix, countryColour);
        }
      }
    }
  }

  return countryBmp;
}

Fwg::Gfx::Image
displayTerrainTypes(const std::vector<std::shared_ptr<ArdaProvince>> &provinces,
                    int width, int height,
                    const std::map<std::string, Fwg::Gfx::Colour> &palette) {
  Fwg::Gfx::Image image(width, height, 24);
  for (const auto &province : provinces) {
    const auto colour = palette.at(province->terrainType);
    for (int pixel : province->pixels)
      image.setColourAtIndex(pixel, colour);
  }
  return image;
}
} // namespace Arda::Gfx
