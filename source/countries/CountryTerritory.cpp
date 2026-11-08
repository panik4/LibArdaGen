#include "countries/CountryGen.h"
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace Arda::Countries {
void refreshTerritoryData(
    std::map<std::string, std::shared_ptr<Country>> &countries,
    std::vector<std::shared_ptr<Fwg::Areas::Region>> &baseRegions,
    std::vector<std::shared_ptr<ArdaRegion>> &regions,
    const std::vector<std::shared_ptr<ArdaProvince>> &provinces,
    const Fwg::Areas::AreaGenerationContext &context) {
  std::map<std::string, std::shared_ptr<Country>> rekeyed;
  std::unordered_set<const ArdaRegion *> currentRegions;
  std::unordered_set<const ArdaProvince *> currentProvinces;
  std::unordered_map<const ArdaRegion *, std::shared_ptr<Country>> owners;
  std::unordered_set<const ArdaProvince *> regionProvinces;
  if (baseRegions.size() != regions.size())
    throw std::runtime_error("Territory region collections do not match");
  for (size_t i = 0; i < regions.size(); ++i) {
    const auto &region = regions[i];
    if (!region || region->ID != i || baseRegions[i].get() != region.get())
      throw std::runtime_error(
          "Territory references replaced or invalid geography");
    currentRegions.insert(region.get());
  }
  for (const auto &province : provinces) {
    if (!province || !currentProvinces.insert(province.get()).second)
      throw std::runtime_error("Invalid territory province collection");
  }
  for (const auto &region : regions)
    for (const auto &province : region->ardaProvinces) {
      if (!province || !currentProvinces.contains(province.get()) ||
          !regionProvinces.insert(province.get()).second)
        throw std::runtime_error(
            "Region references missing or duplicated province");
    }
  for (const auto &[key, country] : countries) {
    if (!country || country->tag.empty() ||
        !rekeyed.emplace(country->tag, country).second)
      throw std::runtime_error(
          "Empty or duplicate country tag in territory refresh");
    for (const auto &region : country->ownedRegions) {
      if (!region || !currentRegions.contains(region.get()))
        throw std::runtime_error("Country territory belongs to replaced "
                                 "geography; recreate country territory");
      const auto [existing, inserted] = owners.emplace(region.get(), country);
      if (!inserted)
        throw std::runtime_error("Region " + std::to_string(region->ID) +
                                 " claimed more than once by countries " +
                                 existing->second->tag + " and " +
                                 country->tag);
    }
  }
  // All ownership references are validated before committing derived links.
  countries.swap(rekeyed);
  for (const auto &province : provinces)
    province->owner.clear();
  for (const auto &region : regions) {
    const auto found = owners.find(region.get());
    region->owner = found == owners.end() ? nullptr : found->second;
    region->assigned = static_cast<bool>(region->owner);
    for (const auto &province : region->ardaProvinces)
      province->owner = region->owner ? region->owner->tag : "";
  }
  evaluateCountryNeighbours(baseRegions, regions, countries, context);
  for (const auto &[tag, country] : countries) {
    country->gatherCultureShares();
    country->evaluateProvinces();
  }
}
} // namespace Arda::Countries
