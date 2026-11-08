#include "ArdaGen.h"
#include "simulation/SimulationArtifactWriter.h"
#include "simulation/SimulationExporter.h"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
namespace Logging = Fwg::Utils::Logging;
namespace Arda {
using namespace Fwg::Gfx;

namespace {
std::string encodeSidecarField(const std::string &value) {
  std::string encoded;
  encoded.reserve(value.size());
  for (const unsigned char character : value) {
    if (character == '%' || character == '\t' || character == '\n' ||
        character == '\r') {
      constexpr char hex[] = "0123456789ABCDEF";
      encoded.push_back('%');
      encoded.push_back(hex[character >> 4]);
      encoded.push_back(hex[character & 0x0F]);
    } else {
      encoded.push_back(static_cast<char>(character));
    }
  }
  return encoded;
}

bool decodeSidecarField(const std::string &value, std::string &decoded) {
  decoded.clear();
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] != '%') {
      decoded.push_back(value[i]);
      continue;
    }
    if (i + 2 >= value.size())
      return false;
    const auto hexValue = [](char character) -> int {
      if (character >= '0' && character <= '9')
        return character - '0';
      if (character >= 'A' && character <= 'F')
        return character - 'A' + 10;
      if (character >= 'a' && character <= 'f')
        return character - 'a' + 10;
      return -1;
    };
    const int high = hexValue(value[i + 1]);
    const int low = hexValue(value[i + 2]);
    if (high < 0 || low < 0)
      return false;
    decoded.push_back(static_cast<char>((high << 4) | low));
    i += 2;
  }
  return true;
}

std::vector<std::string> splitSidecarFields(const std::string &line) {
  std::vector<std::string> fields;
  std::istringstream stream(line);
  std::string field;
  while (std::getline(stream, field, '\t'))
    fields.push_back(std::move(field));
  if (!line.empty() && line.back() == '\t')
    fields.emplace_back();
  return fields;
}

} // namespace

void ArdaGen::resetGeneratedLanguageWords(
    const Civilization::CivilizationData &civData) {
  for (const auto &culture : civData.cultures) {
    if (culture && culture->language)
      culture->language->resetGeneratedWords();
  }
}

bool ArdaGen::saveCultureGroupState(const std::string &path) const {
  std::ofstream output(path, std::ios::trunc);
  if (!output)
    return false;

  output << "ARDA_CULTURE_GROUPS\t1\n";
  for (std::size_t groupIndex = 0;
       groupIndex < ardaData.civData.cultureGroups.size(); ++groupIndex) {
    const auto &group = ardaData.civData.cultureGroups[groupIndex];
    if (!group)
      continue;
    const auto colour = group->getColour();
    const auto centre = group->getCenter();
    std::vector<std::string> datasets;
    const auto languageGroup = group->getLanguageGroup();
    if (languageGroup)
      datasets = languageGroup->mergedDataset.influences;

    output << "GROUP\t" << groupIndex << '\t'
           << encodeSidecarField(group->getName()) << '\t'
           << (centre ? centre->ID : -1) << '\t'
           << static_cast<int>(colour.getRed()) << '\t'
           << static_cast<int>(colour.getGreen()) << '\t'
           << static_cast<int>(colour.getBlue()) << '\t' << datasets.size();
    for (const auto &dataset : datasets)
      output << '\t' << encodeSidecarField(dataset);
    output << '\n';
  }
  return output.good();
}

