#include "flags/Flag.h"
#include <cmath>
#include <limits>

namespace Arda::Gfx {
namespace {
using Colour = Fwg::Gfx::Colour;
namespace PU = Fwg::Parsing;
#ifdef ARDA_FLAG_PREVIEW
struct PlacementReport {
  int width = 0, height = 0, symbols = 0, x = 0, y = 0, background = -1,
      layout = 0;
  bool secondary = false;
  int anchorRank = -1, symbolIndex = -1, treatment = -1;
  bool neutralFallback = false, cachedAssignment = false;
  std::string scheme, assignment;
};
thread_local PlacementReport placementReport;
#endif
template <class T> void randomOrder(std::vector<T> &values) {
  for (size_t n = values.size(); n > 1; --n)
    std::swap(values[n - 1], values[RandNum::getRandom(n - 1)]);
}
bool assignScheme(const FlagInfo::Scheme &scheme,
                  const std::map<std::string, std::vector<Colour>> &families,
                  const std::vector<std::string> &roles,
                  std::map<std::string, Colour> &assignment, bool randomize) {
  assignment.clear();
  size_t visits = 0;
  auto search = [&](auto &&self, size_t index) -> bool {
    if (index == roles.size())
      return true;
    auto names = scheme.families.at(roles[index]);
    if (randomize)
      randomOrder(names);
    for (const auto &name : names) {
      auto shades = families.at(name);
      if (randomize)
        randomOrder(shades);
      for (const auto &shade : shades) {
        if (++visits > 4096)
          return false;
        bool valid = true;
        for (const auto &[role, existing] : assignment)
          if (shade.distance(existing) < 90) {
            valid = false;
            break;
          }
        if (!valid)
          continue;
        assignment.emplace(roles[index], shade);
        if (self(self, index + 1))
          return true;
        assignment.erase(roles[index]);
      }
    }
    return false;
  };
  if (search(search, 0))
    return true;
  assignment.clear();
  return false;
}
std::vector<int> candidateSizes(int minimum, int preferred, int maximum) {
  std::set<int> unique{minimum, preferred, maximum};
  for (int i = 1; i <= 6; ++i)
    unique.insert(minimum + (maximum - minimum) * i / 7);
  std::vector<int> sizes(unique.begin(), unique.end());
  randomOrder(sizes);
  std::stable_sort(sizes.begin(), sizes.end(), [=](int a, int b) {
    return std::abs(a - preferred) < std::abs(b - preferred);
  });
  return sizes;
}
struct ContrastSample {
  int sourceX, sourceY, backgroundX, backgroundY;
};
std::vector<ContrastSample> contrastSamples(const std::vector<uint8_t> &symbol,
                                            int width, int height) {
  auto core = [&](int x, int y) {
    return x >= 0 && y >= 0 && x < width && y < height &&
           symbol[(y * width + x) * 4 + 3] >= 128;
  };
  std::vector<ContrastSample> result;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      if (!core(x, y))
        continue;
      result.push_back({x, y, x, y});
      for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}})
        if (!core(x + dx, y + dy))
          result.push_back({x, y, x + dx, y + dy});
    }
  return result;
}
Colour pixelColour(const std::vector<uint8_t> &image, size_t i) {
  return Colour(image[i + 2], image[i + 1], image[i]);
}
FlagLayout analyseLayout(const std::vector<uint8_t> &pixels, int w, int h) {
  FlagLayout layout;
  layout.centre = {(w - 1) / 2.0, (h - 1) / 2.0};
  layout.regions.assign(w * h, -1);
  struct Region {
    int area, left, right, top, bottom;
    bool edge;
    double x, y;
  };
  std::vector<Region> regions;
  for (int start = 0; start < w * h; ++start) {
    if (layout.regions[start] >= 0)
      continue;
    int id = static_cast<int>(regions.size());
    Region r{0, w, -1, h, -1, false, 0, 0};
    std::vector<int> pending{start};
    layout.regions[start] = id;
    const auto colour = pixelColour(pixels, start * 4);
    for (size_t i = 0; i < pending.size(); ++i) {
      int p = pending[i], x = p % w, y = p / w;
      ++r.area;
      r.left = std::min(r.left, x);
      r.right = std::max(r.right, x);
      r.top = std::min(r.top, y);
      r.bottom = std::max(r.bottom, y);
      r.edge |= x == 0 || y == 0 || x == w - 1 || y == h - 1;
      r.x += x;
      r.y += y;
      for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        int nx = x + dx, ny = y + dy;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h)
          continue;
        int q = ny * w + nx;
        if (layout.regions[q] < 0 && pixelColour(pixels, q * 4) == colour) {
          layout.regions[q] = id;
          pending.push_back(q);
        }
      }
    }
    r.x /= r.area;
    r.y /= r.area;
    regions.push_back(r);
  }
  std::vector<int> focal;
  for (size_t id = 0; id < regions.size(); ++id) {
    const auto &r = regions[id];
    if (r.edge || r.area * 100 < w * h * 4)
      continue;
    int total = 0, hitsX = 0, hitsY = 0;
    for (int y = r.top; y <= r.bottom; ++y)
      for (int x = r.left; x <= r.right; ++x) {
        if (layout.regions[y * w + x] != static_cast<int>(id))
          continue;
        ++total;
        hitsX += layout.regions[y * w + r.left + r.right - x] ==
                 static_cast<int>(id);
        hitsY += layout.regions[(r.top + r.bottom - y) * w + x] ==
                 static_cast<int>(id);
      }
    if (hitsX * 10 >= total * 9 && hitsY * 10 >= total * 9)
      focal.push_back(static_cast<int>(id));
  }
  if (!focal.empty()) {
    int centrePixel = (h / 2) * w + w / 2;
    std::sort(focal.begin(), focal.end(), [&](int a, int b) {
      bool ac = layout.regions[centrePixel] == a,
           bc = layout.regions[centrePixel] == b;
      if (ac != bc)
        return ac;
      // Prefer nested central regions, otherwise the largest enclosed region.
      bool ab = regions[a].left <= w / 2 && regions[a].right >= w / 2 &&
                regions[a].top <= h / 2 && regions[a].bottom >= h / 2;
      bool bb = regions[b].left <= w / 2 && regions[b].right >= w / 2 &&
                regions[b].top <= h / 2 && regions[b].bottom >= h / 2;
      if (ab != bb)
        return ab;
      return ab ? regions[a].area < regions[b].area
                : regions[a].area > regions[b].area;
    });
    layout.kind = FlagLayout::Kind::Focal;
    layout.focalRegion = focal.front();
    const auto &r = regions[focal.front()];
    layout.centre = {(r.left + r.right) / 2.0, (r.top + r.bottom) / 2.0};
    return layout;
  }
  for (bool vertical : {true, false}) {
    int length = vertical ? w : h, across = vertical ? h : w;
    std::vector<int> dominant;
    bool valid = true;
    for (int i = 0; i < length; ++i) {
      std::map<Colour, int> counts;
      for (int j = 0; j < across; ++j)
        ++counts[pixelColour(pixels, (vertical ? j * w + i : i * w + j) * 4)];
      auto best = std::max_element(
          counts.begin(), counts.end(),
          [](const auto &a, const auto &b) { return a.second < b.second; });
      if (best->second * 100 < across * 98) {
        valid = false;
        break;
      }
      dominant.push_back(best->first.getHash());
    }
    if (!valid)
      continue;
    std::vector<std::pair<double, double>> anchors;
    for (int start = 0; start < length;) {
      int end = start + 1;
      while (end < length && dominant[end] == dominant[start])
        ++end;
      if (end - start < 8) {
        valid = false;
        break;
      }
      double c = (start + end - 1) / 2.0;
      anchors.push_back(vertical ? std::pair{c, (h - 1) / 2.0}
                                 : std::pair{(w - 1) / 2.0, c});
      start = end;
    }
    if (valid && anchors.size() > 1) {
      layout.kind = vertical ? FlagLayout::Kind::VerticalBands
                             : FlagLayout::Kind::HorizontalBands;
      layout.anchors = std::move(anchors);
      return layout;
    }
  }
  for (const auto &r : regions) {
    if (r.area * 100 < w * h * 4)
      continue;
    double x = (r.left + r.right) / 2.0, y = (r.top + r.bottom) / 2.0;
    if (std::abs(y - layout.centre.second) <= 1)
      layout.anchors.emplace_back(x, layout.centre.second);
    if (std::abs(x - layout.centre.first) <= 1)
      layout.anchors.emplace_back(layout.centre.first, y);
  }
  std::sort(layout.anchors.begin(), layout.anchors.end());
  layout.anchors.erase(
      std::unique(layout.anchors.begin(), layout.anchors.end()),
      layout.anchors.end());
  return layout;
}
std::vector<std::pair<int, int>> anchorPositions(const FlagLayout &layout,
                                                 int w, int h, int sw, int sh,
                                                 bool secondary, int branch) {
  std::vector<std::pair<int, int>> positions;
  auto add = [&](double cx, double cy) {
    std::pair<int, int> p{
        static_cast<int>(std::floor(cx - (sw - 1) / 2.0 + 0.5)),
        static_cast<int>(std::floor(cy - (sh - 1) / 2.0 + 0.5))};
    if (p.first >= 0 && p.second >= 0 && p.first + sw <= w &&
        p.second + sh <= h &&
        std::find(positions.begin(), positions.end(), p) == positions.end())
      positions.push_back(p);
  };
  if (secondary) {
    if (sw + 4 > w || sh + 4 > h)
      return positions;
    positions = {
        {2, 2}, {w - sw - 2, 2}, {2, h - sh - 2}, {w - sw - 2, h - sh - 2}};
    randomOrder(positions);
    return positions;
  }
  if (layout.kind == FlagLayout::Kind::Focal) {
    add(layout.centre.first, layout.centre.second);
    return positions;
  }
  if (layout.kind != FlagLayout::Kind::General) {
    if (branch < 60) {
      add((w - 1) / 2.0, (h - 1) / 2.0);
      return positions;
    }
    auto anchors = layout.anchors;
    randomOrder(anchors);
    for (auto [x, y] : anchors)
      if (std::abs(x - (w - 1) / 2.0) > 1 || std::abs(y - (h - 1) / 2.0) > 1)
        add(x, y);
    if (positions.empty())
      add((w - 1) / 2.0, (h - 1) / 2.0);
    return positions;
  }
  add((w - 1) / 2.0, (h - 1) / 2.0);
  auto anchors = layout.anchors;
  randomOrder(anchors);
  for (auto [x, y] : anchors)
    add(x, y);
  return positions;
}
bool fitsRegion(const FlagLayout &layout, int w, int h,
                const std::vector<uint8_t> &symbol, int sw, int sh, int x,
                int y, bool secondary) {
  if (layout.focalRegion < 0)
    return true;
  for (int sy = 0; sy < sh; ++sy)
    for (int sx = 0; sx < sw; ++sx) {
      if (symbol[(sy * sw + sx) * 4 + 3] < 128)
        continue;
      int bx = x + sx, by = y + sy;
      if (secondary) {
        if (layout.regions[by * w + bx] == layout.focalRegion)
          return false;
        continue;
      }
      for (auto [dx, dy] :
           {std::pair{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        int nx = bx + dx, ny = by + dy;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h ||
            layout.regions[ny * w + nx] != layout.focalRegion)
          return false;
      }
    }
  return true;
}
double luminance(const Colour &c) {
  auto linear = [](double v) {
    v /= 255.0;
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(c.getRed()) + 0.7152 * linear(c.getGreen()) +
         0.0722 * linear(c.getBlue());
}
bool distinct(const Colour &a, const Colour &b) {
  const auto x = luminance(a), y = luminance(b);
  return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05) >= 3.0;
}
bool compatible(const std::vector<uint8_t> &background, int width, int height,
                const std::vector<uint8_t> &symbol, int symbolWidth,
                const std::vector<ContrastSample> &samples, int x, int y,
                const Colour *replacement,
                std::map<std::pair<int, int>, bool> &cache) {
  size_t total[2] = {}, failures[2] = {};
  for (const auto &s : samples)
    if (x + s.backgroundX >= 0 && x + s.backgroundX < width &&
        y + s.backgroundY >= 0 && y + s.backgroundY < height)
      ++total[s.sourceX != s.backgroundX || s.sourceY != s.backgroundY];
  if (!total[0] && !total[1])
    return false;
  for (const auto &s : samples) {
    int bx = x + s.backgroundX, by = y + s.backgroundY;
    if (bx < 0 || by < 0 || bx >= width || by >= height)
      continue;
    auto foreground =
        replacement
            ? *replacement
            : pixelColour(symbol, (s.sourceY * symbolWidth + s.sourceX) * 4);
    auto behind = pixelColour(background, (by * width + bx) * 4);
    const auto under =
        pixelColour(background, ((y + s.sourceY) * width + x + s.sourceX) * 4);
    const int alpha = symbol[(s.sourceY * symbolWidth + s.sourceX) * 4 + 3];
    foreground = Colour(
        (foreground.getRed() * alpha + under.getRed() * (255 - alpha) + 127) /
            255,
        (foreground.getGreen() * alpha + under.getGreen() * (255 - alpha) +
         127) /
            255,
        (foreground.getBlue() * alpha + under.getBlue() * (255 - alpha) + 127) /
            255);
    auto key = std::pair{foreground.getHash(), behind.getHash()};
    auto [it, inserted] = cache.try_emplace(key, false);
    if (inserted)
      it->second = distinct(foreground, behind);
    if (!it->second &&
        ++failures[s.sourceX != s.backgroundX || s.sourceY != s.backgroundY] >
            total[s.sourceX != s.backgroundX || s.sourceY != s.backgroundY] /
                50)
      return false;
  }
  return true;
}
size_t imageSize(int width, int height) {
  if (width <= 0 || height <= 0 ||
      static_cast<size_t>(width) >
          std::numeric_limits<size_t>::max() / 4 / height)
    throw std::runtime_error("Flag: invalid image dimensions");
  return static_cast<size_t>(width) * height * 4;
}
Colour pickDistinctColour(const std::vector<Colour> &pool,
                          const std::vector<Colour> &existing) {
  if (pool.empty())
    throw std::runtime_error("Flag: empty colour pool");
  std::vector<Colour> valid, best;
  int bestDistance = -1;
  for (const auto &c : pool) {
    int distance = 765;
    for (const auto &e : existing)
      distance = std::min(distance, c.distance(e));
    if (distance >= 90)
      valid.push_back(c);
    if (distance > bestDistance) {
      best.clear();
      bestDistance = distance;
    }
    if (distance == bestDistance)
      best.push_back(c);
  }
  const auto &choices = valid.empty() ? best : valid;
  return choices[RandNum::getRandom(choices.size() - 1)];
}
std::string trim(std::string s) {
  const std::string whitespace =
      std::string(" ") + char(9) + char(13) + char(10);
  const auto start = s.find_first_not_of(whitespace);
  return start == std::string::npos
             ? ""
             : s.substr(start, s.find_last_not_of(whitespace) - start + 1);
}
double number(const std::string &s) {
  size_t end;
  const auto value = std::stod(trim(s), &end);
  if (end != trim(s).size() || !std::isfinite(value))
    throw std::runtime_error("invalid finite number: " + s);
  return value;
}
Colour parseColour(const std::string &s) {
  auto fields = PU::getTokens(s, ',');
  if (fields.size() != 3)
    throw std::runtime_error("RGB requires three channels: " + s);
  int rgb[3];
  for (int i = 0; i < 3; ++i) {
    auto n = number(fields[i]);
    if (n < 0 || n > 255 || n != std::floor(n))
      throw std::runtime_error("invalid RGB channel: " + fields[i]);
    rgb[i] = static_cast<int>(n);
  }
  return Colour(rgb[0], rgb[1], rgb[2]);
}
bool boolean(const std::string &s) {
  if (trim(s) == "true")
    return true;
  if (trim(s) == "false")
    return false;
  throw std::runtime_error("invalid boolean: " + s);
}
std::vector<std::string> metadata(const std::filesystem::path &path,
                                  size_t count) {
  auto lines = PU::getLines(path.string());
  std::vector<std::string> data;
  for (const auto &line : lines)
    if (!trim(line).empty())
      data.push_back(line);
  if (data.size() != 1)
    throw std::runtime_error("expected one metadata line");
  auto fields = PU::getTokens(data[0], ';');
  for (auto &f : fields)
    f = trim(f);
  if (fields.size() != count)
    throw std::runtime_error("incorrect metadata field count");
  return fields;
}
std::vector<uint8_t> readTemplate(const std::filesystem::path &path, int w,
                                  int h) {
  // readTGA returns pixels only, so verify dimensions from the TGA header too.
  std::ifstream file(path, std::ios::binary);
  unsigned char header[18]{};
  if (!file.read(reinterpret_cast<char *>(header), 18) ||
      (header[12] + 256 * header[13]) != w ||
      (header[14] + 256 * header[15]) != h)
    throw std::runtime_error("incorrect TGA dimensions: " + path.string());
  auto pixels = Textures::readTGA(path.string());
  if (pixels.size() != imageSize(w, h))
    throw std::runtime_error("incorrect pixel buffer");
  return pixels;
}
} // namespace
bool Flag::resourcesLoaded = false;
std::map<std::string, std::vector<Fwg::Gfx::Colour>> Flag::colourGroups;
std::vector<Flag::BackgroundTemplate> Flag::flagTemplates;
std::vector<Flag::SymbolTemplate> Flag::symbolTemplates;

