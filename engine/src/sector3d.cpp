// Clean-room 3D sector environments: polygon triangulation, perspective-correct z-buffered
// software triangle rasterizer, 2D billboard occlusion, free camera modes, and 3D movement.
#include "lota/sector3d.hpp"
#include "lota/studio.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace lota {
namespace {

constexpr float Pi3D = 3.14159265f;
constexpr float NearPlane = 1.5f;
constexpr float PlayerRadius = 6.0f;
constexpr float PlayerHeight = 22.0f;
constexpr float EyeHeight = 16.0f;
constexpr float MaxPitch = 55.0f * Pi3D / 180.0f;

void require3D(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}

float num3D(const Json &j, float lo, float hi, const std::string &what) {
  require3D(j.type == Json::Number && std::isfinite(j.number) && j.number >= lo && j.number <= hi,
            "Invalid " + what);
  return float(j.number);
}

int int3D(const Json &j, int lo, int hi, const std::string &what) {
  require3D(j.type == Json::Number && std::isfinite(j.number) && std::floor(j.number) == j.number &&
                j.number >= lo && j.number <= hi,
            "Invalid " + what);
  return int(j.number);
}

Color hexColor3D(const Json &j, const std::string &what) {
  auto &s = j.string;
  auto hex = [](char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
  };
  require3D(j.type == Json::String && s.size() == 7 && s[0] == '#', "Invalid " + what);
  int v[6];
  for (int i = 0; i < 6; ++i)
    require3D((v[i] = hex(s[size_t(i + 1)])) >= 0, "Invalid " + what);
  return {uint8_t(v[0] * 16 + v[1]), uint8_t(v[2] * 16 + v[3]), uint8_t(v[4] * 16 + v[5]), 255};
}

float cross2D(Vec2 a, Vec2 b, Vec2 c) {
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

float signedArea(const std::vector<Vec2> &verts, const std::vector<int> &loop) {
  float area = 0;
  for (size_t i = 0; i < loop.size(); ++i) {
    Vec2 a = verts[size_t(loop[i])], b = verts[size_t(loop[(i + 1) % loop.size()])];
    area += a.x * b.y - b.x * a.y;
  }
  return area * 0.5f;
}

bool pointInTriangle2D(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
  float c1 = cross2D(a, b, p), c2 = cross2D(b, c, p), c3 = cross2D(c, a, p);
  return (c1 >= -1e-4f && c2 >= -1e-4f && c3 >= -1e-4f) ||
         (c1 <= 1e-4f && c2 <= 1e-4f && c3 <= 1e-4f);
}

bool pointInLoop(const std::vector<Vec2> &verts, const std::vector<int> &loop, float x, float y) {
  bool inside = false;
  for (size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
    Vec2 a = verts[size_t(loop[i])], b = verts[size_t(loop[j])];
    if (((a.y > y) != (b.y > y)) && (x < (b.x - a.x) * (y - a.y) / (b.y - a.y + 1e-12f) + a.x))
      inside = !inside;
  }
  return inside;
}

void earClipLoop(const std::vector<Vec2> &verts, std::vector<int> poly, std::vector<int> &out) {
  if (poly.size() < 3)
    return;
  if (signedArea(verts, poly) < 0)
    std::reverse(poly.begin(), poly.end());
  int guard = int(poly.size()) * int(poly.size()) + 4;
  while (poly.size() > 3 && guard-- > 0) {
    bool clipped = false;
    size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
      int ia = poly[(i + n - 1) % n], ib = poly[i], ic = poly[(i + 1) % n];
      Vec2 a = verts[size_t(ia)], b = verts[size_t(ib)], c = verts[size_t(ic)];
      if (cross2D(a, b, c) <= 1e-4f)
        continue;
      bool containsOther = false;
      for (size_t j = 0; j < n; ++j) {
        int id = poly[j];
        if (id == ia || id == ib || id == ic)
          continue;
        if (pointInTriangle2D(verts[size_t(id)], a, b, c)) {
          containsOther = true;
          break;
        }
      }
      if (containsOther)
        continue;
      out.push_back(ia);
      out.push_back(ib);
      out.push_back(ic);
      poly.erase(poly.begin() + ptrdiff_t(i));
      clipped = true;
      break;
    }
    if (!clipped)
      break;
  }
  if (poly.size() == 3) {
    out.push_back(poly[0]);
    out.push_back(poly[1]);
    out.push_back(poly[2]);
  }
}

struct ClipVert {
  float x = 0, y = 0, z = 0; // camera space: x right, y up, z forward
  float u = 0, v = 0;
};

ClipVert lerpVert(const ClipVert &a, const ClipVert &b, float t) {
  return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
          a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
}

Color shadePixel(Color base, float light, float dist, float fogDist, Color fogColor, float darkness,
                 Color nightColor) {
  float l = std::clamp(light, 0.05f, 1.0f);
  float r = base.r * l, g = base.g * l, b = base.b * l;
  if (darkness > 0.001f) {
    float k = std::clamp(darkness, 0.0f, 0.85f);
    r = r * (1.0f - k) + nightColor.r * k;
    g = g * (1.0f - k) + nightColor.g * k;
    b = b * (1.0f - k) + nightColor.b * k;
  }
  if (fogDist > 0.0f) {
    float f = std::clamp(dist / fogDist, 0.0f, 1.0f);
    f = f * f;
    r = r * (1.0f - f) + fogColor.r * f;
    g = g * (1.0f - f) + fogColor.g * f;
    b = b * (1.0f - f) + fogColor.b * f;
  }
  return {uint8_t(std::clamp(int(r), 0, 255)), uint8_t(std::clamp(int(g), 0, 255)),
          uint8_t(std::clamp(int(b), 0, 255)), 255};
}

Color sampleAtlas(const Atlas &atlas, Rect src, float u, float v) {
  if (atlas.pixels.empty() || src.w <= 0 || src.h <= 0)
    return {180, 180, 180, 255};
  float fu = u - std::floor(u), fv = v - std::floor(v);
  int tx = std::clamp(int(src.x) + int(fu * src.w), 0, atlas.width - 1);
  int ty = std::clamp(int(src.y) + int(fv * src.h), 0, atlas.height - 1);
  return atlas.pixels[size_t(ty) * atlas.width + tx];
}

struct ScreenVert {
  float sx = 0, sy = 0, invZ = 0, uOverZ = 0, vOverZ = 0;
};

struct RasterContext {
  std::vector<Color> *frame = nullptr;
  std::vector<float> *zbuf = nullptr; // stores 1/z (larger = closer)
  const Atlas *atlas = nullptr;
  float focal = 0;
  float fogDist = 320.0f;
  Color fogColor{16, 20, 28, 255};
  float darkness = 0.0f;
  Color nightColor{20, 28, 64, 255};

