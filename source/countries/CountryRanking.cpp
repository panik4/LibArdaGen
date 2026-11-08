#include "countries/CountryRanking.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace Arda::Countries {
CountryRanking
assignCountryRanks(const std::vector<std::shared_ptr<Country>> &countries,
                   int numMajorPowers, int numSecondaryPowers,
                   int numRegionalPowers, int numLocalPowers) {
  if (numMajorPowers < 0 || numSecondaryPowers < 0 || numRegionalPowers < 0 ||
      numLocalPowers < 0)
    throw std::invalid_argument("Invalid rank quotas");
  CountryRanking result;
  double maxScore = 0;
  for (const auto &country : countries) {
    if (!country || !std::isfinite(country->importanceScore) ||
        country->importanceScore < 0)
      throw std::invalid_argument("Invalid country ranking score");
    country->rank = Rank::Unranked;
    country->relativeScore = 0;
    maxScore = std::max(maxScore, country->importanceScore);
    result.scores[static_cast<int>(country->importanceScore)].push_back(
        country);
  } // init countriesByRank
  result.byRank = {{Arda::Rank::GreatPower, {}},
                   {Arda::Rank::SecondaryPower, {}},
                   {Arda::Rank::RegionalPower, {}},
                   {Arda::Rank::LocalPower, {}},
                   {Arda::Rank::MinorPower, {}}};

  for (auto it = result.scores.rbegin(); it != result.scores.rend(); ++it) {
    std::sort(it->second.begin(), it->second.end(),
              [](const auto &a, const auto &b) {
                return a->importanceScore != b->importanceScore
                           ? a->importanceScore > b->importanceScore
                           : a->tag < b->tag;
              });
    for (const auto &entry : it->second) {
      result.ordered.push_back(entry);
      if (entry->importanceScore > 0.0) {
        entry->relativeScore = entry->importanceScore / maxScore;
        if (numMajorPowers > result.byRank.at(Arda::Rank::GreatPower).size()) {
          result.byRank[Arda::Rank::GreatPower].push_back(entry);
          entry->rank = Arda::Rank::GreatPower;
        } else if (numSecondaryPowers >
                   result.byRank.at(Arda::Rank::SecondaryPower).size()) {
          result.byRank[Arda::Rank::SecondaryPower].push_back(entry);
          entry->rank = Arda::Rank::SecondaryPower;
        } else if (numRegionalPowers >
                   result.byRank.at(Arda::Rank::RegionalPower).size()) {
          result.byRank[Arda::Rank::RegionalPower].push_back(entry);
          entry->rank = Arda::Rank::RegionalPower;
        } else if (numLocalPowers >
                   result.byRank.at(Arda::Rank::LocalPower).size()) {
          result.byRank[Arda::Rank::LocalPower].push_back(entry);
          entry->rank = Arda::Rank::LocalPower;
        } else {
          result.byRank[Arda::Rank::MinorPower].push_back(entry);
          entry->rank = Arda::Rank::MinorPower;
        }
      }
    }
  }
  return result;
}
} // namespace Arda::Countries