bool ArdaGen::loadCultureGroupState(const std::string &path) {
  std::ifstream input(path);
  if (!input)
    return false;

  LanguageGenerator sidecarLanguageGenerator(Fwg::Cfg::Values().resourcePath +
                                             "/names/languageGroups/");

  std::string line;
  if (!std::getline(input, line) || line != "ARDA_CULTURE_GROUPS\t1")
    return false;

  struct CultureGroupState {
    std::size_t groupIndex;
    std::string name;
    int centreProvinceId;
    Fwg::Gfx::Colour colour;
    std::vector<std::string> datasets;
  };
  std::vector<CultureGroupState> states;
  while (std::getline(input, line)) {
    if (line.empty())
      continue;
    const auto fields = splitSidecarFields(line);
    if (fields.size() < 8 || fields[0] != "GROUP")
      return false;

    CultureGroupState state;
    int red = 0;
    int green = 0;
    int blue = 0;
    std::size_t datasetCount = 0;
    try {
      state.groupIndex = std::stoul(fields[1]);
      if (!decodeSidecarField(fields[2], state.name))
        return false;
      state.centreProvinceId = std::stoi(fields[3]);
      red = std::stoi(fields[4]);
      green = std::stoi(fields[5]);
      blue = std::stoi(fields[6]);
      datasetCount = std::stoul(fields[7]);
    } catch (const std::exception &) {
      return false;
    }
    if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 ||
        blue > 255 || fields.size() != datasetCount + 8 ||
        state.groupIndex >= ardaData.civData.cultureGroups.size())
      return false;
    state.colour = Fwg::Gfx::Colour(red, green, blue);
    for (std::size_t i = 0; i < datasetCount; ++i) {
      std::string dataset;
      if (!decodeSidecarField(fields[i + 8], dataset) || dataset.empty())
        return false;
      state.datasets.push_back(std::move(dataset));
    }
    states.push_back(std::move(state));
  }
  // if (states.size() != civData.cultureGroups.size())
  //   return false;

  std::vector<std::shared_ptr<LanguageGroup>> languageGroups;
  languageGroups.resize(states.size());
  std::vector<bool> groupSeen(ardaData.civData.cultureGroups.size(), false);
  for (const auto &state : states) {
    if (state.groupIndex >= groupSeen.size() || groupSeen[state.groupIndex])
      return false;
    groupSeen[state.groupIndex] = true;
  }
  if (std::find(groupSeen.begin(), groupSeen.end(), false) != groupSeen.end())
    return false;

  std::fill(groupSeen.begin(), groupSeen.end(), false);
  for (const auto &state : states) {
    const auto &group = ardaData.civData.cultureGroups[state.groupIndex];
    if (!group || groupSeen[state.groupIndex])
      return false;
    groupSeen[state.groupIndex] = true;
    const auto centre = group->getCenter();
    // if ((centre ? centre->ID : -1) != state.centreProvinceId)
    //   return false;
    for (const auto &dataset : state.datasets) {
      if (!sidecarLanguageGenerator.datasetsByLanguage.contains(dataset))
        return false;
    }
    std::vector<std::string> datasets = state.datasets;
    auto languageGroup = std::make_shared<
        LanguageGroup>(sidecarLanguageGenerator.generateLanguageGroup(
        ardaData.civData.cultureGroups[state.groupIndex]->getCultures().size(),
        datasets, Fwg::Cfg::Values().mapSeed));
    if (languageGroup->name.empty())
      return false;
    languageGroups[state.groupIndex] = std::move(languageGroup);
  }

  ardaData.civData.languageGroups.clear();
  for (const auto &state : states) {
    auto &group = ardaData.civData.cultureGroups[state.groupIndex];
    group->setColour(state.colour);
    group->setLanguageGroup(languageGroups[state.groupIndex]);
    ardaData.civData.languageGroups.push_back(languageGroups[state.groupIndex]);
  }

  nameCultureDependentAreas();
  return true;
}

ArdaGen::ArdaGen() {
  factories.provinceFactory = []() {
    return std::make_shared<Arda::ArdaProvince>();
  };
  factories.regionFactory = []() {
    return std::make_shared<Arda::ArdaRegion>();
  };
  factories.continentFactory = [](const std::vector<int> &pixels) {
    return std::make_shared<Arda::ArdaContinent>(pixels);
  };
  ardaFactories.superRegionFactory =
      []() -> std::shared_ptr<Arda::SuperRegion> {
    return std::make_shared<Arda::SuperRegion>();
  };
  ardaFactories.countryFactory = []() -> std::shared_ptr<Arda::Country> {
    return std::make_shared<Arda::Country>();
  };
}

ArdaGen::ArdaGen(const std::string &configSubFolder)
    : FastWorldGenerator(configSubFolder) {
  Fwg::Utils::Logging::logLine("ArdaGen::ArdaGen");
  Gfx::Flag::loadResources(Fwg::Cfg::Values().resourcePath);
  superRegionMap = Image(0, 0, 24);
  factories.provinceFactory = []() {
    return std::make_shared<Arda::ArdaProvince>();
  };
  factories.regionFactory = []() {
    return std::make_shared<Arda::ArdaRegion>();
  };
  factories.continentFactory = [](const std::vector<int> &pixels) {
    return std::make_shared<Arda::ArdaContinent>(pixels);
  };
  ardaFactories.superRegionFactory =
      []() -> std::shared_ptr<Arda::SuperRegion> {
    return std::make_shared<Arda::SuperRegion>();
  };
  ardaFactories.countryFactory = []() -> std::shared_ptr<Arda::Country> {
    return std::make_shared<Arda::Country>();
  };
  Fwg::Utils::Logging::logLine("ArdaGen::ArdaGen Done");
}

ArdaGen::ArdaGen(Fwg::FastWorldGenerator &fwg) : FastWorldGenerator(fwg) {
  factories.provinceFactory = []() {
    return std::make_shared<Arda::ArdaProvince>();
  };
  factories.regionFactory = []() {
    return std::make_shared<Arda::ArdaRegion>();
  };
  factories.continentFactory = [](const std::vector<int> &pixels) {
    return std::make_shared<Arda::ArdaContinent>(pixels);
  };
  ardaFactories.superRegionFactory =
      []() -> std::shared_ptr<Arda::SuperRegion> {
    return std::make_shared<Arda::SuperRegion>();
  };
  ardaFactories.countryFactory = []() -> std::shared_ptr<Arda::Country> {
    return std::make_shared<Arda::Country>();
  };
}