  Vec3 toCamera(Vec3 world, const Camera3D &cam, float cy, float sy, float cp, float sp) const {
    float dx = world.x - cam.position.x;
    float dy = world.y - cam.position.y;
    float dz = world.z - cam.position.z;
    // Yaw rotates XY plane so camera looks along +Z_cam and +X_cam is right.
    float rx = -dx * sy + dy * cy;
    float fwd = dx * cy + dy * sy;
    // Pitch rotates (fwd, dz): positive pitch looks up (+dz moves down on screen).
    float ry = dz * cp - fwd * sp;
    float rz = fwd * cp + dz * sp;
    return {rx, ry, rz};
  }

  void rasterizeScreenTri(ScreenVert v0, ScreenVert v1, ScreenVert v2, bool textured, Rect src,
                          Color flatColor, float light) const {
    float area = (v1.sx - v0.sx) * (v2.sy - v0.sy) - (v1.sy - v0.sy) * (v2.sx - v0.sx);
    if (std::abs(area) < 1e-3f)
      return;
    int minX = std::max(0, int(std::floor(std::min({v0.sx, v1.sx, v2.sx}))));
    int maxX = std::min(Width - 1, int(std::ceil(std::max({v0.sx, v1.sx, v2.sx}))));
    int minY = std::max(0, int(std::floor(std::min({v0.sy, v1.sy, v2.sy}))));
    int maxY = std::min(Height - 1, int(std::ceil(std::max({v0.sy, v1.sy, v2.sy}))));
    if (minX > maxX || minY > maxY)
      return;
    float invArea = 1.0f / area;
    for (int y = minY; y <= maxY; ++y) {
      float py = y + 0.5f;
      for (int x = minX; x <= maxX; ++x) {
        float px = x + 0.5f;
        float w0 = ((v1.sx - px) * (v2.sy - py) - (v1.sy - py) * (v2.sx - px)) * invArea;
        float w1 = ((v2.sx - px) * (v0.sy - py) - (v2.sy - py) * (v0.sx - px)) * invArea;
        float w2 = 1.0f - w0 - w1;
        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f)
          continue;
        float invZ = w0 * v0.invZ + w1 * v1.invZ + w2 * v2.invZ;
        if (invZ <= 0.0f)
          continue;
        size_t idx = size_t(y) * Width + size_t(x);
        if (invZ <= (*zbuf)[idx])
          continue;
        float z = 1.0f / invZ;
        Color texel = flatColor;
        if (textured) {
          float u = (w0 * v0.uOverZ + w1 * v1.uOverZ + w2 * v2.uOverZ) * z;
          float v = (w0 * v0.vOverZ + w1 * v1.vOverZ + w2 * v2.vOverZ) * z;
          texel = sampleAtlas(*atlas, src, u, v);
          if (texel.a < 128)
            continue;
        }
        (*zbuf)[idx] = invZ;
        (*frame)[idx] = shadePixel(texel, light, z, fogDist, fogColor, darkness, nightColor);
      }
    }
  }

