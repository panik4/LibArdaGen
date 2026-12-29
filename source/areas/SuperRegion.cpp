#include "areas/SuperRegion.h"
#include <cmath>
namespace Arda {
SuperRegion::SuperRegion() {}
void SuperRegion::addRegion(std::shared_ptr<ArdaRegion> region) {
  this->ardaRegions.push_back(region);
  region->superRegionID = this->ID;
}
void SuperRegion::removeRegion(std::shared_ptr<ArdaRegion> region) {
  for (auto &reg : ardaRegions) {
    if (reg->ID == region->ID) {
      ardaRegions.erase(
          std::remove(ardaRegions.begin(), ardaRegions.end(), reg),
          ardaRegions.end());
      break;
    }
  }
}
void SuperRegion::setType() {
  bool foundLand = false;
  bool foundSea = false;
  for (auto &reg : ardaRegions) {
    for (auto &prov : reg->provinces) {
      if (prov->isSea()) {
        foundSea = true;
      } else {
        foundLand = true;
      }
    }
  }
  if (foundLand && !foundSea) {
    this->areaType = Fwg::Areas::AreaType::Land;
  }
  if (!foundLand && foundSea) {
    this->areaType = Fwg::Areas::AreaType::Sea;
  }
  if (foundLand && foundSea) {
    this->areaType = Fwg::Areas::AreaType::Mixed;
  }
}
// gathers all pixels from all regions in the super region, calculates the
// weighted position
bool Arda::SuperRegion::checkPosition() {
  if (Fwg::Cfg::Values().debugLevel > -1) {
    std::vector<int> regionPixels;
    for (auto &reg : ardaRegions) {
      for (auto &prov : reg->provinces) {
        for (const auto pix : prov->getNonOwningPixelView()) {
          regionPixels.push_back(pix);
        }
      }
    }
    auto &config = Fwg::Cfg::Values();
    this->position.calcWeightedCenter(regionPixels, config.width,
                                      config.height);
    if (!this->position.centerPresent(regionPixels)) {
      Fwg::Utils::Logging::logLine("Warning: Weighted center not inside the "
                                   "pixels of the super region with ID: ",
                                   this->ID + 1,
                                   " type is: ", (int)this->areaType);
      // print the position of the super region
      Fwg::Utils::Logging::logLine("This SuperRegion's weighted center: ",
                                   this->position);
      return true;
      // now we check the type of the super region our center is actually in
      // for (auto &superReg : superRegions) {
      //  std::unordered_set<int> othersPixels;
      //  for (auto &reg : superReg->ardaRegions) {
      //    for (auto &prov : reg->provinces) {
      //      for (const auto pix : prov->getNonOwningPixelView()) {
      //        othersPixels.insert(pix);
      //      }
      //    }
      //  }
      //  if (othersPixels.find(this->position.weightedCenter) !=
      //      othersPixels.end()) {
      //    Fwg::Utils::Logging::logLine(
      //        "The center is in super region with ID: ", superReg->ID + 1,
      //        " type is: ", (int)superReg->areaType);

      //    // Print the neighbor's weighted center for comparison
      //    Fwg::Utils::Logging::logLine(
      //        "Neighbor SuperRegion's weighted center: ", superReg->position);

      //    // Compare the two weighted centers
      //    Fwg::Utils::Logging::logLine(
      //        "Distance between centers: ",
      //        Fwg::Utils::Math::getDistance(this->position.weightedCenter,
      //                                superReg->position.weightedCenter,
      //                                Fwg::Cfg::Values().width));
      //  }
      //}
    }
  }
  return false;
}
std::vector<Cluster> Arda::SuperRegion::getClusters(
    const std::vector<std::shared_ptr<ArdaRegion>> &regions) {
  std::vector<Cluster> clusters;

  // Mark all regions in this superregion as unvisited
  std::unordered_set<int> visited;
  auto allOwnRegions = this->ardaRegions; // all regions in this superregion

  // Helper lambda for DFS
  auto dfs = [&](auto &&self, std::shared_ptr<ArdaRegion> current,
                 std::vector<std::shared_ptr<ArdaRegion>> &cluster) -> void {
    visited.insert(current->ID);
    cluster.push_back(current);

    for (auto neighbour : current->neighbours) {
      if (neighbour == nullptr)
        continue; // skip invalid IDs

      auto neighbor = regions[neighbour->ID];
      // Only visit neighbors belonging to the same superregion
      if (neighbor && visited.find(neighbor->ID) == visited.end()) {
        if (std::find(allOwnRegions.begin(), allOwnRegions.end(), neighbor) !=
            allOwnRegions.end()) {
          self(self, neighbor, cluster);
        }
      }
    }
  };

  // Main loop: start DFS for each unvisited region
  for (auto &region : allOwnRegions) {
    if (visited.find(region->ID) == visited.end()) {
      std::vector<std::shared_ptr<ArdaRegion>> cluster;
      dfs(dfs, region, cluster);
      // Create a Cluster object and add it to the result
      Cluster clusterObj;
      clusterObj.regions = std::move(cluster);
      // gather all pixels from the cluster
      for (const auto &reg : clusterObj.regions) {
        clusterObj.getPixelsForManipulation().insert(
            clusterObj.getPixelsForManipulation().end(),
            reg->getNonOwningPixelView().begin(),
            reg->getNonOwningPixelView().end());
      }

      clusters.push_back(std::move(clusterObj));
    }
  }

  return clusters;
}

void SuperRegion::refreshWeather() {
  std::vector<MonthlyWeather> next(12);
  double total = 0;
  double rainfallTotal = 0;
  for (const auto &region : ardaRegions) {
    if (!region)
      throw std::runtime_error("Missing weather region");
    for (const auto &province : region->ardaProvinces) {
      if (!province)
        throw std::runtime_error("Missing weather province");
      const double weight = static_cast<double>(province->size());
      if (!weight)
        continue;
      if (province->weatherMonths.size() != 12)
        throw std::runtime_error("Incomplete province weather");
      total += weight;
      if (!std::isfinite(province->annualPrecipitationMm) ||
          province->annualPrecipitationMm < 0)
        throw std::runtime_error("Invalid annual precipitation");
      rainfallTotal += weight * province->annualPrecipitationMm;
      for (int month = 0; month < 12; ++month) {
        const auto &values = province->weatherMonths[month];
        if (!std::isfinite(values.deviation) ||
            !std::isfinite(values.temperatureCelsius))
          throw std::runtime_error("Invalid province weather");
        next[month].deviation += weight * values.deviation;
        next[month].temperatureCelsius += weight * values.temperatureCelsius;
      }
    }
  }
  if (!total)
    throw std::runtime_error("Cannot aggregate empty superregion weather");
  for (auto &month : next) {
    month.deviation /= total;
    month.temperatureCelsius /= total;
  }
  annualPrecipitationMm = rainfallTotal / total;
  weatherMonths = std::move(next);
}
template <class Archive>
void SuperRegion::serialize(Archive &ar, const unsigned int /*version*/) {
  ar &boost::serialization::base_object<Fwg::Areas::Area>(*this);
  ar & name;
  ar & ardaRegions;
  ar & regionClusters;
  // ar & neighbourSuperRegions;
  ar & centerOutsidePixels & weatherMonths & annualPrecipitationMm;
}

} // namespace Arda

BOOST_CLASS_EXPORT_IMPLEMENT(Arda::SuperRegion)
template void Arda::SuperRegion::serialize(boost::archive::binary_oarchive &,
                                           unsigned int);
template void Arda::SuperRegion::serialize(boost::archive::binary_iarchive &,
                                           unsigned int);
