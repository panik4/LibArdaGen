#pragma once
#include "utils/FwgGenerationState.h"

namespace Arda {
struct ArdaGenerationState {
  Fwg::Availability development = Fwg::Availability::Unavailable;
  Fwg::Availability population = Fwg::Availability::Unavailable;
  Fwg::Availability economy = Fwg::Availability::Unavailable;
  Fwg::Availability cultures = Fwg::Availability::Unavailable;
  Fwg::Availability naturalFeatures = Fwg::Availability::Unavailable;
  Fwg::Availability locations = Fwg::Availability::Unavailable;
  Fwg::Availability simulation = Fwg::Availability::Unavailable;
  template <class Archive> void serialize(Archive &ar, unsigned int) {
    ar & development & population & economy & cultures & naturalFeatures &
        locations;
    // Simulation output is not part of world saves.
  }
};
} // namespace Arda
