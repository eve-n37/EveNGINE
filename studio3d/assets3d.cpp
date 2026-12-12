#include "assets3d.hpp"
#include <algorithm>
#include <cstdio>

namespace lota::studio3d {
namespace {

// 32-color palette tuned for retro 3D environments (castle, industrial/tech, outdoors) and 2D
// billboard sprites. Index 0 is always transparent.
enum Pal : uint8_t {
  Clear = 0,
  VoidDark = 1,    // #141920
  SlateDark = 2,   // #26303c
  StoneDark = 3,   // #3f4b57
  StoneMid = 4,    // #63707d
  StoneLight = 5,  // #8f9ca8
  StoneHi = 6,     // #c3cdd4
  Mortar = 7,      // #2e3640
  WoodDark = 8,    // #473022
  WoodMid = 9,     // #6f4c34
  WoodLight = 10,  // #996d4a
  SandDark = 11,   // #94764c
  SandMid = 12,    // #bfa06e
  SandLight = 13,  // #dfca98
  MossDark = 14,   // #2c523b
  MossMid = 15,    // #467850
  MossLight = 16,  // #75a86b
  BrickDark = 17,  // #6e2d29
  BrickMid = 18,   // #9e453b
  Crimson = 19,    // #c44040
  GoldDark = 20,   // #a87b2d
  GoldLight = 21,  // #e8c25a
  WaterDark = 22,  // #1f4e70
  WaterMid = 23,   // #347ca6
  CyanGlow = 24,   // #6ad7e8
  LavaRed = 25,    // #cf4621
  LavaAmber = 26,  // #f59b2a
  PlumDark = 27,   // #4d335c
  PlumLight = 28,  // #845c99
  SkinMid = 29,    // #dfa882
  SkinShadow = 30, // #b57b5b
  White = 31,      // #eff4f2
};

struct Grid {
  int w = 16, h = 16;
  std::vector<uint8_t> px;
  Grid(int width = 16, int height = 16, uint8_t fill = Clear)
      : w(width), h(height), px(size_t(width * height), fill) {}
  void set(int x, int y, uint8_t c) {
    if (x >= 0 && x < w && y >= 0 && y < h)
      px[size_t(y * w + x)] = c;
  }
  void rect(int x0, int y0, int rw, int rh, uint8_t c) {
    for (int y = y0; y < y0 + rh; ++y)
      for (int x = x0; x < x0 + rw; ++x)
        set(x, y, c);
  }
  void hline(int x0, int x1, int y, uint8_t c) {
    for (int x = x0; x <= x1; ++x)
      set(x, y, c);
  }
  void vline(int x, int y0, int y1, uint8_t c) {
    for (int y = y0; y <= y1; ++y)
      set(x, y, c);
  }
};

uint32_t hash2(int x, int y, uint32_t seed) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 1442695041u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

PremadeAsset3D makeAsset(const std::string &id, const std::string &name, const std::string &pack,
                         const std::string &packLabel, bool isTile, const Grid &g) {
  return {id, name, pack, packLabel, isTile, g.w, g.h, g.px};
}

// ---- Castle & Dungeon Tiles (8) ----

Grid tileKeepBrick(bool mossy) {
  Grid g(16, 16, Mortar);
  for (int row = 0; row < 4; ++row) {
    int y0 = row * 4;
    int off = (row % 2) ? 4 : 0;
    for (int b = 0; b < 2; ++b) {
      int x0 = (off + b * 8) % 16;
      for (int dy = 1; dy <= 3; ++dy) {
        for (int dx = 1; dx <= 7; ++dx) {
          int x = (x0 + dx) % 16;
          int y = y0 + dy;
          uint8_t c = StoneMid;
          if (dy == 1)
            c = StoneLight;
          else if (dy == 3)
            c = StoneDark;
          else if ((hash2(x, y, 11) & 7u) == 0)
            c = StoneDark;
          else if ((hash2(x, y, 19) & 7u) == 0)
            c = StoneLight;
          g.set(x, y, c);
        }
      }
    }
  }
  if (mossy) {
    for (int y = 0; y < 16; ++y) {
      for (int x = 0; x < 16; ++x) {
        uint32_t h = hash2(x, y, 73);
        if ((y < 5 && (h % 3 == 0)) || (y < 10 && x >= 3 && x <= 7 && (h % 3 == 0)) ||
            (y >= 8 && x >= 11 && x <= 14 && (h % 4 == 0))) {
          g.set(x, y, (h & 8u) ? MossLight : ((h & 16u) ? MossMid : MossDark));
        }
      }
    }
  }
  return g;
}

Grid tileCobble() {
  Grid g(16, 16, Mortar);
  const int stones[][4] = {
      {1, 1, 5, 4},  {7, 1, 4, 3},  {12, 1, 3, 5}, {1, 6, 4, 4},   {6, 5, 5, 5},
      {12, 7, 3, 4}, {1, 11, 5, 4}, {7, 11, 4, 4}, {12, 12, 3, 3},
  };
  for (const auto &s : stones) {
    g.rect(s[0], s[1], s[2], s[3], StoneMid);
    g.hline(s[0], s[0] + s[2] - 1, s[1], StoneLight);
    g.hline(s[0], s[0] + s[2] - 1, s[1] + s[3] - 1, StoneDark);
    g.set(s[0], s[1], StoneMid);
    g.set(s[0] + s[2] - 1, s[1] + s[3] - 1, Mortar);
  }
  return g;
}

Grid tileSlab() {
  Grid g(16, 16, StoneMid);
  g.hline(0, 15, 0, Mortar);
  g.vline(0, 0, 15, Mortar);
  g.hline(1, 15, 1, StoneLight);
  g.vline(1, 1, 15, StoneLight);
  g.hline(1, 15, 15, StoneDark);
  g.vline(15, 1, 15, StoneDark);
  g.rect(4, 4, 8, 8, StoneDark);
  g.rect(5, 5, 6, 6, StoneMid);
  g.set(5, 5, StoneLight);
  g.set(10, 10, StoneDark);
  return g;
}

Grid tileTimberWall() {
  Grid g(16, 16, SandLight);
  for (int y = 0; y < 16; ++y)
    for (int x = 0; x < 16; ++x)
      if ((hash2(x, y, 29) & 7u) == 0)
        g.set(x, y, SandMid);
  g.rect(0, 0, 16, 2, WoodDark);
  g.rect(0, 14, 16, 2, WoodDark);
  g.rect(0, 0, 2, 16, WoodDark);
  g.rect(14, 0, 2, 16, WoodDark);
  g.hline(1, 14, 1, WoodMid);
  g.vline(1, 1, 14, WoodMid);
  for (int i = 2; i < 14; ++i) {
    g.set(i, i, WoodMid);
    g.set(i, i - 1, WoodDark);
    g.set(15 - i, i, WoodMid);
  }
  return g;
}

Grid tileWoodPlanks() {
  Grid g(16, 16, WoodMid);
  for (int row = 0; row < 4; ++row) {
    int y = row * 4;
    g.hline(0, 15, y, WoodDark);
    g.hline(0, 15, y + 1, WoodLight);
    int seam = (row * 5 + 3) % 16;
    g.vline(seam, y + 1, y + 3, WoodDark);
    g.set((seam + 1) % 16, y + 2, SlateDark);
    g.set((seam + 15) % 16, y + 2, SlateDark);
    for (int x = 0; x < 16; ++x)
      if ((hash2(x, y + 2, 41) & 3u) == 0)
        g.set(x, y + 2, WoodLight);
  }
  return g;
}

Grid tileIronGrate() {
  Grid g(16, 16, VoidDark);
  for (int x = 0; x < 16; x += 4) {
    g.vline(x, 0, 15, StoneDark);
    g.vline(x + 1, 0, 15, StoneLight);
  }
  for (int y = 0; y < 16; y += 8) {
    g.hline(0, 15, y, StoneDark);
    g.hline(0, 15, y + 1, StoneLight);
  }
  return g;
}

Grid tileRoyalCarpet() {
  Grid g(16, 16, Crimson);
  g.hline(0, 15, 0, BrickDark);
  g.hline(0, 15, 15, BrickDark);
  g.hline(0, 15, 2, GoldLight);
  g.hline(0, 15, 13, GoldLight);
  g.hline(0, 15, 3, GoldDark);
  g.hline(0, 15, 12, GoldDark);
  for (int x = 0; x < 16; x += 4) {
    g.set(x + 1, 7, GoldLight);
    g.set(x + 2, 6, GoldDark);
    g.set(x + 2, 8, GoldDark);
    g.set(x + 3, 7, GoldLight);
  }
  return g;
}

// ---- Tech & Industrial Tiles (8) ----

Grid tileTechPanel() {
  Grid g(16, 16, StoneDark);
  g.rect(1, 1, 14, 14, StoneMid);
  g.hline(1, 14, 1, StoneLight);
  g.vline(1, 1, 14, StoneLight);
  g.hline(1, 14, 14, SlateDark);
  g.vline(14, 1, 14, SlateDark);
  g.hline(2, 13, 8, SlateDark);
  g.hline(2, 13, 9, StoneLight);
  // Corner rivets
  for (int y : {3, 6, 11, 13})
    for (int x : {3, 12})
      g.set(x, y, StoneHi);
  return g;
}

Grid tileTechVent() {
  Grid g(16, 16, SlateDark);
  g.rect(1, 1, 14, 14, StoneDark);
  for (int y = 2; y <= 12; y += 3) {
    g.hline(2, 13, y, VoidDark);
    g.hline(2, 13, y + 1, StoneLight);
    g.hline(2, 13, y + 2, StoneMid);
  }
  return g;
}

Grid tileTechHazard() {
  Grid g = tileTechPanel();
  for (int y = 11; y < 15; ++y) {
    for (int x = 0; x < 16; ++x) {
      bool yellow = ((x + y) / 3) % 2 == 0;
      g.set(x, y, yellow ? GoldLight : VoidDark);
    }
  }
  g.hline(0, 15, 10, VoidDark);
  return g;
}

Grid tileTechFloor() {
  Grid g(16, 16, SlateDark);
  g.hline(0, 15, 0, VoidDark);
  g.vline(0, 0, 15, VoidDark);
  for (int y = 2; y < 16; y += 4) {
    for (int x = 2; x < 16; x += 4) {
      g.set(x, y, StoneMid);
      g.set(x + 1, y, StoneLight);
      g.set(x, y + 1, StoneDark);
    }
  }
  return g;
}

Grid tileTechConsole() {
  Grid g = tileTechPanel();
  g.rect(2, 2, 12, 7, VoidDark);
  g.rect(3, 3, 10, 5, WaterDark);
  g.hline(4, 10, 4, CyanGlow);
  g.hline(4, 8, 6, CyanGlow);
  g.set(11, 6, LavaAmber);
  // Indicator buttons below screen
  g.rect(3, 11, 2, 2, MossLight);
  g.rect(7, 11, 2, 2, LavaAmber);
  g.rect(11, 11, 2, 2, Crimson);
  return g;
}

Grid tileTechPipe() {
  Grid g(16, 16, VoidDark);
  for (int y0 : {1, 9}) {
    g.hline(0, 15, y0, StoneDark);
    g.hline(0, 15, y0 + 1, StoneMid);
    g.hline(0, 15, y0 + 2, StoneHi);
    g.hline(0, 15, y0 + 3, StoneLight);
    g.hline(0, 15, y0 + 4, StoneDark);
    for (int x : {4, 12}) {
      g.vline(x, y0, y0 + 4, SlateDark);
      g.vline(x + 1, y0, y0 + 4, GoldDark);
    }
  }
  return g;
}

Grid tileTechCrateWall() {
  Grid g(16, 16, SlateDark);
  g.rect(1, 1, 14, 14, StoneDark);
  g.rect(2, 2, 12, 12, StoneMid);
  for (int i = 2; i <= 13; ++i) {
    g.set(i, i, StoneDark);
    g.set(i, 15 - i, StoneDark);
  }
  g.hline(1, 14, 1, StoneLight);
  g.vline(1, 1, 14, StoneLight);
  return g;
}

Grid tileTechLight() {
  Grid g(16, 16, SlateDark);
  g.rect(1, 1, 14, 14, StoneMid);
  g.rect(2, 2, 12, 12, CyanGlow);
  g.rect(3, 3, 10, 10, White);
  g.hline(2, 13, 8, StoneLight);
  g.vline(8, 2, 13, StoneLight);
  return g;
}

// ---- Outdoors & Natural Tiles (8) ----

Grid tileGrass() {
  Grid g(16, 16, MossMid);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      uint32_t h = hash2(x, y, 101);
      if ((h & 7u) == 0)
        g.set(x, y, MossLight);
      else if ((h & 7u) == 1)
        g.set(x, y, MossDark);
    }
  }
  return g;
}