Flag::Flag(int width, int height, Arda::Utils::Ideology ideology)
    : width(width), height(height) {
#ifdef ARDA_FLAG_PREVIEW
  placementReport = {};
#endif
  if (width != 82 || height != 52)
    throw std::runtime_error("Flag generation requires 82x52");
  if (!resourcesLoaded)
    throw std::runtime_error("Flag resources have not been initialized");
  const auto &background =
      flagTemplates[RandNum::getRandom(flagTemplates.size() - 1)];
  image = background.image;
#ifdef ARDA_FLAG_PREVIEW
  placementReport.background =
      static_cast<int>(&background - flagTemplates.data());
  placementReport.layout = static_cast<int>(background.info.layout.kind);
#endif
  const auto palette = recolourBackground(background.info);
  if (background.info.applySymbol)
    compositeSymbol(background.info, ideology, palette);
}
std::vector<Colour> Flag::recolourBackground(const FlagInfo &info) {
  const auto &scheme =
      info.schemes[RandNum::getRandom(info.schemes.size() - 1)];
  std::set<std::string> used;
  for (const auto &[source, role] : info.flagColourGroups)
    used.insert(role);
  std::map<std::string, Colour> assignment;
  const bool assigned = assignScheme(
      scheme, colourGroups, {used.begin(), used.end()}, assignment, true);
  if (!assigned)
    assignment = scheme.fallback;
#ifdef ARDA_FLAG_PREVIEW
  placementReport.scheme = scheme.name;
  placementReport.cachedAssignment = !assigned;
  for (const auto &[role, colour] : assignment) {
    std::string family;
    for (const auto &name : scheme.families.at(role))
      if (std::find(colourGroups.at(name).begin(), colourGroups.at(name).end(),
                    colour) != colourGroups.at(name).end()) {
        family = name;
        break;
      }
    placementReport.assignment +=
        role + ":" + family + ":" + colour.toString() + "|";
  }
#endif
  std::map<Colour, Colour> replacements;
  for (const auto &[source, role] : info.flagColourGroups)
    replacements.emplace(source, assignment.at(role));
  for (size_t i = 0; i < image.size(); i += 4) {
    setPixel(replacements.at(pixelColour(image, i)), static_cast<int>(i));
    image[i + 3] = 255;
  }
  std::vector<Colour> palette;
  auto symbolFamilies = scheme.families.at(info.symbolColourGroups.front());
  randomOrder(symbolFamilies);
  for (const auto &family : symbolFamilies) {
    auto shades = colourGroups.at(family);
    randomOrder(shades);
    palette.insert(palette.end(), shades.begin(), shades.end());
  }
  return palette;
}
void Flag::compositeSymbol(const FlagInfo &info, Arda::Utils::Ideology ideology,
                           const std::vector<Colour> &schemePalette) {
  std::vector<const SymbolTemplate *> eligible;
  for (const auto &symbol : symbolTemplates)
    if (symbol.info.allowedIdeologies.contains(ideology))
      eligible.push_back(&symbol);
  randomOrder(eligible);
  const int branch = RandNum::getRandom(0, 99);
  const bool selectedSecondary =
      info.layout.kind == FlagLayout::Kind::Focal
          ? branch < 15
          : info.layout.kind != FlagLayout::Kind::General && branch >= 90;
  const std::vector<bool> roles = info.layout.kind == FlagLayout::Kind::General
                                      ? std::vector<bool>{false, true}
                                      : std::vector<bool>{selectedSecondary};
  for (bool secondary : roles) {
    const auto anchors =
        anchorPositions(info.layout, width, height, 1, 1, secondary, branch);
    for (size_t anchorRank = 0; anchorRank < anchors.size(); ++anchorRank) {
#ifdef ARDA_FLAG_PREVIEW
      placementReport.secondary = secondary;
#endif
      std::map<std::pair<int, int>, bool> cache;
      for (size_t attempt = 0; attempt < std::min<size_t>(4, eligible.size());
           ++attempt) {
        const auto &entry = *eligible[attempt];

#ifdef ARDA_FLAG_PREVIEW
        if (anchorRank == 0 && (roles.size() == 1 || !secondary))
          ++placementReport.symbols;
#endif
        const int maximum =
            secondary ? entry.info.preferredSize / 2 : entry.info.maxSize;
        const int minimum = secondary ? 4 : entry.info.minSize;
        if (maximum < minimum)
          continue;
        const int preferred = secondary ? maximum : entry.info.preferredSize;
        for (int size : candidateSizes(minimum, preferred, maximum)) {
          for (int treatment = 0; treatment < 4; ++treatment) {
            const bool neutralFallback = treatment % 2;
            const bool outlined = treatment >= 2;
            if (outlined && !entry.info.replaceColour)
              continue;
            auto palette = neutralFallback
                               ? std::vector<Colour>{Colour(0, 0, 0),
                                                     Colour(255, 255, 255)}
                               : schemePalette;
            // Scheme candidates are already ordered family-first, then shade.
            if (neutralFallback)
              randomOrder(palette);
            if (!entry.info.replaceColour)
              palette.resize(1);
            const int longest = std::max(entry.width, entry.height);
            int sw = std::max(1, (entry.width * size + longest / 2) / longest);
            int sh = std::max(1, (entry.height * size + longest / 2) / longest);
            if (sw > width || sh > height)
              continue;
            auto symbol =
                resize(sw, sh, entry.image, entry.width, entry.height);
            if (outlined) {
              std::vector<uint8_t> padded((sw + 2) * (sh + 2) * 4, 0);
              for (int yy = 0; yy < sh; ++yy)
                for (int xx = 0; xx < sw; ++xx)
                  for (int c = 0; c < 4; ++c)
                    padded[((yy + 1) * (sw + 2) + xx + 1) * 4 + c] =
                        symbol[(yy * sw + xx) * 4 + c];
              symbol = std::move(padded);
              sw += 2;
              sh += 2;
            }
            auto samples = contrastSamples(symbol, sw, sh);
            if (samples.empty())
              continue;
            auto [ax, ay] = anchors[anchorRank];
            double cx = ax, cy = ay;
            auto restoreCentre = [&](const auto &point) {
              if (static_cast<int>(std::floor(point.first + 0.5)) == ax &&
                  static_cast<int>(std::floor(point.second + 0.5)) == ay) {
                cx = point.first;
                cy = point.second;
              }
            };
            for (const auto &point : info.layout.anchors)
              restoreCentre(point);
            restoreCentre(info.layout.centre);
            restoreCentre(std::pair{(width - 1) / 2.0, (height - 1) / 2.0});
            const int x =
                secondary
                    ? (cx < width / 2 ? 2 : width - sw - 2)
                    : static_cast<int>(std::floor(cx - (sw - 1) / 2.0 + 0.5));
            const int y =
                secondary
                    ? (cy < height / 2 ? 2 : height - sh - 2)
                    : static_cast<int>(std::floor(cy - (sh - 1) / 2.0 + 0.5));
            if (x < 0 || y < 0 || x + sw > width || y + sh > height)
              continue;
            {
              if (!fitsRegion(info.layout, width, height, symbol, sw, sh, x, y,
                              secondary))
                continue;
              for (const auto &colour : palette) {
                for (int borderChoice = 0; borderChoice < (outlined ? 2 : 1);
                     ++borderChoice) {
                  const Colour *replacement =
                      entry.info.replaceColour ? &colour : nullptr;
                  auto rendered = symbol;
                  if (outlined) {
                    Colour border =
                        borderChoice ? Colour(255, 255, 255) : Colour(0, 0, 0);
                    if (!distinct(colour, border))
                      continue;
                    for (int yy = 0; yy < sh; ++yy)
                      for (int xx = 0; xx < sw; ++xx) {
                        int i = (yy * sw + xx) * 4;
                        bool edge = false;
                        for (int dy = -1; dy <= 1; ++dy)
                          for (int dx = -1; dx <= 1; ++dx)
                            if (xx + dx >= 0 && xx + dx < sw && yy + dy >= 0 &&
                                yy + dy < sh &&
                                symbol[((yy + dy) * sw + xx + dx) * 4 + 3] >=
                                    128)
                              edge = true;
                        auto c = symbol[i + 3] >= 128 ? colour : border;
                        if (edge) {
                          for (int ch = 0; ch < 3; ++ch)
                            rendered[i + ch] = c.getBGR()[ch];
                          rendered[i + 3] = 255;
                        }
                      }
                    if (!fitsRegion(info.layout, width, height, rendered, sw,
                                    sh, x, y, secondary))
                      continue;
                    auto boundary = contrastSamples(rendered, sw, sh);
                    std::erase_if(boundary, [](const auto &s) {
                      return s.sourceX == s.backgroundX &&
                             s.sourceY == s.backgroundY;
                    });
                    if (!compatible(image, width, height, rendered, sw,
                                    boundary, x, y, nullptr, cache))
                      continue;
                    replacement = nullptr;
                  } else if (!compatible(image, width, height, symbol, sw,
                                         samples, x, y, replacement, cache))
                    continue;
                  for (int sy = 0; sy < sh; ++sy)
                    for (int sx = 0; sx < sw; ++sx) {
                      const int src = (sy * sw + sx) * 4;
                      const int dst = ((y + sy) * width + x + sx) * 4;
                      const auto c = replacement ? *replacement
                                                 : pixelColour(rendered, src);
                      const int alpha = rendered[src + 3];
                      for (int channel = 0; channel < 3; ++channel)
                        image[dst + channel] = static_cast<uint8_t>(
                            (c.getBGR()[channel] * alpha +
                             image[dst + channel] * (255 - alpha) + 127) /
                            255);
                    }
#ifdef ARDA_FLAG_PREVIEW
                  placementReport.anchorRank = static_cast<int>(anchorRank);
                  placementReport.symbolIndex =
                      static_cast<int>(&entry - symbolTemplates.data());
                  placementReport.treatment = treatment;
                  placementReport.x = x;
                  placementReport.y = y;
                  placementReport.width = sw;
                  placementReport.height = sh;
                  placementReport.neutralFallback = neutralFallback;
#endif
                  return;
                }
              }
            }
          }
        }
      }
    }
  }
}
void Flag::setPixel(Colour colour, int x, int y) {
  if (x < 0 || y < 0 || x >= width || y >= height)
    return;
  const size_t index = (static_cast<size_t>(y) * width + x) * 4;
  if (index > static_cast<size_t>(std::numeric_limits<int>::max()))
    return;
  setPixel(colour, static_cast<int>(index));
}
void Flag::setPixel(Colour colour, int index) {
  if (index < 0 || index % 4 || image.size() < 4 ||
      static_cast<size_t>(index) > image.size() - 4)
    return;
  for (int c = 0; c < 3; ++c)
    image[index + c] = colour.getBGR()[c];
}
std::vector<uint8_t> Flag::getFlag() const { return image; }
std::vector<uint8_t> Flag::resize(int targetWidth, int targetHeight) const {
  return resize(targetWidth, targetHeight, image, width, height);
}
std::vector<uint8_t> Flag::resize(int width, int height,
                                  const std::vector<uint8_t> &input,
                                  int inWidth, int inHeight) {
  const size_t outputSize = imageSize(width, height);
  if (input.size() != imageSize(inWidth, inHeight))
    throw std::runtime_error("Flag resize: source buffer size mismatch");
  std::vector<uint8_t> output(outputSize);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const auto sy = static_cast<size_t>(y) * inHeight / height;
      const auto sx = static_cast<size_t>(x) * inWidth / width;
      const auto src = (sy * inWidth + sx) * 4;
      const auto dst = (static_cast<size_t>(y) * width + x) * 4;
      std::copy_n(input.begin() + src, 4, output.begin() + dst);
    }
  return output;
}
void Flag::flip() {
  for (auto i = 0; i < height / 2; i++) {
    for (auto w = 0; w < width; w++) {
      auto abseIndex = 4 * (i * width + w);
      auto otherIndex = image.size() - abseIndex - 4 * (width - w) + 4 * w;
      for (int x = 0; x < 4; x++) {

        auto temp = image[abseIndex + x];
        image[abseIndex + x] = image[otherIndex + x];
        image[otherIndex + x] = temp;
      }
    }
  }
}

