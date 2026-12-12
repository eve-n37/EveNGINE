#include "project3d.hpp"
#include "assets3d.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace lota::studio3d {
namespace {

constexpr float Pi = 3.14159265f;

int hexVal(char c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

Color parseHex(const std::string &s, Color fallback) {
  if (s.size() != 7 && s.size() != 9)
    return fallback;
  if (s[0] != '#')
    return fallback;
  int v[8] = {0, 0, 0, 0, 0, 0, 15, 15};
  int count = int(s.size()) - 1;
  for (int i = 0; i < count; ++i) {
    v[i] = hexVal(s[size_t(i + 1)]);
    if (v[i] < 0)
      return fallback;
  }
  return {uint8_t(v[0] * 16 + v[1]), uint8_t(v[2] * 16 + v[3]), uint8_t(v[4] * 16 + v[5]),
          uint8_t(v[6] * 16 + v[7])};
}

Json jNum(double v) {
  Json j;
  j.type = Json::Number;
  j.number = v;
  return j;
}

Json jBool(bool v) {
  Json j;
  j.type = Json::Bool;
  j.number = v ? 1.0 : 0.0;
  return j;
}

Json jStr(const std::string &v) {
  Json j;
  j.type = Json::String;
  j.string = v;
  return j;
}

Json jArr(std::vector<Json> v = {}) {
  Json j;
  j.type = Json::Array;
  j.array = std::move(v);
  return j;
}

Json jObj(std::map<std::string, Json> v = {}) {
  Json j;
  j.type = Json::Object;
  j.object = std::move(v);
  return j;
}

void writeEscaped(std::ostringstream &out, const std::string &s) {
  out << '"';
  for (unsigned char c : s) {
    switch (c) {
    case '"':
      out << "\\\"";
      break;
    case '\\':
      out << "\\\\";
      break;
    case '\b':
      out << "\\b";
      break;
    case '\f':
      out << "\\f";
      break;
    case '\n':
      out << "\\n";
      break;
    case '\r':
      out << "\\r";
      break;
    case '\t':
      out << "\\t";
      break;
    default:
      if (c < 0x20) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
        out << buf;
      } else {
        out << char(c);
      }
      break;
    }
  }
  out << '"';
}

void writeJson(std::ostringstream &out, const Json &v, int indent, int level) {
  auto nl = [&]() {
    if (indent > 0)
      out << '\n' << std::string(size_t(level * indent), ' ');
  };
  switch (v.type) {
  case Json::Null:
    out << "null";
    break;
  case Json::Bool:
    out << (v.number != 0 ? "true" : "false");
    break;
  case Json::Number:
    if (std::isfinite(v.number) && std::floor(v.number) == v.number && std::abs(v.number) < 1e15) {
      out << static_cast<long long>(v.number);
    } else {
      std::ostringstream num;
      num << std::setprecision(7) << v.number;
      out << num.str();
    }
    break;
  case Json::String:
    writeEscaped(out, v.string);
    break;
  case Json::Array: {
    if (v.array.empty()) {
      out << "[]";
      break;
    }
    bool compact = std::all_of(v.array.begin(), v.array.end(), [](const Json &e) {
      return e.type == Json::Number || e.type == Json::Bool || e.type == Json::Null;
    });
    out << '[';
    for (size_t i = 0; i < v.array.size(); ++i) {
      if (i > 0)
        out << (compact ? ", " : ",");
      if (!compact && indent > 0) {
        out << '\n' << std::string(size_t((level + 1) * indent), ' ');
      }
      writeJson(out, v.array[i], compact ? 0 : indent, level + 1);
    }
    if (!compact)
      nl();
    out << ']';
    break;
  }
  case Json::Object: {
    if (v.object.empty()) {
      out << "{}";
      break;
    }
    out << '{';
    size_t i = 0;
    for (const auto &[k, val] : v.object) {
      if (i++ > 0)
        out << ',';
      if (indent > 0)
        out << '\n' << std::string(size_t((level + 1) * indent), ' ');
      writeEscaped(out, k);
      out << (indent > 0 ? ": " : ":");
      writeJson(out, val, indent, level + 1);
    }
    nl();
    out << '}';
    break;
  }
  }
}

SectorMap3D defaultRoom(int floorTile, int wallTile) {
  SectorMap3D map;
  map.vertices = {{0, 0}, {160, 0}, {160, 160}, {0, 160}};
  Sector3D s;
  s.id = "room1";
  s.floor = 0;
  s.ceiling = 64;
  s.floorTile = floorTile;
  s.ceilingTile = -1;
  s.floorColor = {76, 70, 62, 255};
  s.ceilingColor = {38, 44, 56, 255};
  s.light = 0.92f;
  s.sky = false;
  map.sectors.push_back(s);
  map.walls = {
      {0, 1, 0, -1, wallTile, -1, -1, false},
      {1, 2, 0, -1, wallTile, -1, -1, false},
      {2, 3, 0, -1, wallTile, -1, -1, false},
      {3, 0, 0, -1, wallTile, -1, -1, false},
  };
  map.camera.mode = "first_person";
  map.camera.mouseLook = true;
  map.compile();
  return map;
}

Json makeAssetJson(const std::string &id, const std::string &name, int width, int height,
                   const std::string &pixelsHex) {
  Json a = jObj();
  a.object["id"] = jStr(id);
  a.object["name"] = jStr(name);
  a.object["width"] = jNum(width);
  a.object["height"] = jNum(height);
  a.object["pixels"] = jStr(pixelsHex);
  a.object["collider"] = jObj({{"x", jNum(2)}, {"y", jNum(2)}, {"w", jNum(12)}, {"h", jNum(12)}});
  return a;
}

Json makeMinimalRoot() {
  Json r = jObj();
  r.object["format"] = jStr("lota-studio");
  r.object["version"] = jNum(1);
  r.object["id"] = jStr("studio3d-project");
  r.object["title"] = jStr("Untitled 3D Project");
  r.object["start"] = jStr("room");
  r.object["player"] = jObj({{"speed", jNum(64)}, {"runMultiplier", jNum(1.7)}});

  Json pal = jArr();
  for (const auto &hex : premadePaletteHex3D())
    pal.array.push_back(jStr(hex));
  r.object["palette"] = std::move(pal);

  Json tiles = jArr();
  Json sprites = jArr();
  for (const auto &a : premadeAssets3D()) {
    Json entry = makeAssetJson(a.id, a.name, a.width, a.height, encodePixelsHex(a.indices));
    if (a.isTile)
      tiles.array.push_back(std::move(entry));
    else
      sprites.array.push_back(std::move(entry));
  }
  r.object["tiles"] = std::move(tiles);
  r.object["sprites"] = std::move(sprites);

  auto makeClip = [](const std::string &state, const std::string &dir) {
    return jObj({{"state", jStr(state)},
                 {"direction", jStr(dir)},
                 {"frames", jArr({jObj({{"sprite", jStr("hero-3d")}, {"ms", jNum(200)}})})}});
  };
  r.object["animations"] =
      jArr({makeClip("idle", "south"), makeClip("idle", "north"), makeClip("idle", "east"),
            makeClip("idle", "west"), makeClip("walk", "south"), makeClip("walk", "north"),
            makeClip("walk", "east"), makeClip("walk", "west")});
  r.object["scenes"] = jArr();
  return r;
}

} // namespace

