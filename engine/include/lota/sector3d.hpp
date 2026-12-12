#pragma once
#include "lota/core.hpp"
#include <string>
#include <vector>

namespace lota {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

struct Sector3D {
  std::string id;
  float floor = 0, ceiling = 48;
  int floorTile = -1, ceilingTile = -1;
  Color floorColor{78, 70, 62, 255}, ceilingColor{42, 46, 58, 255};
  float light = 1.0f;
  bool sky = false;
  // Precomputed simple polygon loops (indices into SectorMap3D::vertices) and ear-clipped triangles
  // (triples of vertex indices). Computed automatically when the map is compiled.
  std::vector<std::vector<int>> loops;
  std::vector<int> triangles;
};

struct Wall3D {
  int a = 0, b = 0;
  int front = 0, back = -1;
  int midTile = 0, upperTile = -1, lowerTile = -1;
  bool solid = false;
};

struct Camera3DSettings {
  // "first_person", "third_person", or "fixed".
  std::string mode = "first_person";
  float distance = 48.0f;
  float height = 34.0f;
  float pitch = 0.0f; // radians (negative looks down)
  Vec3 position{};    // used by "fixed"
  float yaw = 0.0f;   // radians (used by "fixed")
  bool trackPlayer = true;
  bool mouseLook = true;
};

struct SectorMap3D {
  std::vector<Vec2> vertices;
  std::vector<Sector3D> sectors;
  std::vector<Wall3D> walls;
  Camera3DSettings camera;
  Color skyColor{28, 36, 56, 255};
  Color fogColor{16, 20, 28, 255};
  float fogDistance = 320.0f;
  float gravity = 600.0f;
  float stepHeight = 12.0f;

  // Builds polygon loops and ear-clipped floor/ceiling triangles for every sector.
  void compile();
  // Returns the sector index containing (x, y), or -1 if outside all sectors.
  int sectorAt(float x, float y) const;
};

struct Camera3D {
  Vec3 position{};
  float yaw = 0.0f;   // radians in XY plane (0 = +X east, +Pi/2 = +Y south)
  float pitch = 0.0f; // radians (+looks up, -looks down)
  float fov = 1.15f;  // horizontal FOV in radians (~66 degrees)
};

struct Billboard3D {
  Vec3 feet{};
  Rect source{};
  float width = 16.0f, height = 16.0f;
  bool flip = false;
  float light = 1.0f;
  Color tint{255, 255, 255, 255};
};

// Clean-room perspective-correct z-buffered software 3D rasterizer.
// Renders `map` and `billboards` from `camera` into a 400x240 RGBA `frame` buffer.
// Shared by the runtime and the standalone 3D Studio live preview.
void renderSectorMap3D(const SectorMap3D &map, const Camera3D &camera,
                       const std::vector<Billboard3D> &billboards, const Atlas &atlas,
                       const std::vector<Rect> &tileSources, float darkness, Color nightColor,
                       std::vector<Color> &frame);

} // namespace lota
