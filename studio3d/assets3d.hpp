#pragma once
#include "lota/core.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace lota::studio3d {

struct PremadeAsset3D {
  std::string id;
  std::string name;
  std::string pack;      // "castle", "tech", "outdoors", "characters", "props", "interactive"
  std::string packLabel; // Display label for UI filter & badges
  bool isTile = true;    // true = 3D wall/floor tile texture, false = 2D billboard sprite
  int width = 16;
  int height = 16;
  std::vector<uint8_t> indices; // width * height palette indices into premadePaletteHex3D()
};

// Shared 32-color palette designed for 3D sector architecture and 2D billboard actors/props.
const std::vector<std::string> &premadePaletteHex3D();
const std::vector<Color> &premadePaletteColors3D();

// 40 premade 3D assets: 24 seamless 16x16 wall/floor textures + 16 2D billboard sprites.
const std::vector<PremadeAsset3D> &premadeAssets3D();

// Packs all premade assets into an RGBA Atlas for UI thumbnail rendering.
Atlas buildPremadeAtlas3D(std::vector<Rect> &outRects);

// Encodes palette indices as two lowercase hex digits per pixel (EveNGINE .eve format).
std::string encodePixelsHex(const std::vector<uint8_t> &indices);

} // namespace lota::studio3d