Grid tileDirt() {
  Grid g(16, 16, SandDark);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      uint32_t h = hash2(x, y, 211);
      if ((h & 7u) == 0)
        g.set(x, y, SandMid);
      else if ((h & 7u) == 1)
        g.set(x, y, WoodMid);
      else if ((h & 15u) == 2)
        g.set(x, y, SandLight);
    }
  }
  return g;
}

Grid tileSandstone() {
  Grid g(16, 16, WoodMid);
  for (int row = 0; row < 4; ++row) {
    int y0 = row * 4;
    int off = (row % 2) ? 5 : 0;
    for (int b = 0; b < 2; ++b) {
      int x0 = (off + b * 8) % 16;
      for (int dy = 1; dy <= 3; ++dy) {
        for (int dx = 1; dx <= 7; ++dx) {
          int x = (x0 + dx) % 16;
          uint8_t c = dy == 1 ? SandLight : (dy == 3 ? SandDark : SandMid);
          g.set(x, y0 + dy, c);
        }
      }
    }
  }
  return g;
}

Grid tileCliff() {
  Grid g(16, 16, StoneDark);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      int band = (y + int(hash2(x / 2, 0, 55) % 3)) % 6;
      uint8_t c = band == 0 ? SlateDark : (band == 1 ? StoneLight : StoneMid);
      if ((hash2(x, y, 61) & 3u) == 0)
        c = StoneDark;
      g.set(x, y, c);
    }
  }
  return g;
}