ArdaGen::~ArdaGen() {}

void ArdaGen::mapContinents() {
  Logging::logLine("Mapping Continents");
  ardaData.areaData.continents.clear();
  for (const auto &continent : this->areaData.continents) {
    // reinterpret FastWorldGen continent as ArdaContinent
    auto ardaContinent = std::dynamic_pointer_cast<ArdaContinent>(continent);
    ardaContinent->ardaProvinces.clear();
    ardaContinent->ardaRegions.clear();
    for (const auto &prov : ardaContinent->provinces) {
      ardaContinent->ardaProvinces.push_back(
          std::dynamic_pointer_cast<Arda::ArdaProvince>(prov));
    }
    for (const auto &region : ardaContinent->regions) {
      ardaContinent->ardaRegions.push_back(
          std::dynamic_pointer_cast<Arda::ArdaRegion>(region));
    }
    ardaData.areaData.continents.push_back(ardaContinent);
  }
}

void ArdaGen::mapRegions() {
  Logging::logLine("Mapping Regions");
  ardaData.areaData.regions.clear();

  for (auto &region : this->areaData.regions) {
    std::sort(region->provinces.begin(), region->provinces.end(),
              [](const std::shared_ptr<Fwg::Areas::Province> a,
                 const std::shared_ptr<Fwg::Areas::Province> b) {
                return (*a < *b);
              });
    auto ardaRegion = std::dynamic_pointer_cast<Arda::ArdaRegion>(region);
    ardaRegion->ardaProvinces.clear();

    for (auto &province : ardaRegion->provinces) {
      ardaRegion->ardaProvinces.push_back(
          ardaData.areaData.provinces[province->ID]);
    }
    // save game region
    ardaData.areaData.regions.push_back(ardaRegion);
  }
  // sort by Arda::ArdaProvince ID
  // std::sort(ardaRegions.begin(), ardaRegions.end(),
  //          [](auto l, auto r) { return *l < *r; });
  // check if we have the same amount of ardaProvinces as FastWorldGen provinces
  if (ardaData.areaData.provinces.size() != this->areaData.provinces.size())
    throw(std::runtime_error("Fatal: Lost provinces, terminating"));
  if (ardaData.areaData.regions.size() != this->areaData.regions.size())
    throw(std::runtime_error("Fatal: Lost regions, terminating"));
  for (const auto &ardaRegion : ardaData.areaData.regions) {
    if (ardaRegion->ID > ardaData.areaData.regions.size()) {
      throw(std::runtime_error("Fatal: Invalid region IDs, terminating"));
    }
  }
  applyRegionInput();
}

void ArdaGen::mapCountries() {}

void ArdaGen::applyRegionInput() {
  Fwg::Utils::ColourTMap<std::vector<std::string>> regionInputMap;
  if (regionMappingPath.size() && std::filesystem::exists(regionMappingPath)) {
    auto mappingFileLines = Fwg::Parsing::getLines(regionMappingPath);
    for (auto &line : mappingFileLines) {
      if (line.size()) {
        auto tokens = Fwg::Parsing::getTokens(line, ';');
        if (tokens.size() > 3) {
          auto colour = Fwg::Gfx::Colour(
              std::stoi(tokens[0]), std::stoi(tokens[1]), std::stoi(tokens[2]));
          regionInputMap.setValue(colour, tokens);
        }
      }
    }
  }
  for (auto &ardaRegion : this->ardaData.areaData.regions) {
    if (regionInputMap.contains(ardaRegion->colour)) {
      if (regionInputMap[ardaRegion->colour].size() > 3 &&
          regionInputMap[ardaRegion->colour][3].size()) {
        // get the predefined name
        ardaRegion->name = regionInputMap[ardaRegion->colour][3];
      }
      if (regionInputMap[ardaRegion->colour].size() > 4 &&
          regionInputMap[ardaRegion->colour][4].size()) {
        try {

          // get the predefined population
          ardaRegion->totalPopulation =
              stoi(regionInputMap[ardaRegion->colour][4]);
        } catch (std::exception &e) {
          Fwg::Utils::Logging::logLine(
              "ERROR: Some of the tokens can't be turned into a population "
              "number. The faulty token is ",
              regionInputMap[ardaRegion->colour][4]);
        }
      }
      ardaRegion->importLine(regionInputMap[ardaRegion->colour]);
    }
  }
  // debug visualisation of all regions, if coastal they are yellow, if sea they
  // are blue, if non-coastal they are green
  Image regionMap(Fwg::Cfg::Values().width, Fwg::Cfg::Values().height, 24);
  for (auto &ardaRegion : this->ardaData.areaData.regions) {
    for (auto &gameProv : ardaRegion->ardaProvinces) {
      for (auto &pix : gameProv->pixels) {
        if (ardaRegion->isSea()) {
          regionMap.setColourAtIndex(pix, Fwg::Cfg::Values().colours.at("sea"));

        } else if (ardaRegion->isCoastalToOcean() && !ardaRegion->isSea()) {
          regionMap.setColourAtIndex(pix,
                                     Fwg::Cfg::Values().colours.at("ores"));

        } else if (ardaRegion->isLake()) {
          regionMap.setColourAtIndex(pix,
                                     Fwg::Cfg::Values().colours.at("lake"));
        }

        else {
          regionMap.setColourAtIndex(pix,
                                     Fwg::Cfg::Values().colours.at("land"));
          if (gameProv->isCoastalToOcean()) {
            regionMap.setColourAtIndex(
                pix, Fwg::Cfg::Values().colours.at("autumnForest"));
          }
        }
      }
    }
  }
  Png::save(regionMap,
            Fwg::Cfg::Values().mapsPath + "debug/ardaRegionTypes.png", false);
}