  void drawClippedTri(const ClipVert &a, const ClipVert &b, const ClipVert &c, bool textured,
                      Rect src, Color flatColor, float light) const {
    auto project = [&](const ClipVert &v) -> ScreenVert {
      float invZ = 1.0f / v.z;
      return {Width * 0.5f + v.x * focal * invZ, Height * 0.5f - v.y * focal * invZ, invZ,
              v.u * invZ, v.v * invZ};
    };
    ClipVert in[3] = {a, b, c};
    ClipVert out[4];
    int outCount = 0;
    for (int i = 0; i < 3; ++i) {
      const ClipVert &cur = in[i], &nxt = in[(i + 1) % 3];
      bool curIn = cur.z >= NearPlane, nxtIn = nxt.z >= NearPlane;
      if (curIn)
        out[outCount++] = cur;
      if (curIn != nxtIn) {
        float t = (NearPlane - cur.z) / (nxt.z - cur.z);
        out[outCount++] = lerpVert(cur, nxt, t);
      }
    }
    if (outCount < 3)
      return;
    ScreenVert s0 = project(out[0]), s1 = project(out[1]), s2 = project(out[2]);
    rasterizeScreenTri(s0, s1, s2, textured, src, flatColor, light);
    if (outCount == 4) {
      ScreenVert s3 = project(out[3]);
      rasterizeScreenTri(s0, s2, s3, textured, src, flatColor, light);
    }
  }
};

// Distance squared from point P to segment AB, plus closest point on segment.
Vec2 closestOnSegment(Vec2 p, Vec2 a, Vec2 b) {
  float dx = b.x - a.x, dy = b.y - a.y;
  float len2 = dx * dx + dy * dy;
  if (len2 < 1e-6f)
    return a;
  float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f);
  return {a.x + dx * t, a.y + dy * t};
}

// Ray-segment intersection in 2D: returns t in [0, 1] along segment from->to, or > 1 if no hit.
float raySegmentT(Vec2 p0, Vec2 p1, Vec2 a, Vec2 b) {
  float rdx = p1.x - p0.x, rdy = p1.y - p0.y;
  float sdx = b.x - a.x, sdy = b.y - a.y;
  float denom = rdx * sdy - rdy * sdx;
  if (std::abs(denom) < 1e-6f)
    return 2.0f;
  float t = ((a.x - p0.x) * sdy - (a.y - p0.y) * sdx) / denom;
  float u = ((a.x - p0.x) * rdy - (a.y - p0.y) * rdx) / denom;
  if (t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f)
    return t;
  return 2.0f;
}

} // namespace

void SectorMap3D::compile() {
  for (auto &s : sectors) {
    s.loops.clear();
    s.triangles.clear();
  }
  for (size_t si = 0; si < sectors.size(); ++si) {
    std::vector<std::pair<int, int>> edges;
    for (const auto &w : walls) {
      if (w.front == int(si) && w.back != int(si))
        edges.push_back({w.a, w.b});
      else if (w.back == int(si) && w.front != int(si))
        edges.push_back({w.b, w.a});
    }
    std::vector<bool> used(edges.size(), false);
    for (size_t start = 0; start < edges.size(); ++start) {
      if (used[start])
        continue;
      std::vector<int> loop;
      int first = edges[start].first;
      int cur = edges[start].second;
      used[start] = true;
      loop.push_back(first);
      bool closed = false;
      for (size_t guard = 0; guard <= edges.size(); ++guard) {
        if (cur == first) {
          closed = true;
          break;
        }
        loop.push_back(cur);
        bool found = false;
        for (size_t e = 0; e < edges.size(); ++e) {
          if (!used[e] && edges[e].first == cur) {
            used[e] = true;
            cur = edges[e].second;
            found = true;
            break;
          }
        }
        if (!found)
          break;
      }
      if (closed && loop.size() >= 3) {
        sectors[si].loops.push_back(loop);
        earClipLoop(vertices, loop, sectors[si].triangles);
      }
    }
  }
}

int SectorMap3D::sectorAt(float x, float y) const {
  for (size_t si = 0; si < sectors.size(); ++si) {
    bool inside = false;
    for (const auto &loop : sectors[si].loops)
      if (pointInLoop(vertices, loop, x, y))
        inside = !inside;
    if (inside)
      return int(si);
  }
  return -1;
}

