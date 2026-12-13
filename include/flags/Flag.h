#pragma once
#include "FastWorldGenerator.h"
#include "io/Textures.h"
#include "parsing/ArdaParserUtils.h"
#include "utils/ArdaUtils.h"
#include "utils/SerialisationFwd.h"
#include <set>

namespace Arda::Gfx {
struct FlagLayout {
  enum class Kind { General, Focal, HorizontalBands, VerticalBands };
  Kind kind = Kind::General;
  std::vector<int> regions;
  int focalRegion = -1;
  std::pair<double, double> centre{40.5, 25.5};
  std::vector<std::pair<double, double>> anchors;
};
struct FlagInfo {
  struct Scheme {
    std::string name;
    std::map<std::string, std::vector<std::string>> families;
    std::map<std::string, Fwg::Gfx::Colour> fallback;
  };
  std::map<Fwg::Gfx::Colour, std::string> flagColourGroups;
  std::vector<std::string> symbolColourGroups;
  bool applySymbol;
  FlagLayout layout;
  std::vector<Scheme> schemes;
};

struct SymbolInfo {
  bool replaceColour;
  std::set<Arda::Utils::Ideology> allowedIdeologies;
  int minSize;
  int preferredSize;
  int maxSize;
};

class Flag {
  struct BackgroundTemplate {
    std::vector<uint8_t> image;
    FlagInfo info;
  };
  struct SymbolTemplate {
    std::vector<uint8_t> image;
    SymbolInfo info;
    int width;
    int height;
  };
  static bool resourcesLoaded;
  static std::map<std::string, std::vector<Fwg::Gfx::Colour>> colourGroups;
  static std::vector<BackgroundTemplate> flagTemplates;
  static std::vector<SymbolTemplate> symbolTemplates;
  std::vector<Fwg::Gfx::Colour> recolourBackground(const FlagInfo &info);
  void compositeSymbol(const FlagInfo &info, Arda::Utils::Ideology ideology,
                       const std::vector<Fwg::Gfx::Colour> &palette);
  // containers
  std::vector<Fwg::Gfx::Colour> colours;
  std::vector<unsigned char> image;

public:
  // vars
  int width = 0;
  int height = 0;
  // constructors/destructors
  Flag() = default;
  Flag(const int width, const int height, Arda::Utils::Ideology ideology);

  // methods - image read/write
  void setPixel(const Fwg::Gfx::Colour colour, const int x, const int y);
  void setPixel(const Fwg::Gfx::Colour colour, const int index);
  std::vector<unsigned char> getFlag() const;
  // methods - utils
  std::vector<unsigned char> resize(const int width, const int height) const;
  void flip();
  static std::vector<unsigned char>
  resize(const int width, const int height,
         const std::vector<unsigned char> &tImage, const int inWidth,
         const int inHeight);
  static void loadResources(const std::string &resourcePath);

  template <class Archive>
  void serialize(Archive &ar, const unsigned int /*version*/) {
    ar & width & height & image & colours;
  }
};
} // namespace Arda::Gfx
