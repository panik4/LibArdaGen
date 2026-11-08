#include "areas/ProvinceRoute.h"
namespace Arda::Areas {
std::vector<int> traceProvinceRoute(std::span<const int> pixels,
                                    const Fwg::Areas::AreaData &areas,
                                    const Fwg::Gfx::Image &provinceMap) {
  if (provinceMap.width() <= 0)
    return {};
  std::vector<int> result;
  int previousPixel = -1;
  for (int pixel : pixels) {
    if (pixel < 0 || pixel >= static_cast<int>(provinceMap.size()))
      return {};
    if (previousPixel >= 0) {
      const int width = provinceMap.width();
      int dx = std::abs(pixel % width - previousPixel % width);
      dx = std::min(dx, width - dx);
      if (dx + std::abs(pixel / width - previousPixel / width) != 1)
        return {};
    }
    previousPixel = pixel;
    if (!areas.provinceColourMap.contains(provinceMap[pixel]))
      return {};
    const auto &province = areas.provinceColourMap.at(provinceMap[pixel]);
    if (!province || province->ID < 0 ||
        province->ID >= static_cast<int>(areas.provinces.size()) ||
        !areas.provinces[province->ID])
      return {};
    if (!result.empty() && result.back() == province->ID)
      continue;
    if (!result.empty()) {
      const int previous = result.back();
      if (previous < 0 || previous >= static_cast<int>(areas.provinces.size()))
        return {};
      const auto &neighbors = areas.provinces[previous]->neighbours;
      if (std::none_of(neighbors.begin(), neighbors.end(),
                       [&](const auto &other) {
                         return other && other->ID == province->ID;
                       })) {

        return {};
      }
    }
    result.push_back(province->ID);
  }
  return result;
}
} // namespace Arda::Areas