void renderSectorMap3D(const SectorMap3D &map, const Camera3D &camera,
                       const std::vector<Billboard3D> &billboards, const Atlas &atlas,
                       const std::vector<Rect> &tileSources, float darkness, Color nightColor,
                       std::vector<Color> &frame) {
  frame.assign(size_t(Width) * Height, map.skyColor);
  // Subtle sky-to-horizon gradient when skyColor is shown.
  for (int y = 0; y < Height; ++y) {
    float horizon = float(y) / float(Height);
    float k = horizon * 0.25f;
    Color row{uint8_t(map.skyColor.r * (1.0f - k) + map.fogColor.r * k),
              uint8_t(map.skyColor.g * (1.0f - k) + map.fogColor.g * k),
              uint8_t(map.skyColor.b * (1.0f - k) + map.fogColor.b * k), 255};
    if (darkness > 0.001f)
      row = shadePixel(row, 1.0f, 0.0f, 0.0f, map.fogColor, darkness, nightColor);
    std::fill_n(frame.begin() + ptrdiff_t(y * Width), Width, row);
  }
  std::vector<float> zbuf(size_t(Width) * Height, 0.0f);
  RasterContext ctx;
  ctx.frame = &frame;
  ctx.zbuf = &zbuf;
  ctx.atlas = &atlas;
  ctx.focal = (Width * 0.5f) / std::tan(camera.fov * 0.5f);
  ctx.fogDist = map.fogDistance;
  ctx.fogColor = map.fogColor;
  ctx.darkness = darkness;
  ctx.nightColor = nightColor;

  float cy = std::cos(camera.yaw), sy = std::sin(camera.yaw);
  float cp = std::cos(camera.pitch), sp = std::sin(camera.pitch);
  auto camSpace = [&](Vec3 w, float u, float v) -> ClipVert {
    Vec3 c = ctx.toCamera(w, camera, cy, sy, cp, sp);
    return {c.x, c.y, c.z, u, v};
  };
  auto tileRect = [&](int index, bool &textured) -> Rect {
    if (index >= 0 && size_t(index) < tileSources.size()) {
      textured = true;
      return tileSources[size_t(index)];
    }
    textured = false;
    return {};
  };

  // 1. Sector floors and ceilings.
  for (const auto &s : map.sectors) {
    bool floorTex = false, ceilTex = false;
    Rect floorSrc = tileRect(s.floorTile, floorTex);
    Rect ceilSrc = tileRect(s.ceilingTile, ceilTex);
    for (size_t i = 0; i + 2 < s.triangles.size(); i += 3) {
      Vec2 p0 = map.vertices[size_t(s.triangles[i])];
      Vec2 p1 = map.vertices[size_t(s.triangles[i + 1])];
      Vec2 p2 = map.vertices[size_t(s.triangles[i + 2])];
      ctx.drawClippedTri(camSpace({p0.x, p0.y, s.floor}, p0.x / 16.0f, p0.y / 16.0f),
                         camSpace({p1.x, p1.y, s.floor}, p1.x / 16.0f, p1.y / 16.0f),
                         camSpace({p2.x, p2.y, s.floor}, p2.x / 16.0f, p2.y / 16.0f), floorTex,
                         floorSrc, s.floorColor, s.light);
      if (!s.sky) {
        ctx.drawClippedTri(camSpace({p0.x, p0.y, s.ceiling}, p0.x / 16.0f, p0.y / 16.0f),
                           camSpace({p2.x, p2.y, s.ceiling}, p2.x / 16.0f, p2.y / 16.0f),
                           camSpace({p1.x, p1.y, s.ceiling}, p1.x / 16.0f, p1.y / 16.0f), ceilTex,
                           ceilSrc, s.ceilingColor, s.light * 0.9f);
      }
    }
  }

  // 2. Walls (solid middle walls + upper/lower portal steps).
  auto drawQuad = [&](Vec2 a, Vec2 b, float zBot, float zTop, int tileIndex, float light) {
    if (zTop <= zBot + 1e-3f)
      return;
    bool tex = false;
    Rect src = tileRect(tileIndex, tex);
    float len = std::hypot(b.x - a.x, b.y - a.y);
    float u1 = len / 16.0f;
    float v1 = (zTop - zBot) / 16.0f;
    // Slight directional shading by wall angle so corners read clearly even at uniform sector
    // light.
    float nx = (b.y - a.y) / std::max(len, 1e-4f);
    float sideShade = 0.86f + 0.14f * std::abs(nx);
    ClipVert vBL = camSpace({a.x, a.y, zBot}, 0.0f, v1);
    ClipVert vBR = camSpace({b.x, b.y, zBot}, u1, v1);
    ClipVert vTR = camSpace({b.x, b.y, zTop}, u1, 0.0f);
    ClipVert vTL = camSpace({a.x, a.y, zTop}, 0.0f, 0.0f);
    Color fallback{128, 128, 136, 255};
    ctx.drawClippedTri(vBL, vBR, vTR, tex, src, fallback, light * sideShade);
    ctx.drawClippedTri(vBL, vTR, vTL, tex, src, fallback, light * sideShade);
  };

  for (const auto &w : map.walls) {
    Vec2 a = map.vertices[size_t(w.a)], b = map.vertices[size_t(w.b)];
    const auto &f = map.sectors[size_t(w.front)];
    if (w.back < 0) {
      drawQuad(a, b, f.floor, f.ceiling, w.midTile, f.light);
    } else {
      const auto &bk = map.sectors[size_t(w.back)];
      int lower = w.lowerTile >= 0 ? w.lowerTile : w.midTile;
      int upper = w.upperTile >= 0 ? w.upperTile : w.midTile;
      if (bk.floor > f.floor)
        drawQuad(a, b, f.floor, bk.floor, lower, f.light);
      if (f.floor > bk.floor)
        drawQuad(b, a, bk.floor, f.floor, lower, bk.light);
      if (f.ceiling > bk.ceiling && !(f.sky && bk.sky))
        drawQuad(a, b, bk.ceiling, f.ceiling, upper, f.light);
      if (bk.ceiling > f.ceiling && !(f.sky && bk.sky))
        drawQuad(b, a, f.ceiling, bk.ceiling, upper, bk.light);
    }
  }

  // 3. 2D Billboards depth-tested against the z-buffer.
  for (const auto &bb : billboards) {
    Vec3 c = ctx.toCamera({bb.feet.x, bb.feet.y, bb.feet.z}, camera, cy, sy, cp, sp);
    if (c.z <= NearPlane)
      continue;
    float invZ = 1.0f / c.z;
    float cx = Width * 0.5f + c.x * ctx.focal * invZ;
    float bottomY = Height * 0.5f - c.y * ctx.focal * invZ;
    float drawH = bb.height * ctx.focal * invZ;
    float drawW = bb.width * ctx.focal * invZ;
    int left = std::max(0, int(std::floor(cx - drawW * 0.5f)));
    int right = std::min(Width - 1, int(std::ceil(cx + drawW * 0.5f)));
    int top = std::max(0, int(std::floor(bottomY - drawH)));
    int bottom = std::min(Height - 1, int(std::ceil(bottomY)));
    if (left > right || top > bottom || drawW < 0.5f || drawH < 0.5f)
      continue;
    for (int y = top; y <= bottom; ++y) {
      float v = (y - (bottomY - drawH)) / drawH;
      int syTex = std::clamp(int(bb.source.y + v * bb.source.h), 0, atlas.height - 1);
      for (int x = left; x <= right; ++x) {
        size_t idx = size_t(y) * Width + size_t(x);
        if (invZ <= zbuf[idx])
          continue;
        float u = (x - (cx - drawW * 0.5f)) / drawW;
        if (bb.flip)
          u = 1.0f - u;
        int sxTex = std::clamp(int(bb.source.x + u * bb.source.w), 0, atlas.width - 1);
        Color p = atlas.pixels[size_t(syTex) * atlas.width + size_t(sxTex)];
        if (p.a < 128)
          continue;
        Color tinted{uint8_t(p.r * bb.tint.r / 255), uint8_t(p.g * bb.tint.g / 255),
                     uint8_t(p.b * bb.tint.b / 255), 255};
        zbuf[idx] = invZ;
        frame[idx] =
            shadePixel(tinted, bb.light, c.z, map.fogDistance, map.fogColor, darkness, nightColor);
      }
    }
  }
}

