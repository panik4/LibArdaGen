#pragma once
#include "FastWorldGenerator.h"
#include <span>
namespace Arda::Areas {
std::vector<int> traceProvinceRoute(std::span<const int> pixels,
                                    const Fwg::Areas::AreaData &areas,
                                    const Fwg::Gfx::Image &provinceMap);
}