Grid tileWater() {
  Grid g(16, 16, WaterDark);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      int wave = (x + (y / 2) * 3) % 8;
      if (y % 4 == 1 && wave >= 1 && wave <= 4)
        g.set(x, y, WaterMid);
      if (y % 4 == 1 && wave == 2)
        g.set(x, y, CyanGlow);
    }
  }
  return g;
}

Grid tileLava() {
  Grid g(16, 16, BrickDark);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      int v = ((x * 3 + y * 5) ^ (x * 2 - y)) & 15;
      if (v < 3)
        g.set(x, y, GoldLight);
      else if (v < 7)
        g.set(x, y, LavaAmber);
      else if (v < 11)
        g.set(x, y, LavaRed);
    }
  }
  return g;
}

Grid tileMarble() {
  Grid g(16, 16, StoneHi);
  g.rect(0, 0, 8, 8, White);
  g.rect(8, 8, 8, 8, White);
  g.rect(8, 0, 8, 8, StoneDark);
  g.rect(0, 8, 8, 8, StoneDark);
  // Subtle marble veins
  for (int i = 1; i < 7; ++i) {
    g.set(i, (i * 2) % 7, StoneLight);
    g.set(8 + i, 8 + ((i * 2) % 7), StoneLight);
    g.set(8 + i, 6 - i, SlateDark);
    g.set(i, 14 - i, SlateDark);
  }
  return g;
}