// ---- StudioGame integration -----------------------------------------------------------------

SectorMap3D StudioGame::loadSector3D(const Json &m) const {
  require3D(m.has("sector3d") && m["sector3d"].type == Json::Object,
            "sector3d maps require a sector3d block");
  const auto &j = m["sector3d"];
  SectorMap3D map;
  require3D(j.has("vertices") && j["vertices"].type == Json::Array &&
                j["vertices"].array.size() >= 3,
            "sector3d map needs at least 3 vertices");
  for (const auto &v : j["vertices"].array) {
    require3D(v.type == Json::Array && v.array.size() == 2, "Invalid sector3d vertex");
    map.vertices.push_back({num3D(v.array[0], -16384, 16384, "vertex x"),
                            num3D(v.array[1], -16384, 16384, "vertex y")});
  }
  int tileCount = int(tileSources.size());
  require3D(j.has("sectors") && j["sectors"].type == Json::Array && !j["sectors"].array.empty(),
            "sector3d map needs at least one sector");
  for (const auto &sj : j["sectors"].array) {
    require3D(sj.type == Json::Object, "Invalid sector3d sector");
    Sector3D s;
    if (sj.has("id"))
      s.id = sj["id"].text();
    if (sj.has("floor"))
      s.floor = num3D(sj["floor"], -2048, 2048, "sector floor");
    if (sj.has("ceiling"))
      s.ceiling = num3D(sj["ceiling"], -2048, 2048, "sector ceiling");
    require3D(s.ceiling > s.floor + 1.0f, "sector ceiling must be above floor");
    if (sj.has("floorTile"))
      s.floorTile = int3D(sj["floorTile"], -1, tileCount - 1, "sector floorTile");
    if (sj.has("ceilingTile"))
      s.ceilingTile = int3D(sj["ceilingTile"], -1, tileCount - 1, "sector ceilingTile");
    if (sj.has("floorColor"))
      s.floorColor = hexColor3D(sj["floorColor"], "sector floorColor");
    if (sj.has("ceilingColor"))
      s.ceilingColor = hexColor3D(sj["ceilingColor"], "sector ceilingColor");
    if (sj.has("light"))
      s.light = num3D(sj["light"], 0.05f, 1.0f, "sector light");
    if (sj.has("sky"))
      s.sky = sj["sky"].boolean();
    map.sectors.push_back(std::move(s));
  }
  require3D(j.has("walls") && j["walls"].type == Json::Array && j["walls"].array.size() >= 3,
            "sector3d map needs at least 3 walls");
  int vertCount = int(map.vertices.size()), secCount = int(map.sectors.size());
  for (const auto &wj : j["walls"].array) {
    require3D(wj.type == Json::Object, "Invalid sector3d wall");
    Wall3D w;
    w.a = int3D(wj["a"], 0, vertCount - 1, "wall a");
    w.b = int3D(wj["b"], 0, vertCount - 1, "wall b");
    require3D(w.a != w.b, "wall endpoints must differ");
    w.front = int3D(wj["front"], 0, secCount - 1, "wall front sector");
    if (wj.has("back"))
      w.back = int3D(wj["back"], -1, secCount - 1, "wall back sector");
    if (wj.has("midTile"))
      w.midTile = int3D(wj["midTile"], -1, tileCount - 1, "wall midTile");
    if (wj.has("upperTile"))
      w.upperTile = int3D(wj["upperTile"], -1, tileCount - 1, "wall upperTile");
    if (wj.has("lowerTile"))
      w.lowerTile = int3D(wj["lowerTile"], -1, tileCount - 1, "wall lowerTile");
    if (wj.has("solid"))
      w.solid = wj["solid"].boolean();
    map.walls.push_back(w);
  }
  if (j.has("camera")) {
    require3D(j["camera"].type == Json::Object, "Invalid sector3d camera");
    const auto &cj = j["camera"];
    if (cj.has("mode")) {
      map.camera.mode = cj["mode"].text();
      require3D(map.camera.mode == "first_person" || map.camera.mode == "third_person" ||
                    map.camera.mode == "fixed",
                "Unknown sector3d camera mode");
    }
    if (cj.has("distance"))
      map.camera.distance = num3D(cj["distance"], 12, 256, "camera distance");
    if (cj.has("height"))
      map.camera.height = num3D(cj["height"], 4, 256, "camera height");
    if (cj.has("pitch"))
      map.camera.pitch = num3D(cj["pitch"], -75, 75, "camera pitch") * Pi3D / 180.0f;
    else if (map.camera.mode == "third_person")
      map.camera.pitch = -18.0f * Pi3D / 180.0f;
    if (cj.has("position")) {
      require3D(cj["position"].type == Json::Array && cj["position"].array.size() == 3,
                "Invalid fixed camera position");
      map.camera.position = {num3D(cj["position"].array[0], -16384, 16384, "camera x"),
                             num3D(cj["position"].array[1], -16384, 16384, "camera y"),
                             num3D(cj["position"].array[2], -2048, 2048, "camera z")};
    }
    if (cj.has("yaw"))
      map.camera.yaw = num3D(cj["yaw"], -360, 360, "camera yaw") * Pi3D / 180.0f;
    if (cj.has("trackPlayer"))
      map.camera.trackPlayer = cj["trackPlayer"].boolean();
    if (cj.has("mouseLook"))
      map.camera.mouseLook = cj["mouseLook"].boolean();
  }
  if (j.has("skyColor"))
    map.skyColor = hexColor3D(j["skyColor"], "sector3d skyColor");
  if (j.has("fogColor"))
    map.fogColor = hexColor3D(j["fogColor"], "sector3d fogColor");
  if (j.has("fogDistance"))
    map.fogDistance = num3D(j["fogDistance"], 32, 2048, "sector3d fogDistance");
  if (j.has("gravity"))
    map.gravity = num3D(j["gravity"], 100, 4000, "sector3d gravity");
  if (j.has("stepHeight"))
    map.stepHeight = num3D(j["stepHeight"], 0, 32, "sector3d stepHeight");
  map.compile();
  return map;
}

