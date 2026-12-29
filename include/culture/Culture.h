#pragma once
#include "areas/Area.h"
#include "entities/Colour.h"
#include "language/Language.h"
#include "utils/SerialisationFwd.h"
#include <string>
namespace Arda {
class CultureGroup;

enum VisualType { ASIAN, AFRICAN, ARABIC, CAUCASIAN, SOUTH_AMERICAN };

class Culture {

public:
  std::string name;
  std::string adjective;
  // the area that is the center
  std::shared_ptr<Fwg::Areas::Area> centerOfCulture;
  Fwg::Gfx::Colour colour;
  std::shared_ptr<Arda::Language> language;
  std::shared_ptr<CultureGroup> cultureGroup;
  VisualType visualType;
  int cityStyle = 2;

  template <class Archive>
  void serialize(Archive &ar, const unsigned int /*version*/);
};

} // namespace Arda
