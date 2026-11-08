#pragma once
#include "utils/ArdaUtils.h"
namespace Arda::Resources {
std::vector<float> generateResourceLayer(const Utils::ResConfig &config,
                                         int seed,
                                         const Fwg::Areas::AreaData &areas,
                                         Fwg::Climate::ClimateData &climate);
}