Grid tileRedBrick() {
  Grid g(16, 16, SandLight);
  for (int row = 0; row < 4; ++row) {
    int y0 = row * 4;
    int off = (row % 2) ? 4 : 0;
    for (int b = 0; b < 2; ++b) {
      int x0 = (off + b * 8) % 16;
      for (int dy = 1; dy <= 3; ++dy) {
        for (int dx = 1; dx <= 7; ++dx) {
          int x = (x0 + dx) % 16;
          uint8_t c =
              dy == 3 ? BrickDark : ((hash2(x, y0 + dy, 88) & 7u) == 0 ? Crimson : BrickMid);
          g.set(x, y0 + dy, c);
        }
      }
    }
  }
  return g;
}

// ---- 2D Billboard Sprites (16) ----

Grid spriteExplorer() {
  Grid g(16, 16, Clear);
  // Hood / hair
  g.rect(5, 1, 6, 2, WoodDark);
  g.rect(4, 2, 8, 2, WoodMid);
  // Face
  g.rect(5, 3, 6, 3, SkinMid);
  g.set(6, 4, VoidDark);
  g.set(9, 4, VoidDark);
  // Tunic & cloak
  g.rect(4, 6, 8, 5, MossMid);
  g.vline(4, 6, 10, MossDark);
  g.vline(11, 6, 10, MossDark);
  g.hline(4, 11, 9, WoodDark);
  g.set(7, 9, GoldLight);
  g.set(8, 9, GoldLight);
  // Arms
  g.rect(3, 6, 1, 4, SkinShadow);
  g.rect(12, 6, 1, 4, SkinShadow);
  // Boots
  g.rect(5, 11, 2, 4, WoodDark);
  g.rect(9, 11, 2, 4, WoodDark);
  g.set(5, 14, VoidDark);
  g.set(10, 14, VoidDark);
  return g;
}