bool StudioGame::wantsMouseLook() const {
  auto it = sectorMaps.find(scene);
  if (it == sectorMaps.end())
    return false;
  if (frontend != "playing" || !dialogueObject.empty() || inventoryOpen || journalOpen ||
      !shopObject.empty() || !cutscene.empty())
    return false;
  const auto &mode = it->second.camera.mode;
  return (mode == "first_person" || mode == "third_person") && it->second.camera.mouseLook;
}

void StudioGame::enterSector3D() {
  auto it = sectorMaps.find(scene);
  if (it == sectorMaps.end())
    return;
  int sec = it->second.sectorAt(feet.x, feet.y);
  playerZ = sec >= 0 ? it->second.sectors[size_t(sec)].floor : 0.0f;
  playerVz = 0.0f;
  viewPitch = it->second.camera.mode == "first_person" ? 0.0f : it->second.camera.pitch;
}

void StudioGame::moveSector3D(const Input &input, float dt) {
  auto it = sectorMaps.find(scene);
  if (it == sectorMaps.end())
    return;
  const auto &map = it->second;
  auto &style = styleOf(scene);
  bool fp = map.camera.mode == "first_person";
  bool tp = map.camera.mode == "third_person";
  bool freeCam = fp || tp;

  // Mouse-look or right-stick look rotates yaw and pitch in both first-person and third-person.
  if (freeCam && map.camera.mouseLook) {
    if (input.lookX != 0.0f) {
      viewAngle += input.lookX * 0.0045f;
      progressDirty = true;
    }
    if (input.lookY != 0.0f) {
      viewPitch = std::clamp(viewPitch - input.lookY * 0.0035f, -MaxPitch, MaxPitch);
    }
  }
  float lr = float(input.down(Action::Right)) - float(input.down(Action::Left));
  float ud = float(input.down(Action::Up)) - float(input.down(Action::Down));
  Vec2 wish{};
  if (freeCam) {
    float fwdX = std::cos(viewAngle), fwdY = std::sin(viewAngle);
    if (map.camera.mouseLook) {
      // Mouse-look enabled: A/D strafe perpendicular to the camera yaw.
      float rightX = -fwdY, rightY = fwdX;
      wish = normalized({fwdX * ud + rightX * lr, fwdY * ud + rightY * lr});
    } else {
      // Mouse-look disabled: A/D turn the camera; W/S move forward/back.
      if (lr != 0.0f) {
        viewAngle += lr * style.turn * dt;
        progressDirty = true;
        fwdX = std::cos(viewAngle);
        fwdY = std::sin(viewAngle);
      }
      wish = {fwdX * ud, fwdY * ud};
    }
  } else {
    // Fixed camera: move relative to the fixed camera yaw.
    float camYaw = map.camera.yaw;
    float fwdX = std::cos(camYaw), fwdY = std::sin(camYaw);
    float rightX = -fwdY, rightY = fwdX;
    wish = normalized({fwdX * ud + rightX * lr, fwdY * ud + rightY * lr});
  }

  float top = walkSpeed() * (input.down(Action::Run) ? runMultiplier : 1.0f);
  walkVelocity = approach(walkVelocity, {wish.x * top, wish.y * top}, top, style.acceleration,
                          style.braking, dt);
  Vec2 next{feet.x + walkVelocity.x * dt, feet.y + walkVelocity.y * dt};

  // Cylinder-vs-wall sliding collision.
  for (int pass = 0; pass < 3; ++pass) {
    for (const auto &w : map.walls) {
      bool blocking = w.back < 0 || w.solid;
      if (!blocking) {
        const auto &f = map.sectors[size_t(w.front)];
        const auto &bk = map.sectors[size_t(w.back)];
        float highFloor = std::max(f.floor, bk.floor);
        float lowCeil = std::min(f.ceiling, bk.ceiling);
        if (highFloor > playerZ + map.stepHeight || lowCeil - highFloor < PlayerHeight)
          blocking = true;
      }
      if (!blocking)
        continue;
      Vec2 a = map.vertices[size_t(w.a)], b = map.vertices[size_t(w.b)];
      Vec2 q = closestOnSegment(next, a, b);
      float dx = next.x - q.x, dy = next.y - q.y;
      float d2 = dx * dx + dy * dy;
      if (d2 < PlayerRadius * PlayerRadius && d2 > 1e-8f) {
        float d = std::sqrt(d2);
        float push = PlayerRadius - d;
        next.x += (dx / d) * push;
        next.y += (dy / d) * push;
      }
    }
  }

  // Only commit horizontal move if destination is still inside a valid sector.
  int destSec = map.sectorAt(next.x, next.y);
  if (destSec >= 0) {
    float floorZ = map.sectors[size_t(destSec)].floor;
    if (floorZ <= playerZ + map.stepHeight) {
      if (next.x != feet.x || next.y != feet.y) {
        feet = next;
        progressDirty = true;
      }
      if (playerZ < floorZ) {
        playerZ = floorZ;
        playerVz = 0.0f;
      } else if (playerZ > floorZ) {
        playerVz -= map.gravity * dt;
        playerZ += playerVz * dt;
        if (playerZ <= floorZ) {
          playerZ = floorZ;
          playerVz = 0.0f;
        }
      }
    }
  }
  if (std::hypot(walkVelocity.x, walkVelocity.y) > 0.5f)
    clock += dt;
  int quarter = int(std::lround(viewAngle / (Pi3D / 2.0f))) % 4;
  if (quarter < 0)
    quarter += 4;
  direction = quarter == 0 ? "east" : quarter == 1 ? "south" : quarter == 2 ? "west" : "north";
}