void ArdaGen::applyCountryInput() {}

void ArdaGen::mapProvinces() {
  ardaData.areaData.provinces.clear();
  for (auto &prov : this->areaData.provinces) {
    // now create ardaProvinces from FastWorldGen provinces
    auto gP = std::dynamic_pointer_cast<Arda::ArdaProvince>(prov);
    ardaData.areaData.provinces.push_back(gP);
  }
}

bool ArdaGen::loadDevelopment(Fwg::Cfg &config, const std::string &path) {
  Civilization::loadDevelopment(
      Fwg::IO::Reader::readGenericImage(path, config.imageReadContext()),
      ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents);

  genEconomyData();
  return true;
}
bool ArdaGen::genDevelopment(Fwg::Cfg &config) {
  Fwg::Utils::Randomisation::resetRandomisation();
  ardaConfig.civilizationConfig.validate();
  Civilization::generateDevelopment(
      ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents, ardaConfig.civilizationConfig,
      config.civilizationGenerationContext());
  genEconomyData();
  return true;
}
bool ArdaGen::deriveDevelopment(Fwg::Cfg &config) {
  Fwg::Utils::Randomisation::resetRandomisation();
  Civilization::deriveDevelopment(
      ardaData.simulationExport, ardaData.areaData.provinces,
      ardaData.areaData.regions, ardaData.areaData.continents);
  genEconomyData();
  return true;
}

bool ArdaGen::loadPopulation(Fwg::Cfg &config,
                             const Fwg::Gfx::Image &inputPop) {
  if (inputPop.width() != config.width || inputPop.height() != config.height ||
      inputPop.size() != config.processingArea)
    return false;
  ardaConfig.calculateTargetWorldPopulation();
  ardaData.civData.worldPopulationFactorSum = Civilization::loadPopulation(
      inputPop, ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents, ardaConfig.targetWorldPopulation);
  genEconomyData();

  return true;
}
bool ArdaGen::genPopulation(Fwg::Cfg &config) {
  Fwg::Utils::Randomisation::resetRandomisation();
  ardaConfig.calculateTargetWorldPopulation();
  Civilization::generatePopulation(
      ardaData.civData, ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents, ardaConfig.targetWorldPopulation,
      ardaConfig.civilizationConfig);
  genEconomyData();

  return true;
}
bool ArdaGen::derivePopulation(Fwg::Cfg &config) {
  Fwg::Utils::Randomisation::resetRandomisation();
  ardaConfig.calculateTargetWorldPopulation();
  Civilization::derivePopulation(
      ardaData.simulationExport, ardaData.civData, ardaData.areaData.provinces,
      ardaData.areaData.regions, ardaData.areaData.continents,
      ardaConfig.targetWorldPopulation);
  genEconomyData();
  return true;
}

void ArdaGen::setRegionPopulation(const std::shared_ptr<ArdaRegion> &region,
                                  double population) {
  if (!region || !std::isfinite(population) || population < 0 ||
      region->ardaProvinces.empty())
    throw std::invalid_argument("Invalid region population");
  double previous = 0;
  for (const auto &province : region->ardaProvinces)
    previous += province->population;
  for (const auto &province : region->ardaProvinces)
    province->population = previous > 0
                               ? population * province->population / previous
                               : population / region->ardaProvinces.size();
  region->totalPopulation = population;
  double total = 0;
  for (const auto &r : ardaData.areaData.regions)
    total += r->totalPopulation;
  for (const auto &province : ardaData.areaData.provinces)
    province->worldPopulationShare =
        total > 0 ? province->population / total : 0;
  for (const auto &continent : ardaData.areaData.continents) {
    double populationSum = 0;
    for (const auto &r : continent->ardaRegions)
      populationSum += r->totalPopulation;
    continent->worldPopulationShare = total > 0 ? populationSum / total : 0;
  }
  genEconomyData();
}