Grid spriteGuard() {
  Grid g(16, 16, Clear);
  // Steel helm + plume
  g.rect(7, 0, 2, 2, Crimson);
  g.rect(5, 2, 6, 3, StoneLight);
  g.hline(5, 10, 2, StoneHi);
  g.rect(6, 4, 4, 2, SkinMid);
  g.set(7, 4, VoidDark);
  g.set(9, 4, VoidDark);
  // Plate armor
  g.rect(4, 6, 8, 5, StoneMid);
  g.rect(5, 6, 6, 4, StoneLight);
  g.hline(4, 11, 9, WoodDark);
  g.set(7, 9, GoldLight);
  // Spear
  g.vline(13, 1, 15, WoodMid);
  g.rect(12, 0, 3, 2, StoneHi);
  // Greaves
  g.rect(5, 11, 2, 4, StoneDark);
  g.rect(9, 11, 2, 4, StoneDark);
  return g;
}

Grid spriteMerchant() {
  Grid g(16, 16, Clear);
  // Plum hood & cloak
  g.rect(5, 1, 6, 3, PlumDark);
  g.rect(4, 3, 8, 3, PlumLight);
  g.rect(6, 3, 4, 3, SkinMid);
  g.set(7, 4, VoidDark);
  g.set(9, 4, VoidDark);
  // Robe
  g.rect(3, 6, 10, 8, PlumDark);
  g.rect(5, 6, 6, 8, PlumLight);
  // Gold satchel
  g.rect(10, 8, 3, 4, GoldDark);
  g.set(11, 9, GoldLight);
  g.rect(5, 14, 2, 1, WoodDark);
  g.rect(9, 14, 2, 1, WoodDark);
  return g;
}

Grid spriteDrone() {
  Grid g(16, 16, Clear);
  // Antenna
  g.vline(8, 1, 3, StoneLight);
  g.set(8, 1, CyanGlow);
  // Floating chassis
  g.rect(4, 4, 8, 7, StoneDark);
  g.rect(5, 5, 6, 5, StoneMid);
  g.hline(5, 10, 4, StoneHi);
  // Glowing visor
  g.rect(5, 6, 6, 2, VoidDark);
  g.hline(6, 9, 6, CyanGlow);
  g.set(7, 7, White);
  // Side thrusters
  g.rect(2, 6, 2, 4, StoneLight);
  g.rect(12, 6, 2, 4, StoneLight);
  g.set(3, 11, LavaAmber);
  g.set(12, 11, LavaAmber);
  return g;
}

Grid spritePillar() {
  Grid g(16, 16, Clear);
  // Capital
  g.rect(2, 0, 12, 2, StoneHi);
  g.rect(3, 2, 10, 1, StoneMid);
  // Fluted shaft
  g.rect(4, 3, 8, 10, StoneMid);
  g.vline(5, 3, 12, StoneHi);
  g.vline(7, 3, 12, StoneDark);
  g.vline(9, 3, 12, StoneHi);
  g.vline(11, 3, 12, StoneDark);
  // Base
  g.rect(3, 13, 10, 1, StoneLight);
  g.rect(2, 14, 12, 2, StoneDark);
  return g;
}

Grid spriteTorch() {
  Grid g(16, 16, Clear);
  // Flame
  g.rect(7, 1, 2, 2, White);
  g.rect(6, 2, 4, 3, GoldLight);
  g.rect(5, 4, 6, 2, LavaAmber);
  g.set(6, 3, White);
  g.set(9, 3, LavaRed);
  // Iron bowl & stand
  g.rect(4, 6, 8, 2, SlateDark);
  g.rect(5, 8, 6, 1, StoneDark);
  g.rect(7, 9, 2, 5, StoneDark);
  g.vline(7, 9, 13, StoneLight);
  g.rect(5, 14, 6, 2, SlateDark);
  return g;
}

Grid spriteBarrel() {
  Grid g(16, 16, Clear);
  g.rect(4, 2, 8, 13, WoodMid);
  g.rect(3, 4, 10, 9, WoodMid);
  g.vline(5, 3, 14, WoodLight);
  g.vline(8, 3, 14, WoodDark);
  g.vline(10, 3, 14, WoodLight);
  g.hline(4, 11, 2, WoodDark);
  g.hline(4, 11, 14, WoodDark);
  // Iron hoops
  g.hline(3, 12, 5, StoneDark);
  g.hline(4, 11, 5, StoneLight);
  g.hline(3, 12, 11, StoneDark);
  g.hline(4, 11, 11, StoneLight);
  return g;
}