void Flag::loadResources(const std::string &resourcePath) {
  if (resourcesLoaded)
    return;
  decltype(colourGroups) groups;
  decltype(flagTemplates) backgrounds;
  decltype(symbolTemplates) symbols;
  std::map<std::string, FlagInfo::Scheme> schemes;
  const auto root = std::filesystem::path(resourcePath) / "flags";
  auto path = root / "colour_groups.txt";
  try {
    for (const auto &line : PU::getLines(path.string())) {
      if (trim(line).empty())
        continue;
      auto fields = PU::getTokens(line, ';');
      if (fields.size() < 2 || trim(fields[0]).empty())
        throw std::runtime_error("palette requires a name and colours");
      auto name = trim(fields[0]);
      if (groups.count(name))
        throw std::runtime_error("duplicate palette: " + name);
      for (size_t i = 1; i < fields.size(); ++i)
        groups[name].push_back(parseColour(fields[i]));
      auto &family = groups.at(name);
      std::sort(family.begin(), family.end());
      family.erase(std::unique(family.begin(), family.end()), family.end());
    }
    path = root / "colour_schemes.txt";
    for (const auto &line : PU::getLines(path.string())) {
      if (trim(line).empty())
        continue;
      auto fields = PU::getTokens(line, ';');
      if (fields.size() != 2 || trim(fields[0]).empty())
        throw std::runtime_error("scheme requires name and role mappings");
      FlagInfo::Scheme scheme;
      scheme.name = trim(fields[0]);
      for (const auto &mapping : PU::getTokens(fields[1], '|')) {
        auto pair = PU::getTokens(mapping, '=');
        if (pair.size() != 2)
          throw std::runtime_error("expected role=families");
        auto role = trim(pair[0]);
        std::vector<std::string> names;
        for (auto name : PU::getTokens(pair[1], ',')) {
          name = trim(name);
          if (!groups.count(name) || groups.at(name).empty())
            throw std::runtime_error("unknown or empty family: " + name);
          if (std::find(names.begin(), names.end(), name) == names.end())
            names.push_back(name);
        }
        if (role.empty() || names.empty() ||
            !scheme.families.emplace(role, names).second)
          throw std::runtime_error("empty or duplicate scheme role");
      }
      if (!schemes.emplace(scheme.name, scheme).second)
        throw std::runtime_error("duplicate scheme");
    }
    for (int i = 0; i < 100; ++i) {
      path = root / "flag_presets" / (std::to_string(i) + ".tga");
      if (!std::filesystem::exists(path))
        continue;
      auto pixels = readTemplate(path, 82, 52);
      path.replace_extension(".txt");
      auto fields = metadata(path, 4);
      FlagInfo info{};
      info.layout = analyseLayout(pixels, 82, 52);
      for (const auto &mapping : PU::getTokens(fields[0], '|')) {
        auto pair = PU::getTokens(mapping, '=');
        if (pair.size() != 2)
          throw std::runtime_error("expected explicit RGB=palette mapping");
        auto group = trim(pair[1]);

        if (!info.flagColourGroups.emplace(parseColour(pair[0]), group).second)
          throw std::runtime_error("duplicate RGB mapping");
      }
      for (size_t p = 0; p < pixels.size(); p += 4)
        if (!info.flagColourGroups.count(pixelColour(pixels, p)))
          throw std::runtime_error("missing RGB mapping for " +
                                   pixelColour(pixels, p).toString());
      info.applySymbol = boolean(fields[2]);
      info.symbolColourGroups = {fields[1]};
      std::set<std::string> used;
      for (const auto &[source, role] : info.flagColourGroups)
        used.insert(role);
      std::set<std::string> selected;
      for (auto name : PU::getTokens(fields[3], ',')) {
        name = trim(name);
        if (!selected.insert(name).second)
          throw std::runtime_error("duplicate permitted scheme: " + name);
        if (!schemes.count(name))
          throw std::runtime_error("unknown scheme: " + name);
        auto scheme = schemes.at(name);
        for (const auto &role : used)
          if (!scheme.families.count(role))
            throw std::runtime_error("scheme " + name + " missing role " +
                                     role);
        if (!scheme.families.count(fields[1]))
          throw std::runtime_error("scheme missing symbol role");
        if (!assignScheme(scheme, groups, {used.begin(), used.end()},
                          scheme.fallback, false))
          throw std::runtime_error("no valid assignment for scheme " + name);
        info.schemes.push_back(std::move(scheme));
      }
      if (info.schemes.empty())
        throw std::runtime_error("empty permitted schemes");
      info.layout = analyseLayout(pixels, 82, 52);
      backgrounds.push_back({std::move(pixels), std::move(info)});
    }
    for (int i = 0; i < 100; ++i) {
      path = root / "symbol_presets" / (std::to_string(i) + ".tga");
      if (!std::filesystem::exists(path))
        continue;
      auto pixels = readTemplate(path, 52, 52);
      path.replace_extension(".txt");
      auto fields = metadata(path, 5);
      SymbolInfo info{boolean(fields[0]), {}};
      for (const auto &token : PU::getTokens(fields[1], ',')) {
        const auto name = trim(token);
        const auto found = Arda::Utils::stringToIdeology.find(name);
        if (found == Arda::Utils::stringToIdeology.end())
          throw std::runtime_error("unknown allowed ideology: " + name);
        info.allowedIdeologies.insert(found->second);
      }
      if (info.allowedIdeologies.empty())
        throw std::runtime_error("allowed ideologies must not be empty");
      int *sizes[] = {&info.minSize, &info.preferredSize, &info.maxSize};
      for (int k = 0; k < 3; ++k) {
        double value = number(fields[k + 2]);
        if (value < 1 || value > 82 || value != std::floor(value))
          throw std::runtime_error("symbol sizes must be integers in [1,82]");
        *sizes[k] = static_cast<int>(value);
      }
      if (info.minSize > info.preferredSize ||
          info.preferredSize > info.maxSize)
        throw std::runtime_error("symbol size range is out of order");
      int left = 52, top = 52, right = -1, bottom = -1;
      for (int y = 0; y < 52; ++y)
        for (int x = 0; x < 52; ++x)
          if (pixels[(y * 52 + x) * 4 + 3]) {
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
          }
      if (right < left)
        throw std::runtime_error("fully transparent symbol");
      int w = right - left + 1, h = bottom - top + 1;
      std::vector<uint8_t> cropped(w * h * 4);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
          std::copy_n(pixels.begin() + ((y + top) * 52 + x + left) * 4, 4,
                      cropped.begin() + (y * w + x) * 4);
      symbols.push_back({std::move(cropped), std::move(info), w, h});
    }
    if (backgrounds.empty())
      throw std::runtime_error("no backgrounds found");
  } catch (const std::exception &e) {
    throw std::runtime_error("Flag resource " + path.string() + ": " +
                             e.what());
  }
  colourGroups = std::move(groups);
  flagTemplates = std::move(backgrounds);
  symbolTemplates = std::move(symbols);
  resourcesLoaded = true;
}
} // namespace Arda::Gfx
