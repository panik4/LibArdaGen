#include "areas/ArdaRegion.h"
#include "countries/Country.h"
namespace Arda {
ArdaRegion::ArdaRegion() {}

ArdaRegion::ArdaRegion(const std::shared_ptr<Fwg::Areas::Region> &baseRegion)
    : Fwg::Areas::Region(*baseRegion), assigned(false), totalPopulation{-1} {}

ArdaRegion::~ArdaRegion() {}
void ArdaRegion::findLocator(Fwg::Civilization::LocationType locationType) {
  std::shared_ptr<Fwg::Civilization::Location> addLocation;
  std::size_t maxPixels = 0;
  for (auto &location : locations) {
    if (location->type == locationType) {
      if (location->pixels.size() > maxPixels) {
        // locator.xPos = location->position.widthCenter;
        // locator.yPos = location->position.heightCenter;
        maxPixels = location->pixels.size();
        addLocation = location;
      }
    }
  }
  // add to significant locations
  if (maxPixels > 0) {
    significantLocations.push_back(addLocation);
  }
}

void ArdaRegion::findPortLocator() {
  findLocator(Fwg::Civilization::LocationType::Port);
}

void ArdaRegion::findCityLocator() {
  findLocator(Fwg::Civilization::LocationType::City);
}
void ArdaRegion::findMineLocator() {
  findLocator(Fwg::Civilization::LocationType::Mine);
}

void ArdaRegion::findFarmLocator() {
  findLocator(Fwg::Civilization::LocationType::Farm);
}

void ArdaRegion::findWoodLocator() {
  findLocator(Fwg::Civilization::LocationType::Forest);
}
void ArdaRegion::findWaterLocator() {
  findLocator(Fwg::Civilization::LocationType::WaterNode);
}
void ArdaRegion::findWaterPortLocator() {
  findLocator(Fwg::Civilization::LocationType::WaterPort);
}
std::shared_ptr<Fwg::Civilization::Location>
ArdaRegion::getLocation(Fwg::Civilization::LocationType type) {
  for (auto &location : locations) {
    if (location->type == type) {
      return location;
    }
  }
  return nullptr;
}
std::shared_ptr<Arda::Culture> Arda::ArdaRegion::getPrimaryCulture() {

  auto cultures = gatherCultures();
  if (cultures.empty()) {
    return nullptr;
  }

  auto primaryCulture = std::max_element(
      cultures.begin(), cultures.end(),
      [](const auto &a, const auto &b) { return a.second < b.second; });

  return primaryCulture->first;
}
std::string ArdaRegion::exportLine() const {
  std::string retLine = "";
  retLine += colour.toString() + ";";
  retLine += this->name + ";";
  retLine += std::to_string(this->totalPopulation) + ";";
  return retLine;
}
void ArdaRegion::importLine(const std::vector<std::string> & /*tokens*/) {}
std::map<std::shared_ptr<Arda::Culture>, double>
ArdaRegion::gatherCultures() const {
  std::map<std::shared_ptr<Arda::Culture>, double> cultures;
  for (auto &province : ardaProvinces) {
    auto provinceCultures = province->cultures;
    for (const auto &[culture, share] : provinceCultures) {
      cultures[culture] += share * static_cast<double>(province->population);
    }
  }
  return cultures;
}
std::map<std::shared_ptr<Arda::Religion>, double>
ArdaRegion::gatherReligions() const {
  std::map<std::shared_ptr<Arda::Religion>, double> religions;
  for (auto &province : ardaProvinces) {
    auto provinceReligions = province->religions;
    for (const auto &[religion, share] : provinceReligions) {
      religions[religion] += share * static_cast<double>(province->population);
    }
  }
  return religions;
}

template <class Archive>
void ArdaRegion::serialize(Archive &ar, const unsigned int /*version*/) {
  ar &boost::serialization::base_object<Fwg::Areas::Region>(*this);
  ar & cores;
  ar & owner;
  ar & superRegionID;
  ar & effectiveVegetation;
  ar & resources;
  ar & worldPopulationShare & averageDevelopment & importanceScore;
  ar & relativeImportance & totalPopulation & gdp & worldEconomicActivityShare;
  ar & assigned;
  if constexpr (Archive::is_saving::value) {
    std::vector<int> types;
    for (auto t : topographyTypes)
      types.push_back(static_cast<int>(t));
    ar & types;
  } else {
    std::vector<int> types;
    ar & types;
    topographyTypes.clear();
    for (int t : types)
      topographyTypes.insert(
          static_cast<Arda::Civilization::TopographyType>(t));
  }
  ar & snowChance & lightRainChance & heavyRainChance;
  ar & blizzardChance & mudChance & sandStormChance;
  ar & ardaProvinces;
  ar & temperatureRange & dateRange;
  ar & significantLocations;
}

} // namespace Arda

BOOST_CLASS_EXPORT_IMPLEMENT(Arda::ArdaRegion)
template void Arda::ArdaRegion::serialize(boost::archive::binary_oarchive &,
                                          unsigned int);
template void Arda::ArdaRegion::serialize(boost::archive::binary_iarchive &,
                                          unsigned int);
