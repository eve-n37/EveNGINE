#pragma once
#include "lota/core.hpp"
#include "lota/json.hpp"
#include "lota/sector3d.hpp"
#include <map>
#include <string>
#include <vector>

namespace lota::studio3d {

struct Object3D {
  std::string id;
  std::string kind = "sign"; // "sign", "npc", "chest", "door", "collectible", "switch", "decor"
  std::string sprite;
  float x = 0, y = 0;
  std::string text;
  std::string speaker;
  std::vector<std::string> pages;
  // Preserves any additional JSON fields authored in the 2D editor (quests, shops, etc.).
  Json extra;
};

struct Portal3D {
  std::string id;
  float x = 0, y = 0, w = 20, h = 32;
  std::string target;
  float arrivalX = 48, arrivalY = 48;
};

struct Scene3D {
  std::string id;
  std::string title;
  int width = 16, height = 16;
  Vec2 spawn{48, 48};
  bool isSector3D = true;
  SectorMap3D sectorMap;
  std::vector<Object3D> objects;
  std::vector<Portal3D> portals;
  // Raw scene JSON preserved for non-sector3d scenes and extra fields.
  Json raw;
};

// Serializable JSON writer matching lota::Json.
std::string serializeJson(const Json &value, int indent = 0);
std::string colorToHex(Color c);

// Editable 3D project document: loads/saves .eve files, performs Doom-style 2D sector editing
// operations with undo/redo, and builds an in-memory Atlas for live 3D preview via
// renderSectorMap3D.
class Project3D {
public:
  std::string path;
  std::string title = "Untitled 3D Project";
  std::string startScene;
  bool dirty = false;

  Json root; // Full .eve JSON preserved across load/save
  std::vector<Scene3D> scenes;
  int activeScene = 0;

  // Unpacked artwork for live 3D preview and inspector pickers.
  Atlas atlas;
  std::vector<Rect> tileSources;
  std::vector<std::string> tileNames;
  std::map<std::string, Rect> spriteSources;
  std::vector<std::string> spriteIds;

  bool load(const std::string &filePath, std::string &error);
  bool save(const std::string &filePath, std::string &error);
  // Creates a fresh 3D project using a starter template (e.g., Sector-Keep.eve) or built-in
  // default palette/tiles/sprites when no template path is provided.
  void createBlank(const std::string &templatePath = "");

  Scene3D *current();
  const Scene3D *current() const;

  // Undo / Redo snapshots (captures scenes + activeScene).
  void pushUndo();
  bool canUndo() const { return !undoStack.empty(); }
  bool canRedo() const { return !redoStack.empty(); }
  bool undo();
  bool redo();

  // ---- Doom-style 2D Sector Editing operations ----
  // Adds a new closed sector from `points` (in world pixels). Automatically merges vertices
  // within `snapDist` of existing vertices and turns shared opposite edges into two-sided portals!
  // Returns the new sector index, or -1 if fewer than 3 unique points.
  int addSectorPolygon(const std::vector<Vec2> &points, float floor = 0, float ceiling = 56,
                       int floorTile = 0, int wallTile = 1, float snapDist = 4.0f);

  // Splits wall `wallIndex` by inserting a new vertex at `pos`, keeping front/back sectors and
  // textures intact. Returns the new vertex index, or -1 if invalid.
  int splitWall(int wallIndex, Vec2 pos);

  // Moves vertex `vertexIndex` to `pos` and recompiles sector triangles.
  bool moveVertex(int vertexIndex, Vec2 pos);

  // Deletes sector `sectorIndex` and cleans up walls/portals referencing it.
  bool deleteSector(int sectorIndex);

  // Adds a new 3D sector map with a default room and switches to it.
  int addScene3D(const std::string &id, const std::string &sceneTitle);

  // Places a new 2D object in the active 3D scene.
  int addObject(const std::string &kind, const std::string &sprite, Vec2 pos);

  // Premade 3D asset library integration (merges palette colors automatically).
  bool hasPremadeAsset(const std::string &id) const;
  bool importPremadeAsset(const std::string &id);
  int importPremadePack(const std::string &pack = "");

  // Renders the active 3D scene from `camera` into a 400x240 RGBA `frame` using renderSectorMap3D.
  void renderPreview(const Camera3D &camera, std::vector<Color> &frame,
                     bool showPlayer = false) const;

  // Rebuilds `root["scenes"]` from `scenes` before saving.
  void syncToJson();

private:
  struct Snapshot {
    std::vector<Scene3D> scenes;
    int activeScene = 0;
  };
  std::vector<Snapshot> undoStack, redoStack;

  void rebuildAtlas();
  static Json sectorMapToJson(const SectorMap3D &map);
  static SectorMap3D parseSectorMap(const Json &j, int tileCount);
};

} // namespace lota::studio3d
