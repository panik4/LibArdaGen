#pragma once
#include "FastWorldGenerator.h"
#include "RandNum.h"
#include "areas/ArdaContinent.h"
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "areas/AreaData.h"
#include "areas/AreaGen.h"
#include "areas/SuperRegion.h"
#include "civilisation/CivilizationConfig.h"
#include "civilisation/CivilizationGeneration.h"
#include "civilisation/NaturalFeatures.h"
#include "civilization/Location.h"
#include "civilization/NavmeshGeneration.h"
#include "countries/Country.h"
#include "countries/CountryGen.h"
#include "culture/NameUtils.h"
#include "flags/Flag.h"
#include "resources/ResourceGeneration.h"
#include "simulation/Simulation.h"
#include "utils/ArdaGenerationState.h"
#include "utils/ArdaUtils.h"
#include "utils/PrerequisiteChecker.h"
#include <map>
#include <mutex>
#include <optional>
namespace Arda {

struct ArdaConfig {
  // vars - config options
  Utils::GenerationAge generationAge = Utils::GenerationAge::Renaissance;
  std::map<Utils::GenerationAge, Utils::AgeConfig> ageConfigs{
      {Utils::GenerationAge::Medieval, {300'000'000, 1'000'000}},
      {Utils::GenerationAge::Renaissance, {500'000'000, 8'000'000}},
      {Utils::GenerationAge::Victorian, {1'000'000'000, 300'000'000}},
      {Utils::GenerationAge::WorldWar, {3'000'000'000, 8'000'000'000'000}}};
  int numCountries = 100;
  double worldPopulationFactor = 1.0;
  double worldIndustryFactor = 1.0;
  float resourceFactor = 1.0;
  float superRegionFactor = 1.0;
  float superRegionMinDistanceFactor = 1.0;
  Areas::StrategicRegionSettings strategicRegionSettings;
  double targetWorldPopulation = 2'000'000'000;
  double targetWorldGdp = 8'000'000'000'000;
  Fwg::Civilization::LocationConfig locationConfig;
  Civilization::CivilizationConfig civilizationConfig;
  template <class Archive>
  void serialize(Archive &ar, const unsigned int /*version*/) {
    ar & generationAge & ageConfigs & numCountries & worldPopulationFactor &
        worldIndustryFactor & resourceFactor & superRegionFactor &
        superRegionMinDistanceFactor & targetWorldPopulation & targetWorldGdp &
        locationConfig & civilizationConfig & strategicRegionSettings;
  }
  void validate() const {
    civilizationConfig.validate();
    if (!strategicRegionSettings.valid())
      throw std::invalid_argument("Invalid strategic region settings");
  }
  void calculateTargetWorldPopulation() {
    targetWorldPopulation = ageConfigs.at(generationAge).targetWorldPopulation *
                            worldPopulationFactor;
  }
  void calculateTargetWorldGdp() {
    targetWorldGdp =
        ageConfigs.at(generationAge).targetWorldGdp * worldIndustryFactor;
  }
};

struct ArdaStats {
  double totalWorldPopulation = 0;
  double totalWorldGdp = 0;
  int totalCountries = 0;
  int totalColonialCountries = 0;
  int totalRegions = 0;
  int totalProvinces = 0;
  int totalLandProvinces = 0;
  int totalCoastalProvinces = 0;
  int totalOceanProvinces = 0;
  int totalColonialRegions = 0;
  std::map<std::string, double> totalResources;
};

struct ArdaData {
  std::map<std::string, std::shared_ptr<Country>> countries;
  Civilization::CivilizationData civData;
  Arda::Names::NameData nData;
  Arda::Areas::AreaData areaData;
  double worldEconomicActivity = 0;
  Civilization::CivilizationLayer civLayer;
  Simulation::SimulationExport simulationExport;
  std::map<Rank, std::vector<std::shared_ptr<Country>>> countriesByRank;
  std::map<int, std::vector<std::shared_ptr<Country>>> countryImportanceScores;
};

class ArdaGen : public Fwg::FastWorldGenerator,
                public std::enable_shared_from_this<ArdaGen> {

private:
  ArdaGenerationState ardaState;
  mutable std::mutex ardaStateMutex;
  void setArdaAvailability(Fwg::Availability ArdaGenerationState::*field,
                           Fwg::Availability value);
  void invalidateDevelopment();
  void invalidatePopulation();
  void invalidateEconomy();
  void invalidateCultures();
  void invalidateNaturalFeatures();
  bool refreshEconomy();
  void clearLocationValues(
      std::optional<Fwg::Civilization::LocationType> type = std::nullopt);
  static void
  resetGeneratedLanguageWords(const Civilization::CivilizationData &civData);

protected:
  virtual void onCulturesInvalidated() {}
  void restoreArdaState(const ArdaGenerationState &state);
  template <class Archive> void saveArdaState(Archive &ar) const {
    auto state = ardaStateSnapshot();
    ar & state;
  }
  template <class Archive>
  void loadArdaState(Archive &ar, const Fwg::Cfg &config) {
    ArdaGenerationState state;
    ar & state;
    restoreArdaState(state);
    refreshForestCoverage(config);
    gatherStatistics();
  }
  void onAreasInvalidated() override final;
  void onProvincesGenerated() override final;
  void onRegionsGenerated() override final;
  void onContinentsGenerated() override final;
  void refreshForestCoverage(const Fwg::Cfg &config);
  void onForestsInvalidated() override final;
  void onForestsRefreshed(const Fwg::Cfg &config) override final;
  virtual void invalidateGameAreas() {}
  void environmentDataChanged() override final {
    onGameEnvironmentInvalidated();
  }
  virtual void onGameEnvironmentInvalidated() {}
  void onProvinceWeatherInvalidated() override final;
  void onProvinceWeatherRefreshed() override final;
  // Refresh generic classifications before virtual game conversion.
  void refreshTerrain();
  virtual void economyDataChanged() {}
  void resetSimulationDerivedData();
  virtual void invalidateGameSimulationData() {}
  void invalidateLocationData();
  virtual void invalidateGameLocationData() {}
  void completeLocationUpdate(
      const std::vector<std::shared_ptr<Fwg::Civilization::Location>> &created);

public:
  ArdaGenerationState ardaStateSnapshot() const;
  bool hasMappedAreas() const;
  bool hasDevelopmentData() const;
  bool hasPopulationData() const;
  bool hasEconomyData() const;
  bool hasCultureData() const;
  bool hasNaturalFeaturesData() const;
  bool hasLocationData() const;
  bool hasSimulationData() const;
  bool hasCivilisationData() const;
  struct FactoryRegistry {
    std::function<std::shared_ptr<Arda::SuperRegion>()> superRegionFactory;
    std::function<std::shared_ptr<Arda::Country>()> countryFactory;
  } ardaFactories;
  // to allow text inputs as addition to region image input
  std::string regionMappingPath = "";
  enum class CivilisationGenerationMode { Direct, Simulation };
  CivilisationGenerationMode civilisationGenerationMode =
      CivilisationGenerationMode::Direct;
  bool ignoreStrategicRegionValidationFailures = false;
  ArdaConfig ardaConfig;
  ArdaStats ardaStats;
  ArdaData ardaData;
  bool saveConfigurationSnapshot(const std::string &path,
                                 Fwg::Cfg &config) override;
  bool loadConfigurationSnapshot(const std::string &path,
                                 Fwg::Cfg &config) override;

  // images
  Fwg::Gfx::Image countryMap;
  Fwg::Gfx::Image superRegionMap;
  // constructors/destructors
  ArdaGen();
  ArdaGen(const std::string &configSubFolder);
  ArdaGen(Fwg::FastWorldGenerator &fwg);
  ~ArdaGen();
  /* member functions*/

  bool genNaturalFeatures();
  // Replace marsh/wasteland input while preserving locations and demographics.
  bool loadNaturalFeatures(Fwg::Cfg &config,
                           const Fwg::Gfx::Image &inputFeatures);
  bool loadDevelopment(Fwg::Cfg &config, const Fwg::Gfx::Image &image);
  bool genDevelopment(Fwg::Cfg &config);
  bool deriveDevelopment();
  bool loadPopulation(Fwg::Cfg &config, const Fwg::Gfx::Image &inputPop);
  bool genPopulation();
  bool derivePopulation();
  bool genEconomyData();
  void setRegionPopulation(const std::shared_ptr<ArdaRegion> &region,
                           double population);
  bool genCultureData();
  std::vector<std::string> getLanguageDatasetNames() const;
  bool
  replaceCultureGroupLanguage(std::shared_ptr<CultureGroup> group,
                              const std::vector<std::string> &datasetNames);
  bool loadCultures(const Fwg::Gfx::Image &inputImage);
  bool saveCultureGroupState(const std::string &path) const;
  bool loadCultureGroupState(const std::string &path);
  bool deriveCultureData();
  bool genSimulation();
  bool generateRemaining() override;
  bool hasCountriesData() const;
  bool hasStrategicRegionsData() const;
  bool genCivilisationData(CivilisationGenerationMode mode);
  void clearLocations();
  bool genLocationType(const Fwg::Civilization::LocationType &type);
  bool genLocations();
  bool loadLocations(const Fwg::Gfx::Image &inputImage);
  void
  genNavmesh(const std::vector<Fwg::Civilization::Locations::AreaLocationSet>
                 &inputSet,
             const std::vector<std::shared_ptr<Fwg::Areas::Area>>
                 &inputNavigationAreas,
             Fwg::Civilization::Locations::NetworkEnrichment enrichment = {});

  void invalidateCountries();
  bool genWastelands(Fwg::Cfg &config);
  bool generateStrategicRegions(
      std::function<std::shared_ptr<SuperRegion>()> factory);
  void moveRegionToStrategicRegion(std::shared_ptr<ArdaRegion> region,
                                   std::shared_ptr<SuperRegion> target);
  bool
  loadStrategicRegions(std::function<std::shared_ptr<SuperRegion>()> factory,
                       Fwg::Cfg &config, const std::string &path,
                       Fwg::Areas::AreaInputType inputMode);
  virtual void generateStateSpecifics();
  void generateCountries(std::function<std::shared_ptr<Country>()> factory);
  void loadCountries(std::function<std::shared_ptr<Country>()> factory,
                     const std::string &path);
  bool loadCountries(std::function<std::shared_ptr<Country>()> factory,
                     Fwg::Cfg &config, const std::string &path,
                     Fwg::Areas::AreaInputType inputMode);
  virtual Fwg::PrerequisiteResult countryDerivationPrerequisites() const;
  virtual void deriveCountriesFromSimulation();
  void deriveCountries(std::function<std::shared_ptr<Country>()> factory);
  // print a map showing all countries for debug purposes
  Fwg::Gfx::Image visualiseCountries(Fwg::Gfx::Image &countryBmp,
                                     const Fwg::Gfx::Image &worldMap,
                                     const int ID = -1);

  // mapping terrain types of FastWorldGen to module
  // compatible terrains
  virtual void mapTerrain();
  //  map base continents to generic paradox compatible game continents
  void mapContinents();
  // map base regions to generic paradox compatible game regions
  virtual void mapRegions();
  virtual void mapCountries();
  void refreshCountryTerritories();
  // apply values read from a file to override generated data
  void applyRegionInput();
  void applyCountryInput();
  void nameCultureDependentAreas();
  virtual void nameCountries();
  // map base provinces to generic game regions
  void mapProvinces();
  void totalResourceVal(const std::vector<float> &resPrev,
                        double resourceModifier,
                        const Arda::Utils::ResConfig &resourceConfig);
  virtual void gatherStatistics();
  // calculate how strong each country is
  virtual void finaliseData();
  virtual void printStatistics();

  virtual void writeTextFiles();
  virtual void writeLocalisation();
  virtual void writeImages();

  // Serialisation
  void save(const std::string &path, const Fwg::Cfg &config) override;
  void load(const std::string &path, Fwg::Cfg &config) override;

}; // namespace Arda
} // namespace Arda
