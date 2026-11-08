#include "countries/CountryGen.h"
#include <set>
#include <sstream>

namespace Arda::Countries {
std::shared_ptr<ArdaRegion>
findStartRegion(std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions) {
  std::vector<std::shared_ptr<ArdaRegion>> freeRegions;
  for (const auto &ardaRegion : ardaRegions)
    if (!ardaRegion->assigned && !ardaRegion->isSea() &&
        !ardaRegion->isLake() &&
        !ardaRegion->topographyTypes.count(
            Arda::Civilization::TopographyType::WASTELAND))
      freeRegions.push_back(ardaRegion);

  if (freeRegions.size() == 0)
    return nullptr;

  const auto &startRegion = Fwg::Utils::Random::selectRandom(freeRegions);
  return startRegion;
}

void generateCountries(
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory, int numCountries,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData) {
  if (numCountries <= 0)
    throw std::invalid_argument("Country count must be positive");
  countries.clear();
  // return state of disallowed tokens to original, as we might have modified it
  nData.disallowedTokens = nData.originalDisallowedTokens;
  for (const auto &region : ardaRegions) {
    if (!region)
      continue;
    region->assigned = false;
    region->owner = nullptr;
    region->cores.clear();
    region->claims.clear();
  }
  Fwg::Utils::Logging::logLine("Generating Countries");

  for (auto i = 0; i < numCountries; i++) {
    auto country = factory();
    country->ID = i;
    country->tag = std::to_string(i);
    country->name = "DUMMY";
    country->adjective = "";
    country->flag = Gfx::Flag(82, 52, country->ideology);

    countries.emplace(country->tag, country);
  }
  distributeCountries(generationAge, ardaRegions, countries, ardaProvinces,
                      civData, nData);
  // remove all countries without regions
  std::erase_if(countries, [](const auto &entry) {
    return entry.second->ownedRegions.empty();
  });
}

void distributeCountries(
    const Arda::Utils::GenerationAge &generationAge,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData) {

  auto &config = Fwg::Cfg::Values();

  Fwg::Utils::Logging::logLine("Distributing Countries");
  for (auto &countryEntry : countries) {
    auto &country = countryEntry.second;
    country->ownedRegions.clear();
    auto startRegion(findStartRegion(ardaRegions));
    if (!startRegion)
      break;
    if (startRegion->assigned || startRegion->isSea() || startRegion->isLake())
      continue;
    country->assignRegions(6, ardaRegions, startRegion, ardaProvinces);
    if (!country->ownedRegions.size())
      continue;
    // get the dominant culture in the country by iterating over all regions
    // and counting the number of provinces with the same culture
    country->gatherCultureShares();
    auto culture = country->getPrimaryCulture();
    if (!culture || !culture->language) {
      Fwg::Utils::Logging::logLine("No culture found for country " +
                                   country->tag + ", using fallback name");
      country->name = "Country " + std::to_string(country->ID);
      country->adjective = country->name;
      country->tag =
          Arda::Names::generateTag(country->name, nData.disallowedTokens);
    } else {
      auto language = culture->language;
      country->name = language->generateGenericCapitalizedWord();
      country->adjective = language->getAdjectiveForm(country->name);
      country->tag =
          Arda::Names::generateTag(country->name, nData.disallowedTokens);
    }
    for (auto &region : country->ownedRegions) {
      region->owner = country;
      region->cores.push_back(country);
      region->claims.push_back({country, ClaimSource::HistoricalOwnership});
    }
  }
  Fwg::Utils::Logging::logLine("Distributing Assigning Regions");

  if (std::any_of(ardaRegions.begin(), ardaRegions.end(),
                  [](const auto &r) { return r && r->assigned && r->owner; })) {
    for (auto &ardaRegion : ardaRegions) {
      if (!ardaRegion->isSea() && !ardaRegion->assigned &&
          !ardaRegion->isLake() &&
          !ardaRegion->topographyTypes.count(
              Arda::Civilization::TopographyType::WASTELAND)) {
        std::shared_ptr<ArdaRegion> gR;
        double closest = std::numeric_limits<double>::max();
        for (const auto &candidate : ardaRegions) {
          if (!candidate->assigned || !candidate->owner || candidate->isSea() ||
              candidate->isLake())
            continue;
          const double distance = Fwg::Utils::Math::getDistance(
              ardaRegion->position.weightedCenter,
              candidate->position.weightedCenter, config.width);
          if (distance < closest) {
            closest = distance;
            gR = candidate;
          }
        }
        if (!gR)
          continue;
        gR->owner->addRegion(ardaRegion);
        ardaRegion->owner = gR->owner;
        ardaRegion->cores.push_back(gR->owner);
        ardaRegion->claims.push_back(
            {gR->owner, ClaimSource::HistoricalOwnership});
      }
    }
  }
  Fwg::Utils::Logging::logLine("Distributing Evaluating Populations");
  for (auto &country : countries) {
    country.second->gatherCultureShares();
  }
  generateCountrySpecifics(generationAge, countries);
}

void evaluateCountryNeighbours(
    std::vector<std::shared_ptr<Fwg::Areas::Region>> &baseRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    const Fwg::Areas::AreaGenerationContext &areaContext) {
  Fwg::Utils::Logging::logLine("Evaluating Country Neighbours");
  Fwg::Areas::Regions::evaluateRegionNeighbours(baseRegions, areaContext);

  for (auto &c : countries) {
    c.second->neighbourCountries.clear();
    c.second->neighbours.clear();

    for (const auto &gR : c.second->ownedRegions) {
      if (gR->neighbours.size() != baseRegions[gR->ID]->neighbours.size())
        throw(
            std::runtime_error("Fatal: Neighbour count mismatch, terminating"));
      // now compare if all IDs in those neighbour vectors match
      for (int i = 0; i < gR->neighbours.size(); i++) {
        if (gR->neighbours[i] != baseRegions[gR->ID]->neighbours[i])
          throw(std::runtime_error("Fatal: Neighbour mismatch, terminating"));
      }

      for (const auto &neighbourRegion : gR->neighbours) {
        // TO DO: Investigate rare crash issue with index being out of range
        if (!neighbourRegion || neighbourRegion->ID < 0 ||
            neighbourRegion->ID >= ardaRegions.size())
          throw std::runtime_error("Invalid neighbouring region ID");
        auto neighbourCountry = ardaRegions[neighbourRegion->ID]->owner;
        if (neighbourCountry == nullptr)
          continue;
        if (neighbourRegion->ID < ardaRegions.size() &&
            neighbourCountry->tag != c.second->tag) {
          if (c.second->neighbourCountries.insert(neighbourCountry).second)
            c.second->neighbours.push_back(neighbourCountry);
        }
      }
    }
  }
}

void loadCountriesFromText(
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData,
    const std::string &countryMappings) {

  int counter = 0;
  // countries.clear();

  Fwg::Utils::ColourTMap<std::vector<std::string>> inputCountryMap;
  std::set<std::string> tags;
  std::istringstream lines(countryMappings);
  std::string line;
  int lineNumber = 0;
  while (std::getline(lines, line)) {
    ++lineNumber;
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#')
      continue;
    try {
      auto tokens = Fwg::Parsing::getTokens(line, ';');
      if (tokens.size() < 6 || tokens[3].empty())
        throw std::invalid_argument("Expected RGB, tag, name and adjective");
      for (int i = 0; i < 3; ++i) {
        size_t used = 0;
        const int value = std::stoi(tokens[i], &used);
        if (used != tokens[i].size() || value < 0 || value > 255)
          throw std::invalid_argument("Invalid colour component");
      }
      if (!tags.insert(tokens[3]).second)
        throw std::invalid_argument("Duplicate country tag");
      auto probe = factory();
      probe->importLine(tokens);
      const auto colour = Fwg::Gfx::Colour(
          std::stoi(tokens[0]), std::stoi(tokens[1]), std::stoi(tokens[2]));
      if (inputCountryMap.contains(colour))
        throw std::invalid_argument("Duplicate country colour");
      inputCountryMap.setValue(colour, tokens);
    } catch (const std::exception &e) {
      throw std::runtime_error("Country input line " +
                               std::to_string(lineNumber) + ": " + e.what());
    }
  }

  Fwg::Utils::ColourTMap<std::shared_ptr<Country>> existingCountryMap;
  for (auto &country : countries) {
    existingCountryMap.setValue(country.second->colour, country.second);
  }

  for (const auto &[key, country] : countries) {
    counter = std::max(counter, country->ID + 1);
    if (!inputCountryMap.contains(country->colour) &&
        tags.contains(country->tag))
      throw std::runtime_error("Country tag collides with an existing country");
  }

  // now we check if we already have countries that exist with this colour. This
  // way we can just rename the existing ones and apply the other inputs from
  // the textfile, without further modifying anything else
  for (auto &countryMapEntry : inputCountryMap.getMap()) {

    auto tokens = countryMapEntry.second;
    auto colour = Fwg::Gfx::Colour(std::stoi(tokens[0]), std::stoi(tokens[1]),
                                   std::stoi(tokens[2]));

    if (existingCountryMap.contains(colour)) {
      auto &existingCountry = existingCountryMap.at(colour);
      existingCountry->tag = inputCountryMap.at(colour)[3];
      existingCountry->name = inputCountryMap.at(colour)[4];
      existingCountry->adjective = inputCountryMap.at(colour)[5];
      const auto previousIdeology = existingCountry->ideology;
      existingCountry->importLine(tokens);
      if (existingCountry->ideology != previousIdeology)
        existingCountry->flag = Gfx::Flag(82, 52, existingCountry->ideology);
    } else {
      // we always expect to find every single country that we currently have
      // in the mapentry. We log that we can't find it, and create an empty
      // country

      auto country = factory();
      country->ID = counter++;
      country->tag = tokens[3];
      country->name = tokens[4];
      country->adjective = tokens[5];
      country->colour = colour;
      country->importLine(tokens);
      country->flag = Gfx::Flag(82, 52, country->ideology);
      countries.insert({"__import_" + std::to_string(country->ID), country});
    }
  }

  std::map<std::string, std::shared_ptr<Country>> rekeyed;
  for (const auto &[key, country] : countries) {
    rekeyed.emplace(country->tag, country);
    for (const auto &region : country->ownedRegions)
      for (const auto &province : region->ardaProvinces)
        province->owner = country->tag;
  }
  countries.swap(rekeyed);
}

void loadCountries(const Arda::Utils::GenerationAge &generationAge,
                   std::function<std::shared_ptr<Country>()> factory,
                   std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
                   std::map<std::string, std::shared_ptr<Country>> &countries,
                   Civilization::CivilizationData &civData,
                   Arda::Names::NameData &nData,
                   const Fwg::Gfx::Image &inputImage) {
  if (!inputImage.size() || inputImage.width() != Fwg::Cfg::Values().width ||
      inputImage.height() != Fwg::Cfg::Values().height ||
      inputImage.size() != Fwg::Cfg::Values().processingArea)
    throw std::invalid_argument("Country image dimensions do not match map");
  int counter = 0;
  countries.clear();
  for (const auto &region : ardaRegions) {
    if (!region)
      continue;
    region->assigned = false;
    region->owner = nullptr;
    region->cores.clear();
    region->claims.clear();
  }
  // return state of disallowed tokens to original, as we might have modified it
  nData.disallowedTokens = nData.originalDisallowedTokens;
  Fwg::Utils::ColourTMap<std::vector<std::shared_ptr<Arda::ArdaRegion>>>
      mapOfRegions;
  for (auto &region : ardaRegions) {
    if (region->isSea() || region->isLake())
      continue;

    Fwg::Utils::ColourTMap<int> likeliestOwner;
    Fwg::Gfx::Colour selectedCol;

    // Count ownership using all pixels belonging to the region
    for (const auto pixelIndex : region->getNonOwningPixelView()) {
      auto colour = inputImage[pixelIndex];

      if (likeliestOwner.contains(colour)) {
        likeliestOwner[colour]++;
      } else {
        likeliestOwner.setValue(colour, 1);
      }
    }

    // Determine dominant colour once, after accumulation
    int max = -1;
    for (const auto &potOwner : likeliestOwner.getMap()) {
      if (potOwner.second > max) {
        max = potOwner.second;
        selectedCol = potOwner.first;
      }
    }

    // Assign region to dominant colour
    if (mapOfRegions.contains(selectedCol)) {
      mapOfRegions[selectedCol].push_back(region);
    } else {
      mapOfRegions.setValue(selectedCol, {region});
    }
  }
  for (auto &entry : mapOfRegions.getMap()) {
    auto entryCol = entry.first;

    auto country = factory();
    country->ID = counter++;
    country->tag = std::to_string(counter);
    country->name = "";
    country->adjective = "";
    country->flag = Arda::Gfx::Flag(82, 52, country->ideology);
    country->colour = entryCol;
    for (auto &region : entry.second) {
      country->addRegion(region);
    }
    countries.insert({country->tag, country});
  }
  for (auto &country : countries) {
    country.second->gatherCultureShares();
    auto culture = country.second->getPrimaryCulture();
    auto language = culture ? culture->language : nullptr;
    if (!language) {
      country.second->name = "Country " + std::to_string(country.second->ID);
      country.second->adjective = country.second->name;
      country.second->tag = Arda::Names::generateTag(country.second->name,
                                                     nData.disallowedTokens);
    }
    // only generate name and tag if this country was not in the input
    // mappings
    if (language && !country.second->name.size()) {
      country.second->name = language->generateGenericCapitalizedWord();
      country.second->tag = Arda::Names::generateTag(country.second->name,
                                                     nData.disallowedTokens);
    }
    if (language)
      country.second->adjective =
          language->getAdjectiveForm(country.second->name);
    for (auto &region : country.second->ownedRegions) {
      region->owner = country.second;
      region->cores.push_back(country.second);
      region->claims.push_back(
          {country.second, ClaimSource::HistoricalOwnership});
    }
  }
  generateCountrySpecifics(generationAge, countries);
}

void deriveCountries(
    Simulation::SimulationExport &simulationExport,
    const Arda::Utils::GenerationAge &generationAge,
    std::function<std::shared_ptr<Country>()> factory, int numCountries,
    std::vector<std::shared_ptr<ArdaRegion>> &ardaRegions,
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Arda::ArdaProvince>> &ardaProvinces,
    Civilization::CivilizationData &civData, Arda::Names::NameData &nData) {
  if (simulationExport.polities.empty())
    throw std::invalid_argument("Generate simulation data first");
  (void)numCountries;
  (void)civData;
  countries.clear();
  nData.disallowedTokens = nData.originalDisallowedTokens;
  for (const auto &region : ardaRegions) {
    if (!region)
      continue;
    region->assigned = false;
    region->owner = nullptr;
    region->cores.clear();
    region->claims.clear();
  }

  std::map<int, std::shared_ptr<ArdaRegion>> regionsById;
  for (const auto &region : ardaRegions)
    if (region)
      regionsById.emplace(region->ID, region);

  std::map<int, std::shared_ptr<Country>> countriesByPolity;
  for (const auto &[polityId, polityExport] : simulationExport.polities) {
    auto country = factory();
    country->ID = polityId;
    country->polityID = polityId;
    country->tag = "P" + std::to_string(polityId);
    country->name = "Polity " + std::to_string(polityId);
    country->adjective = country->name;
    country->flag = Gfx::Flag(82, 52, country->ideology);
    country->colour = polityExport.polity.colour;
    countriesByPolity.emplace(polityId, country);
    countries.emplace(country->tag, country);
  }

  // Simulation territory is province-based: several polities can list the
  // same region. Convert that territory into exclusive game-region ownership.
  for (const auto &[regionId, region] : regionsById) {
    std::map<int, size_t> areaByPolity;
    for (const auto &province : region->ardaProvinces) {
      if (!province)
        continue;
      const auto exported = simulationExport.provinces.find(province->ID);
      if (exported == simulationExport.provinces.end() ||
          !countriesByPolity.contains(exported->second.polityId))
        continue;
      areaByPolity[exported->second.polityId] += province->size();
    }
    if (areaByPolity.empty())
      continue;
    auto winner = areaByPolity.begin();
    for (auto candidate = std::next(winner); candidate != areaByPolity.end();
         ++candidate)
      if (candidate->second > winner->second)
        winner = candidate;
    const auto &country = countriesByPolity.at(winner->first);
    country->ownedRegions.push_back(region);
    region->owner = country;
    region->assigned = true;
  }
  // Provinces must agree with the resulting whole-region assignment before
  // naming and country-specific calculations run.
  for (const auto &province : ardaProvinces)
    if (province)
      province->owner.clear();
  for (const auto &[polityId, country] : countriesByPolity)
    country->evaluateProvinces();
  for (const auto &[polityId, territory] : simulationExport.cores) {
    const auto country = countriesByPolity.find(polityId);
    if (country == countriesByPolity.end())
      continue;
    for (const auto regionId : territory.regionIds) {
      const auto region = regionsById.find(regionId);
      if (region == regionsById.end())
        continue;
      if (std::find(region->second->cores.begin(), region->second->cores.end(),
                    country->second) == region->second->cores.end())
        region->second->cores.push_back(country->second);
    }
  }

  for (const auto &claim : simulationExport.claimRecords) {
    const auto country = countriesByPolity.find(claim.polityId);
    const auto region = regionsById.find(claim.regionId);
    if (country == countriesByPolity.end() || region == regionsById.end())
      continue;
    const auto duplicate = std::find_if(
        region->second->claims.begin(), region->second->claims.end(),
        [&country, &claim](const auto &existing) {
          return existing.country == country->second &&
                 existing.source == claim.source;
        });
    if (duplicate == region->second->claims.end())
      region->second->claims.push_back({country->second, claim.source});
  }

  for (auto &[polityId, country] : countriesByPolity) {
    std::sort(country->ownedProvinces.begin(), country->ownedProvinces.end(),
              [](const auto &left, const auto &right) {
                return left->ID < right->ID;
              });
    std::sort(country->ownedRegions.begin(), country->ownedRegions.end(),
              [](const auto &left, const auto &right) {
                return left->ID < right->ID;
              });
    country->gatherCultureShares();
    std::shared_ptr<ArdaRegion> historicalNameRegion;
    const auto peak = simulationExport.historicalPolityPeaks.find(polityId);
    for (const auto regionId :
         peak == simulationExport.historicalPolityPeaks.end()
             ? std::vector<Simulation::RegionId>{}
             : peak->second.regionIds) {
      const auto region = regionsById.find(regionId);
      if (region != regionsById.end() && !region->second->name.empty() &&
          (!historicalNameRegion || region->second->totalPopulation >
                                        historicalNameRegion->totalPopulation))
        historicalNameRegion = region->second;
    }
    if (historicalNameRegion)
      country->name = historicalNameRegion->name;
    else if (const auto culture = country->getPrimaryCulture())
      country->name = culture->language->generateGenericCapitalizedWord();
    if (const auto culture = country->getPrimaryCulture())
      country->adjective = culture->language->getAdjectiveForm(country->name);
    country->tag =
        Arda::Names::generateTag(country->name, nData.disallowedTokens);
    countries.erase("P" + std::to_string(polityId));
    countries[country->tag] = country;

    for (const auto &province : country->ownedProvinces)
      province->owner = country->tag;
  }

  generateCountrySpecifics(generationAge, countries);
}

void saveCountries(std::map<std::string, std::shared_ptr<Country>> &countries,
                   const std::string &mappingPath) {
  std::string fileContent =
      "#r;g;b;tag;name;adjective;HOI4 fullName;ideology;allowElections;"
      "fascism;democratic;communism;neutrality;lastElection;warSupport;"
      "stability;convoyAmount;researchSlots\n";
  for (const auto &country : countries) {
    fileContent += country.second->exportLine();
    fileContent += "\n";
  }
  Fwg::Parsing::writeFile(mappingPath + "/countryMappings.txt", fileContent);
}

void generateCountrySpecifics(
    const Arda::Utils::GenerationAge &generationAge,
    std::map<std::string, std::shared_ptr<Country>> &countries) {
  // military: navalFocus, airFocus, landFocus
  for (int countryID = 0; auto &countryEntry : countries) {
    auto &country = countryEntry.second;
    country->ID = countryID++;

    // sort owned regions by ID
    std::sort(country->ownedRegions.begin(), country->ownedRegions.end(),
              [](const auto &a, const auto &b) { return a->ID < b->ID; });

    // military focus: first gather info about position of the country, taking
    // coastline into account
    auto coastalRegions = 0.0;
    for (auto &region : country->ownedRegions) {
      if (region->isCoastalToOcean()) {
        coastalRegions++;
      }
    }
    // naval focus goes from 0-50%. If we have a lot of coastal regions, we
    // focus on naval
    if (country->ownedRegions.empty()) {
      country->airFocus = country->navalFocus = country->landFocus = 0.0;
      continue;
    }
    country->airFocus = 0.0;
    country->navalFocus = std::clamp(
        (coastalRegions / country->ownedRegions.size() * 100.0), 0.0, 50.0);
    // only allow air focus in world war age
    if (generationAge == Arda::Utils::GenerationAge::WorldWar) {
      // TODO: Increase if our position is very remote?
      // now let's get the air focus, which primarily depends on randomness,
      // should be between 5 and 35%
      country->airFocus = RandNum::getRandom(5.0, 35.0);
    }
    // land focus is the rest
    country->landFocus = 100.0 - country->navalFocus - country->airFocus;
  }

  std::map<std::string, std::shared_ptr<Country>> rekeyed;
  for (const auto &[key, country] : countries) {
    if (!rekeyed.emplace(country->tag, country).second)
      throw std::runtime_error("Duplicate generated country tag");
    for (const auto &region : country->ownedRegions)
      for (const auto &province : region->ardaProvinces)
        province->owner = country->tag;
  }
  countries.swap(rekeyed);
}
} // namespace Arda::Countries