Camera3D StudioGame::sectorCamera3D() const {
  const auto &map = sectorMaps.at(scene);
  Camera3D cam;
  if (cameraOverride) {
    // 3D cutscene camera pan: map cutscene 2D point to a floating camera looking at the player.
    int sec = map.sectorAt(cameraNow.x, cameraNow.y);
    float baseZ = sec >= 0 ? map.sectors[size_t(sec)].floor : playerZ;
    cam.position = {cameraNow.x, cameraNow.y, baseZ + map.camera.height};
    float dx = feet.x - cam.position.x, dy = feet.y - cam.position.y,
          dz = (playerZ + EyeHeight) - cam.position.z;
    cam.yaw = std::atan2(dy, dx);
    cam.pitch = std::clamp(std::atan2(dz, std::max(1.0f, std::hypot(dx, dy))), -MaxPitch, MaxPitch);
    return cam;
  }
  if (map.camera.mode == "first_person") {
    cam.position = {feet.x, feet.y, playerZ + EyeHeight};
    cam.yaw = viewAngle;
    cam.pitch = viewPitch;
  } else if (map.camera.mode == "third_person") {
    Vec2 target{feet.x, feet.y};
    Vec2 desired{feet.x - std::cos(viewAngle) * map.camera.distance,
                 feet.y - std::sin(viewAngle) * map.camera.distance};
    // Pull third-person camera in if a solid wall lies between player and camera.
    float bestT = 1.0f;
    for (const auto &w : map.walls) {
      if (w.back >= 0 && !w.solid)
        continue;
      float t = raySegmentT(target, desired, map.vertices[size_t(w.a)], map.vertices[size_t(w.b)]);
      if (t < bestT)
        bestT = std::max(0.15f, t - 0.08f);
    }
    cam.position = {target.x + (desired.x - target.x) * bestT,
                    target.y + (desired.y - target.y) * bestT, playerZ + map.camera.height};
    cam.yaw = viewAngle;
    cam.pitch = map.camera.mouseLook ? viewPitch : map.camera.pitch;
  } else {
    cam.position = map.camera.position;
    if (map.camera.trackPlayer) {
      float dx = feet.x - cam.position.x, dy = feet.y - cam.position.y,
            dz = (playerZ + EyeHeight) - cam.position.z;
      cam.yaw = std::atan2(dy, dx);
      cam.pitch =
          std::clamp(std::atan2(dz, std::max(1.0f, std::hypot(dx, dy))), -MaxPitch, MaxPitch);
    } else {
      cam.yaw = map.camera.yaw;
      cam.pitch = map.camera.pitch;
    }
  }
  return cam;
}

