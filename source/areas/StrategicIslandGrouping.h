// Included inside Arda::Areas after the strategic-region geometry helpers.
struct StrategicIslandPlan {
  std::map<int, Fwg::Areas::AreaType> types;
  std::vector<std::vector<std::shared_ptr<ArdaRegion>>> offshore;
  std::map<int, int> coastalTargets;
};

StrategicIslandPlan
planStrategicIslands(const std::vector<std::shared_ptr<ArdaRegion>> &regions,
                     float factor, const StrategicRegionSettings &settings) {
  using namespace Fwg::Areas;
  StrategicIslandPlan plan;
  struct Unit {
    std::vector<std::shared_ptr<ArdaRegion>> members;
    std::set<int> bodies;
    std::vector<int> pixels;
    std::vector<int> centers;
  };
  std::vector<Unit> units;
  std::vector<std::shared_ptr<ArdaRegion>> mainland;
  size_t total = 0;
  const auto &cfg = Fwg::Cfg::Values();
  for (const auto &region : regions) {
    total += region->pixels.size();
    const auto subtype = region->areaSubType;
    const bool island =
        subtype == AreaSubType::Island || subtype == AreaSubType::CoastalIsland;
    const bool ocean = subtype == AreaSubType::Ocean ||
                       subtype == AreaSubType::OceanCoastal ||
                       subtype == AreaSubType::OceanIslandCoastal ||
                       subtype == AreaSubType::OceanMixedCoastal ||
                       subtype == AreaSubType::IslandEncompassingLake;
    plan.types[region->ID] = island || ocean ? AreaType::Sea : AreaType::Land;
    if (subtype == AreaSubType::Mainland)
      mainland.push_back(region);
    if (!island)
      continue;
    Unit unit;
    unit.members.push_back(region);
    for (const auto &province : region->provinces) {
      if (!province->isLand())
        continue;
      const auto pixels = province->getNonOwningPixelView();
      for (int pixel : pixels)
        unit.bodies.insert(strategicGeometry->body.at(pixel));
      unit.pixels.insert(unit.pixels.end(), pixels.begin(), pixels.end());
    }
    // Merge transitively: states and landmasses are indivisible units.
    for (size_t i = 0; i < units.size();) {
      bool shared = false;
      for (int body : unit.bodies)
        shared |= units[i].bodies.contains(body);
      if (!shared) {
        ++i;
        continue;
      }
      unit.members.insert(unit.members.end(), units[i].members.begin(),
                          units[i].members.end());
      unit.pixels.insert(unit.pixels.end(), units[i].pixels.begin(),
                         units[i].pixels.end());
      unit.bodies.insert(units[i].bodies.begin(), units[i].bodies.end());
      units.erase(units.begin() + i);
      i = 0;
    }
    units.push_back(std::move(unit));
  }
  const double area = total / (landStrategicRegionDensity * factor);
  const double length = std::sqrt(area);
  const double cutoff = settings.islandAreaFraction * area;
  std::vector<Proximity::PreparedCoastline> coasts;
  for (const auto &region : mainland)
    coasts.push_back(Proximity::prepareCoastline(region->ID, region->pixels,
                                                 cfg.width, 1600, false));
  std::vector<Unit> offshore;
  for (auto &unit : units) {
    std::sort(unit.pixels.begin(), unit.pixels.end());
    unit.pixels.erase(std::unique(unit.pixels.begin(), unit.pixels.end()),
                      unit.pixels.end());
    Fwg::Position position;
    position.calcWeightedCenter(unit.pixels, cfg.width, cfg.height);
    unit.centers.push_back(position.weightedCenter);
    auto coast =
        Proximity::prepareCoastline(-1, unit.pixels, cfg.width, 1600, false);
    std::vector<Proximity::CoastlineTarget> targets;
    for (const auto &target : coasts)
      targets.push_back({target.bodyId, &target});
    auto nearest = Proximity::findClosestBody(coast, targets, cfg.width, false);
    if (unit.pixels.size() < cutoff && settings.coastalReach > 0 && nearest &&
        nearest->squaredDistance <=
            std::pow(settings.coastalReach * length, 2)) {
      for (const auto &member : unit.members) {
        plan.types[member->ID] = AreaType::Land;
        plan.coastalTargets[member->ID] = nearest->targetBodyId;
      }
    } else
      offshore.push_back(std::move(unit));
  }
  // Greedy shortest-gap merging, with a complete-link extent bound.
  while (settings.islandGap > 0 && settings.groupExtent > 0) {
    size_t first = offshore.size(), second = first;
    double best = std::numeric_limits<double>::max();
    for (size_t i = 0; i < offshore.size(); ++i) {
      auto coast = Proximity::prepareCoastline(0, offshore[i].pixels, cfg.width,
                                               1600, false);
      for (size_t j = i + 1; j < offshore.size(); ++j) {
        bool compact = true;
        for (int a : offshore[i].centers)
          for (int b : offshore[j].centers)
            if (Proximity::pixelDistanceSquared(a, b, cfg.width, false) >
                std::pow(settings.groupExtent * length, 2))
              compact = false;
        if (!compact)
          continue;
        auto other = Proximity::prepareCoastline(1, offshore[j].pixels,
                                                 cfg.width, 1600, false);
        std::vector<Proximity::CoastlineTarget> targets{{1, &other}};
        auto gap = Proximity::findClosestBody(coast, targets, cfg.width, false);
        if (gap &&
            gap->squaredDistance <= std::pow(settings.islandGap * length, 2) &&
            gap->squaredDistance < best) {
          best = gap->squaredDistance;
          first = i;
          second = j;
        }
      }
    }
    if (first == offshore.size())
      break;
    auto &a = offshore[first];
    auto &b = offshore[second];
    a.members.insert(a.members.end(), b.members.begin(), b.members.end());
    a.pixels.insert(a.pixels.end(), b.pixels.begin(), b.pixels.end());
    a.centers.insert(a.centers.end(), b.centers.begin(), b.centers.end());
    offshore.erase(offshore.begin() + second);
  }
  for (const auto &unit : offshore) {
    if (unit.pixels.size() < cutoff)
      continue;
    plan.offshore.push_back(unit.members);
    for (const auto &member : unit.members)
      plan.types[member->ID] = AreaType::Land;
  }
  for (const auto &region : regions)
    if (region->areaSubType == AreaSubType::IslandEncompassingLake)
      for (const auto &neighbour : region->neighbours)
        if (neighbour && plan.types.at(neighbour->ID) == AreaType::Land &&
            (neighbour->areaSubType == AreaSubType::Island ||
             neighbour->areaSubType == AreaSubType::CoastalIsland)) {
          plan.types[region->ID] = AreaType::Land;
          for (auto &group : plan.offshore)
            if (std::find(group.begin(), group.end(), neighbour) !=
                group.end()) {
              group.push_back(region);
              break;
            }
          if (plan.coastalTargets.contains(neighbour->ID))
            plan.coastalTargets[region->ID] =
                plan.coastalTargets.at(neighbour->ID);
          break;
        }
  return plan;
}