void ArdaGen::genEconomyData() {
  economyDataChanged();
  Fwg::Utils::Randomisation::resetRandomisation();
  ardaConfig.calculateTargetWorldGdp();
  Arda::Civilization::generateEconomyData(
      ardaData.civData, ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents, ardaConfig.targetWorldGdp);
  gatherStatistics();
}

void ArdaGen::genCultureData() {
  Fwg::Utils::Randomisation::resetRandomisation();
  Arda::Civilization::generateCultureData(
      ardaData.civData, ardaData.areaData.provinces, ardaData.areaData.regions,
      ardaData.areaData.continents, ardaData.areaData.superRegions);
  gatherStatistics();
}

bool ArdaGen::loadCultures(const Fwg::Gfx::Image &inputImage) {
  const auto &config = Fwg::Cfg::Values();
  if (!config.validateResolution(inputImage.width(), inputImage.height()) ||
      inputImage.size() != config.processingArea) {
    Fwg::Utils::Logging::logLine(
        "Resolution of culture map does not have correct resolution");
    return false;
  }
  if (!Arda::Civilization::loadCulturesFromImage(
          ardaData.civData, ardaData.areaData.provinces,
          ardaData.areaData.regions, inputImage))
    return false;

  Arda::Gfx::displayCultureGroups(ardaData.areaData.provinces);
  Arda::Gfx::displayCultures(ardaData.areaData.provinces);
  nameCultureDependentAreas();
  Arda::Areas::saveRegions(
      ardaData.areaData.regions, config.mapsPath + "areas/",
      Arda::Gfx::visualiseRegions(ardaData.areaData.regions));
  gatherStatistics();
  return true;
}

void ArdaGen::deriveCultureData() {
  Fwg::Utils::Randomisation::resetRandomisation();
  Arda::Civilization::deriveCultureData(
      ardaData.simulationExport, ardaData.civData, ardaData.areaData.provinces,
      ardaData.areaData.regions, ardaData.areaData.continents,
      ardaData.areaData.superRegions);
  gatherStatistics();
}

void ArdaGen::resetSimulationDerivedData() {
  for (auto &[tag, country] : ardaData.countries) {
    if (!country)
      continue;
    country->neighbourCountries.clear();
    country->ownedRegions.clear();
    country->ownedProvinces.clear();
  }
  for (auto &region : ardaData.areaData.regions) {
    if (!region)
      continue;
    region->owner.reset();
    region->cores.clear();
    region->claims.clear();
    region->assigned = false;
    region->resources.clear();
  }
  for (auto &province : ardaData.areaData.provinces)
    if (province)
      province->owner.clear();
  ardaData.countries.clear();
  ardaData.countriesByRank.clear();
  ardaData.countryImportanceScores.clear();
  ardaData.simulationExport = {};
  ardaStats.totalCountries = ardaStats.totalColonialCountries = 0;
  ardaStats.totalResources.clear();
  countryMap = {};
  invalidateGameSimulationData();
}

void ArdaGen::genCivilisationData() {
  resetSimulationDerivedData();
  economyDataChanged();
  Fwg::Utils::Randomisation::resetRandomisation();
  clearLocations();
  ardaConfig.calculateTargetWorldPopulation();
  ardaConfig.calculateTargetWorldGdp();

  Arda::Simulation::Configuration simulationConfiguration;
  simulationConfiguration.targetPolityCount =
      static_cast<size_t>(std::max(1, ardaConfig.numCountries));
  Arda::Simulation::HistorySimulation simulation{simulationConfiguration};
  const Arda::Simulation::Input input{ardaData.areaData.continents,
                                      &climateData, &terrainData};
  const auto result = simulation.runSimulation(input);
  std::vector<Arda::Simulation::ValidationError> exportErrors;
  simulation.writeArtifacts(input, result, worldMap,
                            Fwg::Cfg::Values().mapsPath + "simulation",
                            exportErrors);
  std::map<Arda::Simulation::ProvinceId, size_t> provinceAreas;
  for (const auto &province : ardaData.areaData.provinces)
    provinceAreas.emplace(province->ID, province->pixels.size());
  ardaData.simulationExport =
      Arda::Simulation::SimulationExporter::exportFinalState(
          result.finalState, simulation.getProvinceRegions(),
          result.polityHistory, result.events, result.wars, provinceAreas,
          simulation.getConfiguration());
  Arda::Simulation::artifacts::writePolityStatisticsCsv(
      ardaData.simulationExport,
      Fwg::Cfg::Values().mapsPath + "simulation/polity_statistics.csv",
      simulation.getConfiguration().startYear, exportErrors);

  Arda::Civilization::generateFullCivilisationData(
      ardaData.simulationExport, ardaData.areaData.regions,
      ardaData.areaData.provinces, ardaData.civData,
      ardaData.areaData.continents, ardaData.areaData.superRegions,
      ardaConfig.targetWorldPopulation, ardaConfig.targetWorldGdp);
  genLocations();
  gatherStatistics();
}