Grid spriteCrate() {
  Grid g(16, 16, Clear);
  g.rect(2, 3, 12, 12, WoodDark);
  g.rect(3, 4, 10, 10, WoodMid);
  g.hline(3, 12, 4, WoodLight);
  g.vline(3, 4, 13, WoodLight);
  for (int i = 0; i < 10; ++i) {
    g.set(3 + i, 4 + i, WoodDark);
    g.set(3 + i, 13 - i, WoodLight);
  }
  return g;
}

Grid spritePine() {
  Grid g(16, 16, Clear);
  // Trunk
  g.rect(7, 12, 2, 4, WoodDark);
  g.vline(7, 12, 15, WoodMid);
  // Layered evergreen boughs
  g.rect(7, 1, 2, 2, MossLight);
  g.rect(5, 3, 6, 2, MossMid);
  g.rect(4, 5, 8, 2, MossDark);
  g.rect(5, 5, 4, 1, MossLight);
  g.rect(3, 7, 10, 2, MossMid);
  g.rect(2, 9, 12, 3, MossDark);
  g.hline(4, 9, 9, MossLight);
  g.hline(3, 8, 10, MossMid);
  return g;
}

Grid spriteSign() {
  Grid g(16, 16, Clear);
  g.rect(7, 9, 2, 7, WoodDark);
  g.vline(7, 9, 15, WoodMid);
  g.rect(2, 3, 12, 7, WoodDark);
  g.rect(3, 4, 10, 5, WoodLight);
  g.hline(4, 11, 5, WoodDark);
  g.hline(4, 9, 7, WoodDark);
  return g;
}

Grid spriteChest() {
  Grid g(16, 16, Clear);
  g.rect(2, 5, 12, 10, WoodDark);
  g.rect(3, 6, 10, 8, WoodMid);
  g.hline(3, 12, 6, WoodLight);
  g.hline(2, 13, 9, StoneDark);
  g.rect(7, 8, 2, 3, GoldLight);
  g.set(7, 10, GoldDark);
  g.vline(2, 5, 14, StoneDark);
  g.vline(13, 5, 14, StoneDark);
  return g;
}

Grid spriteDoor() {
  Grid g(16, 16, Clear);
  g.rect(2, 2, 12, 14, StoneDark);
  g.rect(3, 1, 10, 15, StoneMid);
  g.rect(4, 2, 8, 14, WoodDark);
  g.rect(5, 3, 6, 13, WoodMid);
  g.vline(7, 3, 15, WoodDark);
  g.hline(5, 10, 6, StoneDark);
  g.hline(5, 10, 12, StoneDark);
  g.set(9, 9, GoldLight);
  return g;
}

Grid spriteSwitch() {
  Grid g(16, 16, Clear);
  g.rect(4, 11, 8, 4, StoneDark);
  g.rect(5, 12, 6, 2, StoneLight);
  // Angled lever
  for (int i = 0; i < 6; ++i)
    g.set(8 + i / 2, 11 - i, StoneHi);
  g.rect(10, 4, 3, 3, Crimson);
  g.set(10, 4, White);
  return g;
}

Grid spriteKey() {
  Grid g(16, 16, Clear);
  // Bow
  g.rect(3, 5, 5, 6, GoldDark);
  g.rect(4, 6, 3, 4, GoldLight);
  g.rect(5, 7, 1, 2, Clear);
  // Shaft & teeth
  g.hline(8, 13, 7, GoldLight);
  g.hline(8, 13, 8, GoldDark);
  g.rect(11, 9, 1, 2, GoldLight);
  g.rect(13, 9, 1, 3, GoldDark);
  return g;
}

Grid spritePotion() {
  Grid g(16, 16, Clear);
  // Cork & neck
  g.rect(7, 2, 2, 2, WoodLight);
  g.rect(6, 4, 4, 2, StoneHi);
  // Flask body
  g.rect(4, 6, 8, 8, BrickDark);
  g.rect(5, 7, 6, 6, Crimson);
  g.hline(5, 10, 7, LavaAmber);
  g.vline(6, 8, 11, White);
  g.hline(5, 10, 14, SlateDark);
  return g;
}