void StudioGame::drawSector3D(Canvas &canvas) const {
  auto it = sectorMaps.find(scene);
  if (it == sectorMaps.end())
    return;
  const auto &map = it->second;
  Camera3D cam = sectorCamera3D();
  auto s = liveScene(scene);

  std::vector<Billboard3D> billboards;
  auto floorAndLight = [&](float x, float y, float &zOut, float &lightOut) {
    int sec = map.sectorAt(x, y);
    if (sec >= 0) {
      zOut = map.sectors[size_t(sec)].floor;
      lightOut = map.sectors[size_t(sec)].light;
    } else {
      zOut = 0.0f;
      lightOut = 1.0f;
    }
  };

  for (const auto &o : s.objects) {
    std::string key = scene + ":" + o.id;
    if (std::find(removed.begin(), removed.end(), key) != removed.end())
      continue;
    auto spriteName = visibleSprite(o);
    if (!project.sprites.count(spriteName))
      continue;
    Rect src = project.sprites.at(spriteName).source;
    Vec2 pos{o.position.x + src.w * 0.5f, o.position.y + src.h * 0.5f};
    float z = 0.0f, light = 1.0f;
    floorAndLight(pos.x, pos.y, z, light);
    billboards.push_back({{pos.x, pos.y, z}, src, src.w, src.h, false, light});
  }

  // Draw the 2D player billboard when the camera is outside the player (third-person / fixed /
  // cutscene).
  if (map.camera.mode != "first_person" || cameraOverride) {
    Rect pSrc = pose();
    float z = playerZ, light = 1.0f;
    int sec = map.sectorAt(feet.x, feet.y);
    if (sec >= 0)
      light = map.sectors[size_t(sec)].light;
    billboards.push_back({{feet.x, feet.y, z}, pSrc, pSrc.w, pSrc.h, false, light});
  }

  renderSectorMap3D(map, cam, billboards, atlas, tileSources, 0.0f, timeSettings.night,
                    canvas.frame);
}

} // namespace lota