void ArdaGen::refreshCountryTerritories() {
  Countries::refreshTerritoryData(
      ardaData.countries, areaData.regions, ardaData.areaData.regions,
      ardaData.areaData.provinces, areaGenerationContext(Fwg::Cfg::Values()));
}
void ArdaGen::generateCountries(
    std::function<std::shared_ptr<Country>()> factory) {
  Fwg::Utils::Randomisation::resetRandomisation();

  std::filesystem::create_directory(Fwg::Cfg::Values().mapsPath + "countries");
  // generate country data
  if (factory != nullptr) {
    Arda::Countries::generateCountries(
        ardaConfig.generationAge, factory, ardaConfig.numCountries,
        ardaData.areaData.regions, ardaData.countries,
        ardaData.areaData.provinces, ardaData.civData, ardaData.nData);
  }
  //  first gather generic neighbours, they will be mapped to hoi4 countries
  //  in mapCountries
  refreshCountryTerritories();
  Fwg::Utils::Logging::logLine("Visualising Countries");
  visualiseCountries(countryMap, worldMap);
  Fwg::Gfx::Png::save(countryMap,
                      Fwg::Cfg::Values().mapsPath + "countries/countries.png");
  mapCountries();
  Arda::Countries::saveCountries(ardaData.countries,
                                 Fwg::Cfg::Values().mapsPath + "countries/");
}

void ArdaGen::loadCountries(std::function<std::shared_ptr<Country>()> factory,
                            const std::string &path) {
  // generate country data
  if (factory != nullptr) {
    Arda::Countries::loadCountriesFromText(
        ardaConfig.generationAge, factory, ardaData.areaData.regions,
        ardaData.countries, ardaData.civData, ardaData.nData,
        Fwg::Parsing::readFile(path));
  }
  refreshCountryTerritories();
  mapCountries();
  visualiseCountries(countryMap, worldMap);
}

void ArdaGen::loadCountries(std::function<std::shared_ptr<Country>()> factory,
                            const Fwg::Gfx::Image &inputImage) {
  // generate country data
  if (factory != nullptr) {
    Arda::Countries::loadCountries(
        ardaConfig.generationAge, factory, ardaData.areaData.regions,
        ardaData.countries, ardaData.civData, ardaData.nData, inputImage);
  }
  refreshCountryTerritories();
  mapCountries();
  visualiseCountries(countryMap, worldMap);
}

void ArdaGen::nameCultureDependentAreas() {
  resetGeneratedLanguageWords(ardaData.civData);
  Civilization::nameRegions(ardaData.areaData.regions);
  Civilization::nameContinents(ardaData.areaData.continents,
                               ardaData.areaData.regions);
  Civilization::nameSuperRegions(ardaData.areaData.superRegions,
                                 ardaData.areaData.regions);
  // nameCountries();
}

void ArdaGen::nameCountries() {
  resetGeneratedLanguageWords(ardaData.civData);
  for (auto &[tag, country] : ardaData.countries) {
    if (!country)
      continue;
    country->gatherCultureShares();
    const auto culture = country->getPrimaryCulture();
    if (!culture || !culture->language)
      continue;
    if (country->name.empty())
      country->name = culture->language->generateGenericCapitalizedWord();
    if (country->adjective.empty())
      country->adjective = culture->language->getAdjectiveForm(country->name);
  }
}

void ArdaGen::deriveCountries(
    std::function<std::shared_ptr<Country>()> factory) {
  // generate country data
  if (factory != nullptr) {
    Arda::Countries::deriveCountries(
        ardaData.simulationExport, ardaConfig.generationAge, factory,
        ardaConfig.numCountries, ardaData.areaData.regions, ardaData.countries,
        ardaData.areaData.provinces, ardaData.civData, ardaData.nData);
  }
  refreshCountryTerritories();
  mapCountries();
  visualiseCountries(countryMap, worldMap);
}

bool ArdaGen::generateStrategicRegions(
    std::function<std::shared_ptr<SuperRegion>()> factory) {
  Fwg::Utils::Randomisation::resetRandomisation();
  if (!Arda::Areas::generateStrategicRegions(
          factory, ardaData.areaData.superRegions, ardaData.areaData.regions,
          ardaConfig.superRegionFactor)) {
    ardaData.areaData.superRegions.clear();
    return false;
  }
  resetGeneratedLanguageWords(ardaData.civData);
  Civilization::nameSuperRegions(ardaData.areaData.superRegions,
                                 ardaData.areaData.regions);
  for (auto &region : ardaData.areaData.superRegions)
    region->refreshWeather();
  return true;
}

