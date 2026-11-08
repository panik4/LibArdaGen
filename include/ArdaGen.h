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
#include "utils/ArdaUtils.h"
#include <map>
namespace Arda {

struct ArdaConfig {
  // vars - config options
  Utils::GenerationAge generationAge = Utils::GenerationAge::Renaissance;
  int numCountries = 100;
  double worldPopulationFactor = 1.0;
  double worldIndustryFactor = 1.0;
  double resourceFactor = 1.0;
  float superRegionFactor = 1.0;
  float superRegionMinDistanceFactor = 1.0;
  double targetWorldPopulation = 3'000'000'000;
  double targetWorldGdp = 8'000'000'000'000;
  Fwg::Civilization::LocationConfig locationConfig;
  Civilization::CivilizationConfig civilizationConfig;
  template <class Archive>
  void serialize(Archive &ar, const unsigned int /*version*/) {
    ar & generationAge & numCountries & worldPopulationFactor &
        worldIndustryFactor & resourceFactor & superRegionFactor &
        superRegionMinDistanceFactor & targetWorldPopulation & targetWorldGdp &
        locationConfig & civilizationConfig;
  }
  void validate() const { civilizationConfig.validate(); }
  void calculateTargetWorldPopulation() {
    targetWorldPopulation =
        Arda::Utils::ageConfigs[generationAge].targetWorldPopulation *
        worldPopulationFactor;
  }
  void calculateTargetWorldGdp() {
    targetWorldGdp = Arda::Utils::ageConfigs[generationAge].targetWorldGdp *
                     worldIndustryFactor;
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
  std::map<std::string, int> totalResources;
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
  static void
  resetGeneratedLanguageWords(const Civilization::CivilizationData &civData);

protected:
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
  struct FactoryRegistry {
    std::function<std::shared_ptr<Arda::SuperRegion>()> superRegionFactory;
    std::function<std::shared_ptr<Arda::Country>()> countryFactory;
  } ardaFactories;
  // to allow text inputs as addition to region image input
  std::string regionMappingPath = "";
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

  void genNaturalFeatures();
  // Replace marsh/wasteland input while preserving locations and demographics.
  bool loadNaturalFeatures(Fwg::Cfg &config,
                           const Fwg::Gfx::Image &inputFeatures);
  bool loadDevelopment(Fwg::Cfg &config, const std::string &path);
  bool genDevelopment(Fwg::Cfg &config);
  bool deriveDevelopment(Fwg::Cfg &config);
  bool loadPopulation(Fwg::Cfg &config, const Fwg::Gfx::Image &inputPop);
  bool genPopulation(Fwg::Cfg &config);
  bool derivePopulation(Fwg::Cfg &config);
  void genEconomyData();
  void setRegionPopulation(const std::shared_ptr<ArdaRegion> &region,
                           double population);
  void genCultureData();
  bool loadCultures(const Fwg::Gfx::Image &inputImage);
  bool saveCultureGroupState(const std::string &path) const;
  bool loadCultureGroupState(const std::string &path);
  void deriveCultureData();
  void genCivilisationData();
  void clearLocations();
  void genLocationType(const Fwg::Civilization::LocationType &type);
  void genLocations();
  bool loadLocations(const Fwg::Gfx::Image &inputImage);
  void
  genNavmesh(const std::vector<Fwg::Civilization::Locations::AreaLocationSet>
                 &inputSet,
             const std::vector<std::shared_ptr<Fwg::Areas::Area>>
                 &inputNavigationAreas);

  bool genWastelands(Fwg::Cfg &config);
  bool generateStrategicRegions(
      std::function<std::shared_ptr<SuperRegion>()> factory);
  bool
  loadStrategicRegions(std::function<std::shared_ptr<SuperRegion>()> factory,
                       const Fwg::Gfx::Image &inputImage);
  virtual void generateStateSpecifics();
  void generateCountries(std::function<std::shared_ptr<Country>()> factory);
  void loadCountries(std::function<std::shared_ptr<Country>()> factory,
                     const std::string &path);
  void loadCountries(std::function<std::shared_ptr<Country>()> factory,
                     const Fwg::Gfx::Image &inputImage);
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
                        float resourceModifier,
                        const Arda::Utils::ResConfig &resourceConfig);
  virtual void gatherStatistics();
  // calculate how strong each country is
  virtual void finaliseData();
  virtual void printStatistics();

  virtual void writeTextFiles();
  virtual void writeLocalisation();
  virtual void writeImages();

  // Serialisation
  void save(const std::string &path) override;
  void load(const std::string &path) override;

}; // namespace Arda
} // namespace Arda
