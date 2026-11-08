#pragma once
#include "countries/Country.h"
namespace Arda::Countries {
struct CountryRanking {
  std::vector<std::shared_ptr<Country>> ordered;
  std::map<int, std::vector<std::shared_ptr<Country>>> scores;
  std::map<Rank, std::vector<std::shared_ptr<Country>>> byRank;
};
CountryRanking
assignCountryRanks(const std::vector<std::shared_ptr<Country>> &countries,
                   int numMajorPowers, int numSecondaryPowers,
                   int numRegionalPowers, int numLocalPowers);
} // namespace Arda::Countries