bool ArdaGen::loadStrategicRegions(
    std::function<std::shared_ptr<SuperRegion>()> factory,
    const Fwg::Gfx::Image &inputImage) {
  Fwg::Utils::Logging::logLine("Loading Strategic Regions from Image");
  if (!Arda::Areas::loadStrategicRegions(
          inputImage, factory, ardaData.areaData.superRegions,
          ardaData.areaData.regions, terrainData)) {
    ardaData.areaData.superRegions.clear();
    return false;
  }
  resetGeneratedLanguageWords(ardaData.civData);
  Civilization::nameSuperRegions(ardaData.areaData.superRegions,
                                 ardaData.areaData.regions);
  for (auto &region : ardaData.areaData.superRegions)
    region->refreshWeather();
  return true;
}

void ArdaGen::generateStateSpecifics() {
  Fwg::Utils::Randomisation::resetRandomisation();
  Arda::Areas::saveRegions(
      ardaData.areaData.regions, Fwg::Cfg::Values().mapsPath + "areas/",
      Arda::Gfx::visualiseRegions(ardaData.areaData.regions));
}

void ArdaGen::finaliseData() {}

Image ArdaGen::visualiseCountries(Fwg::Gfx::Image &countryBmp,
                                  const Fwg::Gfx::Image &worldMap,
                                  const int ID) {
  Logging::logLine("Drawing borders");
  auto &config = Fwg::Cfg::Values();
  const auto stateBorderColour = Fwg::Gfx::Colour(0, 0, 0);
  if (!countryBmp.initialised() || countryBmp.size() != config.processingArea ||
      countryBmp.width() != config.width ||
      countryBmp.height() != config.height) {
    countryBmp = Image(config.width, config.height, 24);
  }
  if (ID > -1) {
    const auto &region = ardaData.areaData.regions[ID];
    Fwg::Gfx::Colour countryColour(0, 0, 0);

    if (region->owner) {
      countryColour = region->owner->colour;

      for (const auto &prov : region->provinces) {
        for (const auto pix : prov->getNonOwningPixelView()) {
          // do not overwrite state borders
          if (countryBmp.imageData[pix] != stateBorderColour) {
            countryBmp.imageData[pix] = countryColour;
          }
        }
      }
    } else {
      for (const auto &prov : region->provinces) {
        for (const auto pix : prov->getNonOwningPixelView()) {
          countryBmp.imageData[pix] = worldMap[pix];
        }
      }
    }
  } else {
    // Parallel loop over regions
    std::for_each(std::execution::par, ardaData.areaData.regions.begin(),
                  ardaData.areaData.regions.end(), [&](const auto &region) {
                    auto countryColour = Fwg::Gfx::Colour(0, 0, 0);

                    if (region->owner) {
                      countryColour = region->owner->colour;

                      // Fill provinces
                      for (const auto &prov : region->provinces) {
                        for (const auto pix : prov->getNonOwningPixelView()) {
                          countryBmp.imageData[pix] = countryColour;
                        }
                      }
                    } else {
                      for (const auto &prov : region->provinces) {
                        for (const auto pix : prov->getNonOwningPixelView()) {
                          countryBmp.imageData[pix] = worldMap[pix];
                        }
                      }
                    }
                  });

    Png::save(countryBmp, Fwg::Cfg::Values().mapsPath +
                              "countries/countries_no_borders.png");
    std::vector<std::shared_ptr<Country>> countriesVector;
    for (auto const &country : ardaData.countries) {
      countriesVector.push_back(country.second);
    }
    Fwg::Gfx::applyAreaBorders(countryBmp, countriesVector);
    Png::save(countryBmp,
              Fwg::Cfg::Values().mapsPath + "countries/countries_borders.png");
    Fwg::Gfx::applyAreaBorders(countryBmp, ardaData.areaData.regions);
    Png::save(countryBmp, Fwg::Cfg::Values().mapsPath +
                              "countries/countries_state_borders.png");
  }
  return countryBmp;
}

void ArdaGen::totalResourceVal(const std::vector<float> &resPrev,
                               float resourceModifier,
                               const Arda::Utils::ResConfig &resourceConfig) {
  if (!std::isfinite(resourceModifier) || resourceModifier < 0)
    throw std::invalid_argument("Invalid resource modifier");
  for (const auto value : resPrev)
    if (!std::isfinite(value) || value < 0)
      throw std::invalid_argument("Invalid resource layer");
  const auto baseResourceAmount = resourceModifier;
  auto totalRes = 0.0;
  for (auto &val : resPrev) {
    totalRes += val;
  }
  for (auto &reg : ardaData.areaData.regions) {
    auto resShare = 0.0;
    for (const auto &prov : reg->provinces) {
      for (const auto pix : prov->getNonOwningPixelView()) {
        if (pix < 0 || pix >= resPrev.size())
          throw std::invalid_argument(
              "Resource layer dimensions do not match geography");
        resShare += resPrev[pix];
      }
    }
    // basically fictive value from given input of how often this resource
    // appears
    auto stateRes =
        totalRes > 0 ? baseResourceAmount * (resShare / totalRes) : 0.0;
    // round to whole number
    stateRes = std::round(stateRes);
    reg->resources.insert_or_assign(resourceConfig.name,
                                    Arda::Utils::Resource{resourceConfig.name,
                                                          resourceConfig.capped,
                                                          stateRes});
  }
}