std::string serializeJson(const Json &value, int indent) {
  std::ostringstream out;
  writeJson(out, value, indent, 0);
  out << '\n';
  return out.str();
}

std::string colorToHex(Color c) {
  char buf[10];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
  return buf;
}

SectorMap3D Project3D::parseSectorMap(const Json &j, int tileCount) {
  SectorMap3D map;
  if (j.has("vertices") && j["vertices"].type == Json::Array) {
    for (const auto &v : j["vertices"].array) {
      if (v.type == Json::Array && v.array.size() == 2)
        map.vertices.push_back({v.array[0].real(), v.array[1].real()});
    }
  }
  if (j.has("sectors") && j["sectors"].type == Json::Array) {
    for (const auto &sj : j["sectors"].array) {
      Sector3D s;
      s.id = sj["id"].text();
      if (sj.has("floor"))
        s.floor = sj["floor"].real(0.0f);
      if (sj.has("ceiling"))
        s.ceiling = sj["ceiling"].real(48.0f);
      if (sj.has("floorTile"))
        s.floorTile = std::clamp(sj["floorTile"].integer(-1), -1, tileCount - 1);
      if (sj.has("ceilingTile"))
        s.ceilingTile = std::clamp(sj["ceilingTile"].integer(-1), -1, tileCount - 1);
      if (sj.has("floorColor"))
        s.floorColor = parseHex(sj["floorColor"].text(), s.floorColor);
      if (sj.has("ceilingColor"))
        s.ceilingColor = parseHex(sj["ceilingColor"].text(), s.ceilingColor);
      if (sj.has("light"))
        s.light = std::clamp(sj["light"].real(1.0f), 0.05f, 1.0f);
      if (sj.has("sky"))
        s.sky = sj["sky"].boolean(false);
      map.sectors.push_back(std::move(s));
    }
  }
  if (j.has("walls") && j["walls"].type == Json::Array) {
    for (const auto &wj : j["walls"].array) {
      Wall3D w;
      w.a = wj["a"].integer(0);
      w.b = wj["b"].integer(0);
      w.front = wj["front"].integer(0);
      w.back = wj.has("back") ? wj["back"].integer(-1) : -1;
      w.midTile = wj.has("midTile") ? wj["midTile"].integer(0) : 0;
      w.upperTile = wj.has("upperTile") ? wj["upperTile"].integer(-1) : -1;
      w.lowerTile = wj.has("lowerTile") ? wj["lowerTile"].integer(-1) : -1;
      w.solid = wj.has("solid") ? wj["solid"].boolean(false) : false;
      map.walls.push_back(w);
    }
  }
  if (j.has("camera") && j["camera"].type == Json::Object) {
    const auto &cj = j["camera"];
    if (cj.has("mode"))
      map.camera.mode = cj["mode"].text("first_person");
    if (cj.has("distance"))
      map.camera.distance = cj["distance"].real(48.0f);
    if (cj.has("height"))
      map.camera.height = cj["height"].real(34.0f);
    if (cj.has("pitch"))
      map.camera.pitch = cj["pitch"].real(0.0f) * Pi / 180.0f;
    else if (map.camera.mode == "third_person")
      map.camera.pitch = -18.0f * Pi / 180.0f;
    if (cj.has("position") && cj["position"].type == Json::Array &&
        cj["position"].array.size() == 3) {
      map.camera.position = {cj["position"].array[0].real(), cj["position"].array[1].real(),
                             cj["position"].array[2].real()};
    }
    if (cj.has("yaw"))
      map.camera.yaw = cj["yaw"].real(0.0f) * Pi / 180.0f;
    if (cj.has("trackPlayer"))
      map.camera.trackPlayer = cj["trackPlayer"].boolean(true);
    if (cj.has("mouseLook"))
      map.camera.mouseLook = cj["mouseLook"].boolean(true);
  }
  if (j.has("skyColor"))
    map.skyColor = parseHex(j["skyColor"].text(), map.skyColor);
  if (j.has("fogColor"))
    map.fogColor = parseHex(j["fogColor"].text(), map.fogColor);
  if (j.has("fogDistance"))
    map.fogDistance = j["fogDistance"].real(320.0f);
  if (j.has("gravity"))
    map.gravity = j["gravity"].real(600.0f);
  if (j.has("stepHeight"))
    map.stepHeight = j["stepHeight"].real(12.0f);
  map.compile();
  return map;
}

