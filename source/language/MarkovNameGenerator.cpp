#include "language/MarkovNameGenerator.h"
#include "utils/ContainerUtils.h"
#include <utility>

MarkovNameGenerator::MarkovNameGenerator(int order, int seed)
    : order(order), rng(seed) {}

void MarkovNameGenerator::train(const std::vector<std::string> &names) {
  chain.clear();
  starters.clear();
  if (order <= 0)
    return;

  for (const auto &name : names) {
    std::string padded = "^" + name + "$"; // ^ and $ mark start/end
    if (padded.size() > order)
      starters.push_back(padded.substr(1, order));

    for (size_t i = 0; i + order < padded.size(); ++i) {
      std::string key = padded.substr(i, order);
      char nextChar = padded[i + order];
      chain[key].push_back(nextChar);
    }
  }
}

char MarkovNameGenerator::getNextChar(const std::string &key) {
  auto it = chain.find(key);
  if (it == chain.end() || it->second.empty())
    return '$'; // fallback: end of name

  const auto &possibilities = it->second;
  std::uniform_int_distribution<> dist(
      0, Fwg::Utils::Containers::checkedSizeToInt(possibilities.size() - 1));
  return possibilities[dist(rng)];
}

std::string MarkovNameGenerator::generate(int minLength, int maxLength) {
  if (order <= 0 || minLength < 0 || maxLength < minLength ||
      maxLength < order || starters.empty())
    return {};

  std::uniform_int_distribution<> startDist(
      0, Fwg::Utils::Containers::checkedSizeToInt(starters.size() - 1));
  for (int attempt = 0; attempt < 100; ++attempt) {
    std::string key = starters[startDist(rng)];
    std::string result = key;

    while (true) {
      char next = getNextChar(key);
      if (next == '$' || result.size() >= static_cast<size_t>(maxLength))
        break;

      result += next;
      key = result.substr(result.size() - order, order);
    }

    // Strip start marker and validate length.
    std::string clean;
    clean.reserve(result.size());
    for (char c : result) {
      if (c != '^')
        clean += c;
    }
    result = std::move(clean);
    if (result.size() >= static_cast<size_t>(minLength))
      return result;
  }

  return {};
}