Grid spriteCrystal() {
  Grid g(16, 16, Clear);
  g.rect(7, 1, 2, 2, White);
  g.rect(6, 3, 4, 3, CyanGlow);
  g.rect(5, 6, 6, 5, WaterMid);
  g.rect(6, 6, 3, 5, CyanGlow);
  g.vline(7, 3, 9, White);
  g.rect(6, 11, 4, 2, WaterDark);
  g.rect(7, 13, 2, 2, WaterDark);
  return g;
}

Color parseHexColor(const std::string &s) {
  auto hv = [](char c) -> int {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : 0;
  };
  if (s.size() == 9) {
    return {uint8_t(hv(s[1]) * 16 + hv(s[2])), uint8_t(hv(s[3]) * 16 + hv(s[4])),
            uint8_t(hv(s[5]) * 16 + hv(s[6])), uint8_t(hv(s[7]) * 16 + hv(s[8]))};
  }
  return {uint8_t(hv(s[1]) * 16 + hv(s[2])), uint8_t(hv(s[3]) * 16 + hv(s[4])),
          uint8_t(hv(s[5]) * 16 + hv(s[6])), 255};
}

} // namespace

const std::vector<std::string> &premadePaletteHex3D() {
  static const std::vector<std::string> pal = {
      "#00000000", "#141920", "#26303c", "#3f4b57", "#63707d", "#8f9ca8", "#c3cdd4", "#2e3640",
      "#473022",   "#6f4c34", "#996d4a", "#94764c", "#bfa06e", "#dfca98", "#2c523b", "#467850",
      "#75a86b",   "#6e2d29", "#9e453b", "#c44040", "#a87b2d", "#e8c25a", "#1f4e70", "#347ca6",
      "#6ad7e8",   "#cf4621", "#f59b2a", "#4d335c", "#845c99", "#dfa882", "#b57b5b", "#eff4f2",
  };
  return pal;
}

const std::vector<Color> &premadePaletteColors3D() {
  static const std::vector<Color> colors = []() {
    std::vector<Color> out;
    for (const auto &hex : premadePaletteHex3D())
      out.push_back(parseHexColor(hex));
    return out;
  }();
  return colors;
}

