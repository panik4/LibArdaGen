// Generation-local geometry; imported province metadata is never rewritten.
using StrategicMembers = std::vector<std::shared_ptr<ArdaRegion>>;
struct StrategicGeometry {
  std::vector<int> body;
  std::map<int, std::set<int>> neighbours;
  std::map<int, std::vector<int>> componentsByState;
  std::vector<int> componentBody;
  std::vector<std::set<int>> componentEdges;
  std::map<std::vector<int>, bool> evaluations;
  std::set<std::vector<int>> failedPartitions;
  size_t remaining = 4096, evaluated = 0, hits = 0;
  bool enforceBudget = true, exhausted = false;
  std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  explicit StrategicGeometry(const StrategicMembers &regions) {
    Fwg::Utils::Logging::logLine(
        "Preparing strategic physical geometry: states=", regions.size());
    const int width = Fwg::Cfg::Values().width;
    size_t size = Fwg::Cfg::Values().processingArea;
    for (const auto &region : regions)
      for (const auto &province : region->provinces)
        for (int p : province->getNonOwningPixelView())
          if (p >= 0)
            size = std::max(size, static_cast<size_t>(p) + 1);
    body.assign(size, -1);
    std::vector<int> owner(size, -1);
    for (const auto &region : regions)
      for (const auto &province : region->provinces) {
        if (!province->isLand())
          continue;
        for (int p : province->getNonOwningPixelView())
          if (p >= 0) {
            body[p] = -2;
            owner[p] = region->ID;
          }
      }
    int nextBody = 0;
    for (size_t start = 0; start < body.size(); ++start) {
      if (body[start] != -2)
        continue;
      std::queue<int> pending;
      pending.push(static_cast<int>(start));
      body[start] = nextBody;
      while (!pending.empty()) {
        int p = pending.front();
        pending.pop();
        const int candidates[]{p % width ? p - 1 : -1,
                               p % width + 1 < width ? p + 1 : -1, p - width,
                               p + width};
        for (int q : candidates) {
          if (q < 0 || static_cast<size_t>(q) >= body.size() || body[q] == -1)
            continue;
          if (owner[p] != owner[q])
            neighbours[owner[p]].insert(owner[q]);
          if (body[q] == -2) {
            body[q] = nextBody;
            pending.push(q);
          }
        }
      }
      ++nextBody;
    }
    std::vector<int> component(size, -1);
    for (size_t start = 0; start < size; ++start) {
      if (owner[start] < 0 || component[start] >= 0)
        continue;
      int id = static_cast<int>(componentBody.size());
      componentBody.push_back(body[start]);
      componentEdges.emplace_back();
      componentsByState[owner[start]].push_back(id);
      std::queue<int> pending;
      pending.push(static_cast<int>(start));
      component[start] = id;
      while (!pending.empty()) {
        int p = pending.front();
        pending.pop();
        int candidates[]{p % width ? p - 1 : -1,
                         p % width + 1 < width ? p + 1 : -1, p - width,
                         p + width};
        for (int q : candidates)
          if (q >= 0 && static_cast<size_t>(q) < size && component[q] < 0 &&
              owner[q] == owner[start]) {
            component[q] = id;
            pending.push(q);
          }
      }
    }
    for (size_t p = 0; p < size; ++p) {
      if (component[p] < 0)
        continue;
      int candidates[]{p % width + 1 < width ? static_cast<int>(p) + 1 : -1,
                       static_cast<int>(p) + width};
      for (int q : candidates)
        if (q >= 0 && static_cast<size_t>(q) < size && component[q] >= 0 &&
            component[q] != component[p]) {
          componentEdges[component[p]].insert(component[q]);
          componentEdges[component[q]].insert(component[p]);
        }
    }
    Fwg::Utils::Logging::logLine(
        "Strategic geometry prepared: physical bodies=", nextBody,
        " states=", regions.size());
  }
  static std::vector<int> key(const StrategicMembers &members) {
    std::vector<int> result;
    for (const auto &member : members)
      result.push_back(member->ID);
    std::sort(result.begin(), result.end());
    return result;
  }
};
thread_local StrategicGeometry *strategicGeometry = nullptr;
struct StrategicGeometryScope {
  StrategicGeometry *previous;
  explicit StrategicGeometryScope(StrategicGeometry &geometry)
      : previous(strategicGeometry) {
    strategicGeometry = &geometry;
  }
  ~StrategicGeometryScope() { strategicGeometry = previous; }
};