Json Project3D::sectorMapToJson(const SectorMap3D &map) {
  Json verts = jArr();
  for (const auto &v : map.vertices)
    verts.array.push_back(jArr({jNum(v.x), jNum(v.y)}));
  Json secs = jArr();
  for (const auto &s : map.sectors) {
    Json sj = jObj();
    if (!s.id.empty())
      sj.object["id"] = jStr(s.id);
    sj.object["floor"] = jNum(s.floor);
    sj.object["ceiling"] = jNum(s.ceiling);
    sj.object["floorTile"] = jNum(s.floorTile);
    sj.object["ceilingTile"] = jNum(s.ceilingTile);
    sj.object["floorColor"] = jStr(colorToHex(s.floorColor));
    sj.object["ceilingColor"] = jStr(colorToHex(s.ceilingColor));
    sj.object["light"] = jNum(s.light);
    sj.object["sky"] = jBool(s.sky);
    secs.array.push_back(std::move(sj));
  }
  Json walls = jArr();
  for (const auto &w : map.walls) {
    Json wj = jObj();
    wj.object["a"] = jNum(w.a);
    wj.object["b"] = jNum(w.b);
    wj.object["front"] = jNum(w.front);
    wj.object["back"] = jNum(w.back);
    wj.object["midTile"] = jNum(w.midTile);
    if (w.upperTile >= 0)
      wj.object["upperTile"] = jNum(w.upperTile);
    if (w.lowerTile >= 0)
      wj.object["lowerTile"] = jNum(w.lowerTile);
    if (w.solid)
      wj.object["solid"] = jBool(true);
    walls.array.push_back(std::move(wj));
  }
  Json cam = jObj();
  cam.object["mode"] = jStr(map.camera.mode);
  cam.object["distance"] = jNum(map.camera.distance);
  cam.object["height"] = jNum(map.camera.height);
  cam.object["pitch"] = jNum(map.camera.pitch * 180.0f / Pi);
  cam.object["position"] =
      jArr({jNum(map.camera.position.x), jNum(map.camera.position.y), jNum(map.camera.position.z)});
  cam.object["yaw"] = jNum(map.camera.yaw * 180.0f / Pi);
  cam.object["trackPlayer"] = jBool(map.camera.trackPlayer);
  cam.object["mouseLook"] = jBool(map.camera.mouseLook);

  Json out = jObj();
  out.object["vertices"] = std::move(verts);
  out.object["sectors"] = std::move(secs);
  out.object["walls"] = std::move(walls);
  out.object["camera"] = std::move(cam);
  out.object["skyColor"] = jStr(colorToHex(map.skyColor));
  out.object["fogColor"] = jStr(colorToHex(map.fogColor));
  out.object["fogDistance"] = jNum(map.fogDistance);
  out.object["gravity"] = jNum(map.gravity);
  out.object["stepHeight"] = jNum(map.stepHeight);
  return out;
}