const std::vector<PremadeAsset3D> &premadeAssets3D() {
  static const std::vector<PremadeAsset3D> assets = {
      // Castle & Dungeon (8)
      makeAsset("keep-brick", "Castle brick", "castle", "Castle & Dungeon", true,
                tileKeepBrick(false)),
      makeAsset("keep-moss-brick", "Mossy brick", "castle", "Castle & Dungeon", true,
                tileKeepBrick(true)),
      makeAsset("keep-cobble", "Cobblestone", "castle", "Castle & Dungeon", true, tileCobble()),
      makeAsset("keep-slab", "Carved slab", "castle", "Castle & Dungeon", true, tileSlab()),
      makeAsset("keep-wood-wall", "Timber wall", "castle", "Castle & Dungeon", true,
                tileTimberWall()),
      makeAsset("keep-planks", "Oak planks", "castle", "Castle & Dungeon", true, tileWoodPlanks()),
      makeAsset("keep-grate", "Iron grate", "castle", "Castle & Dungeon", true, tileIronGrate()),
      makeAsset("keep-carpet", "Royal carpet", "castle", "Castle & Dungeon", true,
                tileRoyalCarpet()),

      // Tech & Industrial (8)
      makeAsset("tech-panel", "Steel bulkhead", "tech", "Tech & Industrial", true, tileTechPanel()),
      makeAsset("tech-vent", "Louver vent", "tech", "Tech & Industrial", true, tileTechVent()),
      makeAsset("tech-stripe", "Hazard wall", "tech", "Tech & Industrial", true, tileTechHazard()),
      makeAsset("tech-floor", "Deck plate", "tech", "Tech & Industrial", true, tileTechFloor()),
      makeAsset("tech-console", "Terminal wall", "tech", "Tech & Industrial", true,
                tileTechConsole()),
      makeAsset("tech-pipe", "Conduit pipes", "tech", "Tech & Industrial", true, tileTechPipe()),
      makeAsset("tech-crate-wall", "Braced metal", "tech", "Tech & Industrial", true,
                tileTechCrateWall()),
      makeAsset("tech-light", "Ceiling light", "tech", "Tech & Industrial", true, tileTechLight()),

      // Outdoors & Natural (8)
      makeAsset("out-grass", "Meadow grass", "outdoors", "Outdoors & Natural", true, tileGrass()),
      makeAsset("out-dirt", "Packed earth", "outdoors", "Outdoors & Natural", true, tileDirt()),
      makeAsset("out-sandstone", "Sandstone", "outdoors", "Outdoors & Natural", true,
                tileSandstone()),
      makeAsset("out-cliff", "Cliff rock", "outdoors", "Outdoors & Natural", true, tileCliff()),
      makeAsset("out-water", "Deep water", "outdoors", "Outdoors & Natural", true, tileWater()),
      makeAsset("out-lava", "Molten magma", "outdoors", "Outdoors & Natural", true, tileLava()),
      makeAsset("out-marble", "Temple marble", "outdoors", "Outdoors & Natural", true,
                tileMarble()),
      makeAsset("out-brick-red", "Red masonry", "outdoors", "Outdoors & Natural", true,
                tileRedBrick()),

      // Characters (4)
      makeAsset("hero-3d", "Explorer", "characters", "Characters", false, spriteExplorer()),
      makeAsset("guard-3d", "Keep watchman", "characters", "Characters", false, spriteGuard()),
      makeAsset("merchant-3d", "Hooded merchant", "characters", "Characters", false,
                spriteMerchant()),
      makeAsset("bot-3d", "Tech drone", "characters", "Characters", false, spriteDrone()),

      // Props & Scenery (6)
      makeAsset("pillar-3d", "Stone column", "props", "Props & Scenery", false, spritePillar()),
      makeAsset("torch-3d", "Brazier torch", "props", "Props & Scenery", false, spriteTorch()),
      makeAsset("barrel-3d", "Oak barrel", "props", "Props & Scenery", false, spriteBarrel()),
      makeAsset("crate-3d", "Supply crate", "props", "Props & Scenery", false, spriteCrate()),
      makeAsset("pine-3d", "Pine tree", "props", "Props & Scenery", false, spritePine()),
      makeAsset("sign-3d", "Wooden sign", "props", "Props & Scenery", false, spriteSign()),

      // Interactive & Pickups (6)
      makeAsset("chest-3d", "Treasure chest", "interactive", "Interactive & Pickups", false,
                spriteChest()),
      makeAsset("door-3d", "Arched door", "interactive", "Interactive & Pickups", false,
                spriteDoor()),
      makeAsset("switch-3d", "Lever switch", "interactive", "Interactive & Pickups", false,
                spriteSwitch()),
      makeAsset("key-3d", "Brass key", "interactive", "Interactive & Pickups", false, spriteKey()),
      makeAsset("potion-3d", "Health flask", "interactive", "Interactive & Pickups", false,
                spritePotion()),
      makeAsset("crystal-3d", "Energy crystal", "interactive", "Interactive & Pickups", false,
                spriteCrystal()),
  };
  return assets;
}

Atlas buildPremadeAtlas3D(std::vector<Rect> &outRects) {
  const auto &assets = premadeAssets3D();
  const auto &pal = premadePaletteColors3D();
  outRects.clear();
  outRects.reserve(assets.size());
  Atlas atlas;
  atlas.width = 256;
  int rows = int((assets.size() + 15) / 16);
  atlas.height = std::max(64, rows * 16);
  atlas.pixels.assign(size_t(atlas.width) * size_t(atlas.height), {0, 0, 0, 0});
  for (size_t i = 0; i < assets.size(); ++i) {
    const auto &a = assets[i];
    int ax = int(i % 16) * 16;
    int ay = int(i / 16) * 16;
    outRects.push_back({float(ax), float(ay), float(a.width), float(a.height)});
    for (int y = 0; y < a.height; ++y) {
      for (int x = 0; x < a.width; ++x) {
        uint8_t idx = a.indices[size_t(y * a.width + x)];
        if (idx < pal.size())
          atlas.pixels[size_t(ay + y) * size_t(atlas.width) + size_t(ax + x)] = pal[idx];
      }
    }
  }
  return atlas;
}

std::string encodePixelsHex(const std::vector<uint8_t> &indices) {
  std::string out;
  out.reserve(indices.size() * 2);
  char buf[4];
  for (uint8_t idx : indices) {
    std::snprintf(buf, sizeof(buf), "%02x", unsigned(idx));
    out += buf;
  }
  return out;
}

} // namespace lota::studio3d
