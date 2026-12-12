#include "lota/studio.hpp"
#include "project3d.hpp"
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
int passed = 0;
void check(bool ok, const std::string &name) {
  if (!ok)
    throw std::runtime_error("FAILED: " + name);
  std::cout << "OK " << name << "\n";
  ++passed;
}
} // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    std::cerr << "usage: evengine-studio3d-model-tests <Sector-Keep.eve> <temp-dir>\n";
    return 1;
  }
  std::string sample = argv[1];
  std::string outDir = argv[2];

  // 1. Blank project creation, premade 3D assets, save, and StudioGame validation.
  lota::studio3d::Project3D blank;
  blank.createBlank();
  check(blank.current() != nullptr && blank.current()->isSector3D,
        "blank 3D project has a sector map");
  check(blank.tileSources.size() == 24 && blank.spriteIds.size() == 16,
        "blank 3D project includes all 24 premade tiles and 16 premade billboard sprites");
  std::string blankPath = outDir + "/blank-3d.eve";
  std::string err;
  check(blank.save(blankPath, err), "blank 3D project saves cleanly: " + err);
  {
    lota::StudioGame runtimeCheck(blankPath);
    check(runtimeCheck.sectorMaps.count("room") == 1, "runtime loads saved blank 3D project");
  }

  // 2. Load Sector-Keep.eve, add an adjacent room, and verify automatic portal linking.
  lota::studio3d::Project3D proj;
  check(proj.load(sample, err), "Project3D loads Sector-Keep.eve: " + err);
  check(proj.scenes.size() == 3, "Project3D loaded all 3 scenes");
  proj.activeScene = 1; // Gallery: 160x160 room with wall (160,0)->(160,160)
  size_t wallsBefore = proj.current()->sectorMap.walls.size();
  int newSec = proj.addSectorPolygon({{160, 0}, {240, 0}, {240, 160}, {160, 160}}, 8, 64, 0, 2);
  check(newSec == 1, "addSectorPolygon creates adjacent sector 1");
  bool hasPortal = false;
  for (const auto &w : proj.current()->sectorMap.walls) {
    if (w.front == 0 && w.back == 1)
      hasPortal = true;
  }
  check(hasPortal, "shared edge automatically turned into a two-sided portal");
  check(proj.current()->sectorMap.walls.size() == wallsBefore + 3,
        "only 3 new outer walls added (shared wall reused)");
  check(proj.current()->sectorMap.sectorAt(200, 80) == 1, "new sector triangulated and queryable");

  // 3. Split a wall and move the new vertex.
  int vSplit = proj.splitWall(0, {80, 0});
  check(vSplit >= 0, "splitWall inserts a new vertex");
  check(proj.moveVertex(vSplit, {80, -16}), "moveVertex repositions vertex and recompiles");

  // 4. Undo and Redo restore sector/wall counts cleanly.
  check(proj.canUndo(), "undo stack populated");
  check(proj.undo(), "undo reverts splitWall");
  check(proj.undo(), "undo reverts addSectorPolygon");
  check(proj.current()->sectorMap.sectors.size() == 1, "undo restored original single sector");
  check(proj.redo(), "redo restores adjacent sector");
  check(proj.current()->sectorMap.sectors.size() == 2, "redo restored 2 sectors");

  // 5. Place a 2D object and render live 3D preview via renderSectorMap3D.
  int objIdx = proj.addObject("npc", "", {200, 80});
  check(objIdx >= 0, "addObject places 2D NPC in new sector");
  std::vector<lota::Color> frame;
  lota::Camera3D cam{{80, 80, 24}, 0.0f, 0.0f, 1.15f};
  proj.renderPreview(cam, frame, true);
  check(frame.size() == size_t(lota::Width) * lota::Height, "live preview produces 400x240 frame");
  std::set<uint32_t> colors;
  for (auto c : frame)
    colors.insert((uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | uint32_t(c.b));
  check(colors.size() > 10, "live preview renders varied 3D pixels");

  // 6. Save edited project and verify StudioGame loads and validates it!
  std::string editedPath = outDir + "/edited-sector-keep.eve";
  check(proj.save(editedPath, err), "edited project saves cleanly: " + err);
  {
    lota::StudioGame editedGame(editedPath);
    check(editedGame.sectorMaps.at("gallery").sectors.size() == 2,
          "runtime loads edited 2-sector gallery");
  }

  // 7. Delete the added sector and verify portal reverts to solid outer wall.
  check(proj.deleteSector(1), "deleteSector removes sector 1");
  check(proj.current()->sectorMap.sectors.size() == 1, "1 sector remains after delete");
  bool anyPortal = false;
  for (const auto &w : proj.current()->sectorMap.walls)
    if (w.back >= 0)
      anyPortal = true;
  check(!anyPortal, "former portal reverted to solid outer wall");

  // 8. Import premade 3D assets into an existing project and verify StudioGame loads it cleanly.
  size_t tilesBeforeImport = proj.tileSources.size();
  size_t spritesBeforeImport = proj.spriteIds.size();
  check(proj.importPremadeAsset("tech-console"), "importPremadeAsset imports single tile");
  check(!proj.importPremadeAsset("tech-console"), "duplicate premade import is ignored");
  check(proj.tileSources.size() == tilesBeforeImport + 1, "tile count incremented by 1");
  int importedProps = proj.importPremadePack("props");
  check(importedProps == 6, "importPremadePack imports all 6 prop billboard sprites");
  check(proj.spriteIds.size() == spritesBeforeImport + 6, "sprite count incremented by 6");
  std::string importedPath = outDir + "/imported-premade-3d.eve";
  check(proj.save(importedPath, err), "project with imported premade assets saves cleanly");
  {
    lota::StudioGame checkImported(importedPath);
    check(checkImported.sectorMaps.count("hall") == 1,
          "runtime loads project with merged premade 3D assets and palette");
  }

  std::cout << passed << " studio3d model checks passed\n";
  return 0;
}