void ArdaGen::gatherStatistics() {
  // first gather all resources
  ardaStats.totalResources.clear();
  ardaStats.totalWorldPopulation = 0;
  ardaStats.totalWorldGdp = 0;
  for (const auto &reg : ardaData.areaData.regions) {
    ardaStats.totalWorldPopulation += reg->totalPopulation;
    ardaStats.totalWorldGdp += reg->gdp;
    for (const auto &res : reg->resources) {
      if (ardaStats.totalResources.find(res.first) ==
          ardaStats.totalResources.end()) {
        ardaStats.totalResources[res.first] = 0;
      }
      ardaStats.totalResources[res.first] += res.second.amount;
    }
  }
}

void ArdaGen::printStatistics() {
  Logging::logLine("Printing Statistics");
  gatherStatistics();
  std::map<std::string, int> countryPop;
  for (auto &c : ardaData.countries) {
    countryPop[c.first] = 0;
    for (auto &gR : c.second->ownedRegions) {
      countryPop[c.first] += gR->totalPopulation;
    }
  }
  for (auto &c : ardaData.countries) {
    Logging::logLine("Country: ", c.first,
                     " Population: ", countryPop[c.first]);
  }
}
void ArdaGen::writeTextFiles() {}
void ArdaGen::writeLocalisation() {}
void ArdaGen::writeImages() {}

bool ArdaGen::saveConfigurationSnapshot(const std::string &path,
                                        Fwg::Cfg &config) {
  try {
    ardaConfig.validate();
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
      return false;
    {
      OutputArchive archive(file);
      std::uint32_t magic = 0x41524441;
      std::uint32_t version = 1;
      archive & magic & version & config & ardaConfig;
    }
    file.flush();
    return static_cast<bool>(file);
  } catch (const std::exception &exception) {
    Logging::logLine("Failed to save generator configuration: ",
                     exception.what());
    return false;
  }
}

bool ArdaGen::loadConfigurationSnapshot(const std::string &path,
                                        Fwg::Cfg &config) {
  try {
    std::ifstream file(path, std::ios::binary);
    if (!file)
      return false;
    InputArchive archive(file);
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    archive & magic & version;
    if (magic != 0x41524441 || version != 1)
      return false;

    Fwg::Cfg loadedConfig;
    ArdaConfig loadedArdaConfig;
    archive & loadedConfig & loadedArdaConfig;
    loadedConfig.sanityCheck();
    loadedArdaConfig.validate();
    config.replaceWith(loadedConfig);
    ardaConfig = std::move(loadedArdaConfig);
    return true;
  } catch (const std::exception &exception) {
    Logging::logLine("Failed to load generator configuration: ",
                     exception.what());
    return false;
  }
}

void ArdaGen::save(const std::string &path) {
  std::ofstream file(path, std::ios::binary);
  boost::archive::binary_oarchive ar(file);
  ar << areaData << terrainData << climateData;
  ar << climateMap << worldMap << segmentMap << provinceMap << regionMap;
  ar << locationMap << navmeshMap << errorMap;
  ar << preModifyHeightMap << preModifyHumidityMap;
  ar << ardaData.areaData.continents << ardaData.areaData.regions
     << ardaData.areaData.provinces << ardaData.areaData.superRegions;
  ar << ardaData.countries << ardaData.civData << ardaData.nData;
  ar << countryMap << superRegionMap;
  ar << ardaData.civLayer;
}

void ArdaGen::load(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  boost::archive::binary_iarchive ar(file);
  resetData();
  ar >> areaData >> terrainData >> climateData;
  ar >> climateMap >> worldMap >> segmentMap >> provinceMap >> regionMap;
  ar >> locationMap >> navmeshMap >> errorMap;
  ar >> preModifyHeightMap >> preModifyHumidityMap;
  ar >> ardaData.areaData.continents >> ardaData.areaData.regions >>
      ardaData.areaData.provinces >> ardaData.areaData.superRegions;
  ar >> ardaData.countries >> ardaData.civData >> ardaData.nData;
  ar >> countryMap >> superRegionMap;
  ar >> ardaData.civLayer;
  mapProvinces();
  mapRegions();
  mapContinents();
}

} // namespace Arda