void Project3D::rebuildAtlas() {
  tileSources.clear();
  tileNames.clear();
  spriteSources.clear();
  spriteIds.clear();
  std::vector<Color> palette;
  if (root.has("palette") && root["palette"].type == Json::Array) {
    for (const auto &v : root["palette"].array)
      palette.push_back(parseHex(v.text(), {0, 0, 0, 0}));
  }
  if (palette.empty())
    palette = {{0, 0, 0, 0}, {200, 200, 200, 255}};

  size_t assetCount = (root.has("tiles") ? root["tiles"].array.size() : 0) +
                      (root.has("sprites") ? root["sprites"].array.size() : 0);
  atlas.width = 1024;
  atlas.height = 256;
  while (atlas.height < 192 + int((assetCount + 15) / 16) * 64)
    atlas.height *= 2;
  atlas.pixels.assign(size_t(atlas.width) * atlas.height, {0, 0, 0, 0});

  int slot = 0;
  auto pack = [&](const Json &a) -> Rect {
    int w = std::clamp(a["width"].integer(16), 1, 64);
    int h = std::clamp(a["height"].integer(16), 1, 64);
    std::string px = a["pixels"].text();
    int ax = (slot % 16) * 64, ay = 192 + (slot / 16) * 64;
    ++slot;
    Rect src{float(ax), float(ay), float(w), float(h)};
    if (int(px.size()) == w * h * 2 && ay + h <= atlas.height) {
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          int i = (y * w + x) * 2;
          int hi = hexVal(px[size_t(i)]), lo = hexVal(px[size_t(i + 1)]);
          int idx = (hi >= 0 && lo >= 0) ? hi * 16 + lo : 0;
          if (idx < int(palette.size()))
            atlas.pixels[size_t(ay + y) * atlas.width + size_t(ax + x)] = palette[size_t(idx)];
        }
      }
    }
    return src;
  };

  if (root.has("tiles") && root["tiles"].type == Json::Array) {
    for (const auto &t : root["tiles"].array) {
      tileSources.push_back(pack(t));
      std::string label = t["name"].text();
      if (label.empty())
        label = t["id"].text("Tile");
      tileNames.push_back(label);
    }
  }
  if (root.has("sprites") && root["sprites"].type == Json::Array) {
    for (const auto &s : root["sprites"].array) {
      std::string sid = s["id"].text();
      if (!sid.empty()) {
        spriteSources[sid] = pack(s);
        spriteIds.push_back(sid);
      }
    }
  }
}

