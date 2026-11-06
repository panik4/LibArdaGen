#pragma once
#include "RandNum.h"
#include "areas/AreaGenerationContext.h"
#include "areas/ArdaContinent.h"
#include "areas/ArdaProvince.h"
#include "areas/ArdaRegion.h"
#include "areas/SuperRegion.h"
#include "civilisation/CivilizationGeneration.h"
#include "countries/Country.h"
#include "culture/NameUtils.h"
#include "flags/Flag.h"
#include "utils/ArdaUtils.h"
#include "utils/Logging.h"
#include <map>
namespace Arda::Countries {
void refreshTerritoryData(
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Fwg::Areas::Region>> &baseRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &regions,
    const std::vector<std::shared_ptr<ArdaProvince>> &provinces,
    const Fwg::Areas::AreaGenerationContext &context);

// ardaRegions are used for every single game,
std::shared_ptr<ArdaRegion>
findStartRegion(std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions);

// and countries are always created the same way

void generateCountries(
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory, int numCountries,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData);

void distributeCountries(
    const Arda::Utils::GenerationAge &generationAge,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData);
// see which country neighbours which
void evaluateCountryNeighbours(
    std::vector<std::shared_ptr<Fwg::Areas::Region>> &baseRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    const Fwg::Areas::AreaGenerationContext &areaContext);

void loadCountriesFromText(
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData,
    const std::string &countryMappings);

// load countries from an image and map them to regions
void loadCountries(const Arda::Utils::GenerationAge &generationAge,
                   std::function<std::shared_ptr<Country>()> factory,
                   std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
                   std::map<std::string, std::shared_ptr<Country>> &countries,
                   Civilization::CivilizationData &civData,
                   Arda::Names::NameData &nData,
                   const Fwg::Gfx::Image &inputImage);
void deriveCountries(
    Simulation::SimulationExport &simulationExport,
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory, int numCountries,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData);

void saveCountries(std::map<std::string, std::shared_ptr<Country>> &countries,
                   const std::string &mappingPath);
void generateCountrySpecifics(
    const Arda::Utils::GenerationAge &generationAge,
    std::map<std::string, std::shared_ptr<Country>> &countries);

}; // namespace Arda::Countries