bool Project3D::load(const std::string &filePath, std::string &error) {
  try {
    root = Json::load(filePath);
    if (root["format"].text() != "lota-studio")
      throw std::runtime_error("Unsupported project format");
    path = filePath;
    title = root["title"].text("Untitled");
    startScene = root["start"].text();
    rebuildAtlas();
    scenes.clear();
    if (root.has("scenes") && root["scenes"].type == Json::Array) {
      for (const auto &m : root["scenes"].array) {
        Scene3D s;
        s.raw = m;
        s.id = m["id"].text();
        s.title = m["title"].text(s.id);
        s.width = m["width"].integer(16);
        s.height = m["height"].integer(16);
        if (m.has("spawn"))
          s.spawn = {m["spawn"]["x"].real(48), m["spawn"]["y"].real(48)};
        s.isSector3D = m["style"].text() == "sector3d" && m.has("sector3d");
        if (s.isSector3D)
          s.sectorMap = parseSectorMap(m["sector3d"], int(tileSources.size()));
        if (m.has("objects") && m["objects"].type == Json::Array) {
          for (const auto &oj : m["objects"].array) {
            Object3D o;
            o.extra = oj;
            o.id = oj["id"].text();
            o.kind = oj["kind"].text("sign");
            o.sprite = oj["sprite"].text();
            o.x = oj["x"].real();
            o.y = oj["y"].real();
            o.text = oj["text"].text();
            o.speaker = oj["speaker"].text();
            if (oj.has("pages") && oj["pages"].type == Json::Array)
              for (const auto &pj : oj["pages"].array)
                o.pages.push_back(pj.text());
            s.objects.push_back(std::move(o));
          }
        }
        if (m.has("portals") && m["portals"].type == Json::Array) {
          for (const auto &pj : m["portals"].array) {
            Portal3D p;
            p.id = pj["id"].text();
            p.x = pj["x"].real();
            p.y = pj["y"].real();
            p.w = pj["w"].real(20);
            p.h = pj["h"].real(32);
            p.target = pj["target"].text();
            if (pj.has("arrival")) {
              p.arrivalX = pj["arrival"]["x"].real(48);
              p.arrivalY = pj["arrival"]["y"].real(48);
            }
            s.portals.push_back(std::move(p));
          }
        }
        scenes.push_back(std::move(s));
      }
    }
    activeScene = 0;
    for (size_t i = 0; i < scenes.size(); ++i) {
      if (scenes[i].isSector3D) {
        activeScene = int(i);
        break;
      }
    }
    undoStack.clear();
    redoStack.clear();
    dirty = false;
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}

void Project3D::syncToJson() {
  root.object["title"] = jStr(title);
  if (!startScene.empty())
    root.object["start"] = jStr(startScene);
  else if (!scenes.empty())
    root.object["start"] = jStr(scenes[0].id);

  Json arr = jArr();
  for (const auto &s : scenes) {
    Json m = s.raw.type == Json::Object ? s.raw : jObj();
    m.object["id"] = jStr(s.id);
    m.object["title"] = jStr(s.title);
    int w = std::max(1, s.width), h = std::max(1, s.height);
    if (s.isSector3D) {
      // Ensure map bounds cover spawn and objects so StudioGame's bounds check succeeds.
      float maxX = s.spawn.x + 32, maxY = s.spawn.y + 32;
      for (const auto &v : s.sectorMap.vertices) {
        maxX = std::max(maxX, v.x + 16);
        maxY = std::max(maxY, v.y + 16);
      }
      w = std::clamp(int(std::ceil(maxX / 16.0f)), 4, 256);
      h = std::clamp(int(std::ceil(maxY / 16.0f)), 4, 256);
      int n = w * h;
      m.object["width"] = jNum(w);
      m.object["height"] = jNum(h);
      m.object["base"] = jArr(std::vector<Json>(size_t(n), jNum(0)));
      m.object["detail"] = jArr(std::vector<Json>(size_t(n), jNum(-1)));
      m.object["water"] = jArr(std::vector<Json>(size_t(n), jNum(0)));
      m.object["collision"] = jArr(std::vector<Json>(size_t(n), jNum(0)));
      m.object["style"] = jStr("sector3d");
      m.object["sector3d"] = sectorMapToJson(s.sectorMap);
    }
    m.object["spawn"] = jObj({{"x", jNum(s.spawn.x)}, {"y", jNum(s.spawn.y)}});
    Json objs = jArr();
    for (const auto &o : s.objects) {
      Json oj = o.extra.type == Json::Object ? o.extra : jObj();
      oj.object["id"] = jStr(o.id);
      oj.object["kind"] = jStr(o.kind);
      oj.object["sprite"] = jStr(o.sprite);
      oj.object["x"] = jNum(o.x);
      oj.object["y"] = jNum(o.y);
      oj.object["text"] = jStr(o.text);
      if (!o.speaker.empty())
        oj.object["speaker"] = jStr(o.speaker);
      if (!o.pages.empty()) {
        Json pages = jArr();
        for (const auto &line : o.pages)
          pages.array.push_back(jStr(line));
        oj.object["pages"] = std::move(pages);
      }
      objs.array.push_back(std::move(oj));
    }
    m.object["objects"] = std::move(objs);
    Json portals = jArr();
    for (const auto &p : s.portals) {
      portals.array.push_back(
          jObj({{"id", jStr(p.id)},
                {"x", jNum(p.x)},
                {"y", jNum(p.y)},
                {"w", jNum(p.w)},
                {"h", jNum(p.h)},
                {"target", jStr(p.target)},
                {"arrival", jObj({{"x", jNum(p.arrivalX)}, {"y", jNum(p.arrivalY)}})}}));
    }
    m.object["portals"] = std::move(portals);
    arr.array.push_back(std::move(m));
  }
  root.object["scenes"] = std::move(arr);
}

bool Project3D::save(const std::string &filePath, std::string &error) {
  try {
    syncToJson();
    std::ofstream out(filePath, std::ios::binary);
    if (!out)
      throw std::runtime_error("Cannot write " + filePath);
    out << serializeJson(root, 2);
    if (!out)
      throw std::runtime_error("Write failed for " + filePath);
    path = filePath;
    dirty = false;
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}

void Project3D::createBlank(const std::string &templatePath) {
  std::string err;
  if (!templatePath.empty() && load(templatePath, err)) {
    path.clear();
    dirty = false;
    return;
  }
  root = makeMinimalRoot();
  path.clear();
  title = "Untitled 3D Project";
  startScene = "room";
  rebuildAtlas();
  scenes.clear();
  Scene3D s;
  s.id = "room";
  s.title = "Main Room";
  s.width = 16;
  s.height = 16;
  s.spawn = {80, 80};
  s.isSector3D = true;
  s.sectorMap = defaultRoom(tileSources.size() > 2 ? 2 : 0, 0);
  scenes.push_back(std::move(s));
  activeScene = 0;
  undoStack.clear();
  redoStack.clear();
  dirty = false;
}

Scene3D *Project3D::current() {
  if (activeScene < 0 || activeScene >= int(scenes.size()))
    return nullptr;
  return &scenes[size_t(activeScene)];
}

const Scene3D *Project3D::current() const {
  if (activeScene < 0 || activeScene >= int(scenes.size()))
    return nullptr;
  return &scenes[size_t(activeScene)];
}

void Project3D::pushUndo() {
  undoStack.push_back({scenes, activeScene});
  if (undoStack.size() > 64)
    undoStack.erase(undoStack.begin());
  redoStack.clear();
  dirty = true;
}

bool Project3D::undo() {
  if (undoStack.empty())
    return false;
  redoStack.push_back({scenes, activeScene});
  auto snap = std::move(undoStack.back());
  undoStack.pop_back();
  scenes = std::move(snap.scenes);
  activeScene = std::clamp(snap.activeScene, 0, std::max(0, int(scenes.size()) - 1));
  dirty = true;
  return true;
}

bool Project3D::redo() {
  if (redoStack.empty())
    return false;
  undoStack.push_back({scenes, activeScene});
  auto snap = std::move(redoStack.back());
  redoStack.pop_back();
  scenes = std::move(snap.scenes);
  activeScene = std::clamp(snap.activeScene, 0, std::max(0, int(scenes.size()) - 1));
  dirty = true;
  return true;
}

int Project3D::addSectorPolygon(const std::vector<Vec2> &points, float floor, float ceiling,
                                int floorTile, int wallTile, float snapDist) {
  auto *sc = current();
  if (!sc || !sc->isSector3D || points.size() < 3)
    return -1;
  auto &map = sc->sectorMap;

  auto findOrAddVertex = [&](Vec2 p) -> int {
    for (size_t i = 0; i < map.vertices.size(); ++i) {
      if (std::hypot(map.vertices[i].x - p.x, map.vertices[i].y - p.y) <= snapDist)
        return int(i);
    }
    map.vertices.push_back(p);
    return int(map.vertices.size()) - 1;
  };

  pushUndo();
  std::vector<int> ring;
  for (const auto &p : points) {
    int vi = findOrAddVertex(p);
    if (ring.empty() || ring.back() != vi)
      ring.push_back(vi);
  }
  if (ring.size() > 1 && ring.front() == ring.back())
    ring.pop_back();
  if (ring.size() < 3) {
    undo();
    return -1;
  }

  // Ensure consistent winding (clockwise in Y-down screen space) so portals match opposite edges.
  float area2 = 0;
  for (size_t i = 0; i < ring.size(); ++i) {
    Vec2 a = map.vertices[size_t(ring[i])];
    Vec2 b = map.vertices[size_t(ring[(i + 1) % ring.size()])];
    area2 += a.x * b.y - b.x * a.y;
  }
  if (area2 < 0)
    std::reverse(ring.begin(), ring.end());

  int newSec = int(map.sectors.size());
  Sector3D sec;
  sec.id = "sector-" + std::to_string(newSec + 1);
  sec.floor = floor;
  sec.ceiling = std::max(ceiling, floor + 16.0f);
  sec.floorTile = floorTile;
  sec.ceilingTile = -1;
  sec.light = 0.9f;
  map.sectors.push_back(sec);

  for (size_t i = 0; i < ring.size(); ++i) {
    int a = ring[i], b = ring[(i + 1) % ring.size()];
    // If an existing single-sided wall runs in the opposite direction (b -> a), turn it into a
    // two-sided portal connecting that sector to `newSec`!
    bool linked = false;
    for (auto &w : map.walls) {
      if (w.back < 0 && ((w.a == b && w.b == a) || (w.a == a && w.b == b))) {
        w.back = newSec;
        if (w.lowerTile < 0)
          w.lowerTile = wallTile;
        if (w.upperTile < 0)
          w.upperTile = wallTile;
        linked = true;
        break;
      }
    }
    if (!linked)
      map.walls.push_back({a, b, newSec, -1, wallTile, -1, -1, false});
  }
  map.compile();
  return newSec;
}

int Project3D::splitWall(int wallIndex, Vec2 pos) {
  auto *sc = current();
  if (!sc || !sc->isSector3D)
    return -1;
  auto &map = sc->sectorMap;
  if (wallIndex < 0 || wallIndex >= int(map.walls.size()))
    return -1;
  pushUndo();
  int vNew = int(map.vertices.size());
  map.vertices.push_back(pos);
  Wall3D orig = map.walls[size_t(wallIndex)];
  map.walls[size_t(wallIndex)].b = vNew;
  Wall3D second = orig;
  second.a = vNew;
  map.walls.insert(map.walls.begin() + wallIndex + 1, second);
  map.compile();
  return vNew;
}

bool Project3D::moveVertex(int vertexIndex, Vec2 pos) {
  auto *sc = current();
  if (!sc || !sc->isSector3D)
    return false;
  auto &map = sc->sectorMap;
  if (vertexIndex < 0 || vertexIndex >= int(map.vertices.size()))
    return false;
  map.vertices[size_t(vertexIndex)] = pos;
  map.compile();
  dirty = true;
  return true;
}

bool Project3D::deleteSector(int sectorIndex) {
  auto *sc = current();
  if (!sc || !sc->isSector3D)
    return false;
  auto &map = sc->sectorMap;
  if (sectorIndex < 0 || sectorIndex >= int(map.sectors.size()) || map.sectors.size() <= 1)
    return false;
  pushUndo();
  map.sectors.erase(map.sectors.begin() + sectorIndex);
  std::vector<Wall3D> kept;
  for (auto w : map.walls) {
    if (w.front == sectorIndex && w.back < 0)
      continue;
    if (w.front == sectorIndex && w.back >= 0) {
      std::swap(w.a, w.b);
      w.front = w.back;
      w.back = -1;
    } else if (w.back == sectorIndex) {
      w.back = -1;
    }
    if (w.front > sectorIndex)
      --w.front;
    if (w.back > sectorIndex)
      --w.back;
    kept.push_back(w);
  }
  map.walls = std::move(kept);
  map.compile();
  return true;
}

int Project3D::addScene3D(const std::string &id, const std::string &sceneTitle) {
  pushUndo();
  Scene3D s;
  s.id = id;
  s.title = sceneTitle;
  s.width = 16;
  s.height = 16;
  s.spawn = {80, 80};
  s.isSector3D = true;
  s.sectorMap = defaultRoom(0, tileSources.size() > 1 ? 1 : 0);
  scenes.push_back(std::move(s));
  activeScene = int(scenes.size()) - 1;
  return activeScene;
}

int Project3D::addObject(const std::string &kind, const std::string &sprite, Vec2 pos) {
  auto *sc = current();
  if (!sc)
    return -1;
  pushUndo();
  Object3D o;
  o.id = kind + "-" + std::to_string(sc->objects.size() + 1);
  o.kind = kind;
  o.sprite = !sprite.empty() ? sprite : (spriteIds.empty() ? "" : spriteIds[0]);
  o.x = pos.x - 8.0f;
  o.y = pos.y - 8.0f;
  o.text = kind == "sign" ? "A 3D world sign." : "";
  if (kind == "npc") {
    o.speaker = "Traveler";
    o.pages = {"Hello from the 3D sector world!"};
  }
  sc->objects.push_back(std::move(o));
  return int(sc->objects.size()) - 1;
}

bool Project3D::hasPremadeAsset(const std::string &id) const {
  auto contains = [&](const char *key) {
    if (!root.has(key) || root[key].type != Json::Array)
      return false;
    for (const auto &entry : root[key].array) {
      if (entry["id"].text() == id)
        return true;
    }
    return false;
  };
  return contains("tiles") || contains("sprites");
}

bool Project3D::importPremadeAsset(const std::string &id) {
  if (hasPremadeAsset(id))
    return false;
  const PremadeAsset3D *found = nullptr;
  for (const auto &a : premadeAssets3D()) {
    if (a.id == id) {
      found = &a;
      break;
    }
  }
  if (!found)
    return false;

  if (!root.has("palette") || root["palette"].type != Json::Array) {
    root.object["palette"] = jArr({jStr("#00000000")});
  }
  auto &palArr = root.object["palette"].array;
  std::vector<Color> palColors;
  palColors.reserve(palArr.size());
  for (const auto &v : palArr)
    palColors.push_back(parseHex(v.text(), {0, 0, 0, 0}));

  const auto &srcHex = premadePaletteHex3D();
  const auto &srcColors = premadePaletteColors3D();

  auto mapColor = [&](uint8_t srcIdx) -> uint8_t {
    if (srcIdx == 0 || srcIdx >= srcColors.size())
      return 0;
    Color target = srcColors[srcIdx];
    for (size_t i = 1; i < palColors.size(); ++i) {
      if (palColors[i].r == target.r && palColors[i].g == target.g && palColors[i].b == target.b &&
          palColors[i].a == target.a) {
        return uint8_t(i);
      }
    }
    if (palArr.size() < 256) {
      palArr.push_back(jStr(srcHex[srcIdx]));
      palColors.push_back(target);
      return uint8_t(palArr.size() - 1);
    }
    // Palette is full (256 colors): pick nearest opaque RGB entry.
    uint8_t best = 1;
    int bestDist = 1 << 30;
    for (size_t i = 1; i < palColors.size(); ++i) {
      int dr = int(palColors[i].r) - int(target.r);
      int dg = int(palColors[i].g) - int(target.g);
      int db = int(palColors[i].b) - int(target.b);
      int d = dr * dr + dg * dg + db * db;
      if (d < bestDist) {
        bestDist = d;
        best = uint8_t(i);
      }
    }
    return best;
  };

  std::vector<uint8_t> remapped;
  remapped.reserve(found->indices.size());
  for (uint8_t idx : found->indices)
    remapped.push_back(mapColor(idx));

  const char *bucket = found->isTile ? "tiles" : "sprites";
  if (!root.has(bucket) || root[bucket].type != Json::Array)
    root.object[bucket] = jArr();
  root.object[bucket].array.push_back(makeAssetJson(found->id, found->name, found->width,
                                                    found->height, encodePixelsHex(remapped)));
  rebuildAtlas();
  dirty = true;
  return true;
}

int Project3D::importPremadePack(const std::string &pack) {
  int count = 0;
  for (const auto &a : premadeAssets3D()) {
    if (!pack.empty() && a.pack != pack)
      continue;
    if (importPremadeAsset(a.id))
      ++count;
  }
  return count;
}

void Project3D::renderPreview(const Camera3D &camera, std::vector<Color> &frame,
                              bool showPlayer) const {
  const auto *sc = current();
  if (!sc || !sc->isSector3D) {
    frame.assign(size_t(Width) * Height, {20, 24, 30, 255});
    return;
  }
  std::vector<Billboard3D> billboards;
  for (const auto &o : sc->objects) {
    auto it = spriteSources.find(o.sprite);
    if (it == spriteSources.end())
      continue;
    Rect src = it->second;
    float cx = o.x + src.w * 0.5f, cy = o.y + src.h * 0.5f;
    int sec = sc->sectorMap.sectorAt(cx, cy);
    float z = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].floor : 0.0f;
    float light = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].light : 1.0f;
    billboards.push_back({{cx, cy, z}, src, src.w, src.h, false, light});
  }
  if (showPlayer && !spriteIds.empty()) {
    Rect src = spriteSources.at(spriteIds[0]);
    int sec = sc->sectorMap.sectorAt(sc->spawn.x, sc->spawn.y);
    float z = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].floor : 0.0f;
    float light = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].light : 1.0f;
    billboards.push_back({{sc->spawn.x, sc->spawn.y, z}, src, src.w, src.h, false, light});
  }
  renderSectorMap3D(sc->sectorMap, camera, billboards, atlas, tileSources, 0.0f, {20, 28, 64, 255},
                    frame);
}

} // namespace lota::studio3d
