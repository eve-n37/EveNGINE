#include "lota/studio.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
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

size_t uniqueColors(const std::vector<lota::Color> &frame) {
  std::set<uint32_t> seen;
  for (auto c : frame)
    seen.insert((uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | uint32_t(c.b));
  return seen.size();
}

int countBrightHudGlyphPixels(const std::vector<lota::Color> &pixels) {
  int count = 0;
  for (int y = 12; y <= 20; ++y) {
    for (int x = 12; x <= 180; ++x) {
      auto p = pixels[size_t(y) * lota::Width + size_t(x)];
      if (p.r > 180 && p.g > 180 && p.b > 170)
        ++count;
    }
  }
  return count;
}
} // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    std::cerr << "usage: evengine-sector3d-tests <Sector-Keep.eve> <temp-dir>\n";
    return 1;
  }
  std::string sample = argv[1];
  std::string outDir = argv[2];

  // 1. Load sample and verify sector compilation & point-in-sector.
  lota::StudioGame game(sample);
  check(game.fontLoaded, "Sector-Keep loads sibling font.pam");
  check(game.styleOf("hall").kind == "sector3d", "hall loads as sector3d");
  check(game.sectorMaps.count("hall") == 1, "hall sector map stored");
  const auto &hall = game.sectorMaps.at("hall");
  check(hall.sectors.size() == 3, "hall has 3 sectors");
  for (size_t i = 0; i < hall.sectors.size(); ++i)
    check(!hall.sectors[i].triangles.empty(), "sector " + std::to_string(i) + " triangulated");
  check(hall.sectorAt(48, 64) == 0, "spawn point is in hall sector 0");
  check(hall.sectorAt(128, 64) == 1, "step center is in sector 1");
  check(hall.sectorAt(192, 64) == 2, "courtyard center is in sector 2");
  check(hall.sectorAt(-10, -10) == -1, "outside point returns -1");

  // 2. Render first-person frame & verify 400x240 software framebuffer output.
  game.enterStyle();
  game.viewAngle = 0; // look east down the hall toward the NPC, step, and courtyard
  check(game.wantsMouseLook(), "first-person sector3d wants mouse-look while playing");
  auto canvas = game.draw();
  check(canvas.frame.size() == size_t(lota::Width) * lota::Height,
        "sector3d fills 400x240 Canvas::frame");
  check(uniqueColors(canvas.frame) > 12,
        "first-person 3D render has varied shaded/textured pixels");

  // SoftwareRenderer preserves Canvas::frame and composites HUD draws on top.
  lota::SoftwareRenderer renderer;
  renderer.render(canvas, game.atlas);
  check(uniqueColors(renderer.pixels) > 12, "SoftwareRenderer preserves Canvas::frame");
  check(countBrightHudGlyphPixels(renderer.pixels) > 30,
        "title HUD bar renders bright glyph pixels over 3D framebuffer");

  // Verify loadFont() fallback for projects placed in a folder without font.pam.
  {
    namespace fs = std::filesystem;
    fs::path isoDir = fs::path(outDir) / "isolated-font-check";
    fs::create_directories(isoDir);
    fs::remove(isoDir / "font.pam");
    fs::path isoPath = isoDir / "isolated-sector3d.eve";
    fs::copy_file(sample, isoPath, fs::copy_options::overwrite_existing);
    lota::StudioGame isolated(isoPath.string());
    check(!isolated.fontLoaded,
          "isolated project without sibling font starts with fontLoaded=false");
    fs::path siblingFont = fs::path(sample).parent_path() / "font.pam";
    check(isolated.loadFont(siblingFont.string()) && isolated.fontLoaded,
          "loadFont loads fallback font.pam");
    isolated.enterStyle();
    lota::SoftwareRenderer isoRenderer;
    isoRenderer.render(isolated.draw(), isolated.atlas);
    check(countBrightHudGlyphPixels(isoRenderer.pixels) > 30,
          "fallback-loaded font renders bright title HUD glyph pixels");
  }

  // 3. Mouse-look rotates yaw and clamps pitch.
  float yawBefore = game.viewAngle;
  lota::Input lookIn;
  lookIn.lookX = 120.0f;
  lookIn.lookY = -500.0f;
  game.update(lookIn, lota::Tick);
  check(game.viewAngle > yawBefore, "mouse lookX turns yaw");
  check(game.viewPitch > 0.5f && game.viewPitch <= 1.0f, "mouse lookY tilts and clamps pitch");

  // 4. Facing east and walking climbs the 8px step and 16px courtyard.
  game.feet = {96, 64};
  game.playerZ = 0;
  game.viewAngle = 0; // +X east
  game.viewPitch = 0;
  lota::Input fwd;
  fwd.set(lota::Action::Up, true);
  for (int i = 0; i < 90; ++i) {
    game.update(fwd, lota::Tick);
    fwd.consume();
  }
  check(game.feet.x > 144.0f, "player walked east through portals into courtyard");
  check(std::abs(game.playerZ - 16.0f) < 0.1f, "player climbed stairs to floor height 16");

  // 5. Walking west back off the step drops playerZ under gravity.
  game.viewAngle = 3.14159265f; // -X west
  for (int i = 0; i < 120; ++i) {
    game.update(fwd, lota::Tick);
    fwd.consume();
  }
  check(game.feet.x < 110.0f, "player walked back into lower hall");
  check(std::abs(game.playerZ - 0.0f) < 0.1f, "gravity lowered player back to floor 0");

  // 6. Solid outer wall blocks player from leaving the sector.
  game.feet = {10, 64};
  game.viewAngle = 3.14159265f; // west toward x=0 wall
  for (int i = 0; i < 60; ++i) {
    game.update(fwd, lota::Tick);
    fwd.consume();
  }
  check(game.feet.x >= 5.5f, "solid west wall blocks player");
  check(hall.sectorAt(game.feet.x, game.feet.y) == 0, "player remains inside valid sector");

  // 7. NPC interaction works in first-person 3D and releases mouse-look while talking.
  game.feet = {64, 64};
  game.viewAngle = 0; // facing east toward guide at (80, 56)
  lota::Input useIn;
  useIn.set(lota::Action::Interact, true);
  game.update(useIn, lota::Tick);
  check(!game.dialogueObject.empty(), "interacting with 2D NPC billboard opens dialogue");
  check(!game.wantsMouseLook(), "mouse-look releases while dialogue is open");
  // Close dialogue (fresh Input so Interact triggers a rising edge).
  lota::Input closeIn;
  closeIn.set(lota::Action::Interact, true);
  game.update(closeIn, lota::Tick);
  check(game.dialogueObject.empty(), "confirming closes dialogue");

  // 8. Mouse-look strafe vs keyboard turn in first-person.
  {
    game.feet = {64, 64};
    game.viewAngle = 0; // facing east (+X), so Right strafes south (+Y)
    game.walkVelocity = {};
    float yaw0 = game.viewAngle, y0 = game.feet.y;
    lota::Input strafeRight;
    strafeRight.set(lota::Action::Right, true);
    for (int i = 0; i < 15; ++i) {
      game.update(strafeRight, lota::Tick);
      strafeRight.consume();
    }
    check(std::abs(game.viewAngle - yaw0) < 1e-4f,
          "first-person mouse-look enabled: D does not turn camera");
    check(game.feet.y > y0 + 2.0f, "first-person mouse-look enabled: D strafes right");

    // Disable mouse-look: A/D turn camera instead of strafing.
    game.sectorMaps.at("hall").camera.mouseLook = false;
    check(!game.wantsMouseLook(), "first-person mouse-look disabled: wantsMouseLook is false");
    game.feet = {64, 64};
    game.viewAngle = 0;
    game.walkVelocity = {};
    float yaw1 = game.viewAngle, y1 = game.feet.y;
    for (int i = 0; i < 15; ++i) {
      game.update(strafeRight, lota::Tick);
      strafeRight.consume();
    }
    check(game.viewAngle > yaw1 + 0.2f, "first-person mouse-look disabled: D turns camera right");
    check(std::abs(game.feet.y - y1) < 1e-3f,
          "first-person mouse-look disabled: D does not strafe");
    game.sectorMaps.at("hall").camera.mouseLook = true;
  }

  // 9. Third-person camera: mouse-look yaw/pitch + A/D strafe when enabled, A/D turn when disabled.
  game.scene = "gallery";
  game.feet = {80, 80};
  game.enterStyle();
  game.viewAngle = 0;
  check(game.wantsMouseLook(), "third-person room with mouseLook=true locks mouse-look");
  {
    float yawBeforeTp = game.viewAngle;
    float pitchBeforeTp = game.sectorCamera3D().pitch;
    lota::Input tpLook;
    tpLook.lookX = 100.0f;
    tpLook.lookY = -80.0f;
    game.update(tpLook, lota::Tick);
    check(game.viewAngle > yawBeforeTp, "third-person mouse lookX turns camera yaw");
    check(game.sectorCamera3D().pitch > pitchBeforeTp,
          "third-person mouse lookY tilts camera pitch");

    // Strafing with mouse-look enabled in third-person.
    game.feet = {80, 80};
    game.viewAngle = 0;
    game.walkVelocity = {};
    float y0 = game.feet.y;
    lota::Input strafeRight;
    strafeRight.set(lota::Action::Right, true);
    for (int i = 0; i < 15; ++i) {
      game.update(strafeRight, lota::Tick);
      strafeRight.consume();
    }
    check(std::abs(game.viewAngle) < 1e-4f,
          "third-person mouse-look enabled: D does not turn camera");
    check(game.feet.y > y0 + 2.0f, "third-person mouse-look enabled: D strafes right");

    // Turning with mouse-look disabled in third-person.
    game.sectorMaps.at("gallery").camera.mouseLook = false;
    check(!game.wantsMouseLook(), "third-person mouse-look disabled: wantsMouseLook is false");
    game.feet = {80, 80};
    game.viewAngle = 0;
    game.walkVelocity = {};
    float y1 = game.feet.y;
    for (int i = 0; i < 15; ++i) {
      game.update(strafeRight, lota::Tick);
      strafeRight.consume();
    }
    check(game.viewAngle > 0.2f, "third-person mouse-look disabled: D turns camera right");
    check(std::abs(game.feet.y - y1) < 1e-3f,
          "third-person mouse-look disabled: D does not strafe");
    game.sectorMaps.at("gallery").camera.mouseLook = true;
  }
  auto tpCanvas = game.draw();
  check(tpCanvas.frame.size() == size_t(lota::Width) * lota::Height &&
            uniqueColors(tpCanvas.frame) > 10,
        "third-person 3D room renders with player billboard");

  game.scene = "overlook";
  game.feet = {80, 80};
  game.enterStyle();
  check(!game.wantsMouseLook(), "fixed camera room does not lock mouse-look");
  auto fxCanvas = game.draw();
  check(fxCanvas.frame.size() == size_t(lota::Width) * lota::Height &&
            uniqueColors(fxCanvas.frame) > 10,
        "fixed-camera 3D room renders");

  // 9. Validation rejects malformed sector3d maps (ceiling <= floor).
  std::ifstream in(sample);
  std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  auto pos = raw.find("\"ceiling\": 64");
  check(pos != std::string::npos, "located ceiling field in sample");
  std::string bad = raw;
  bad.replace(pos, 13, "\"ceiling\": 0");
  std::string badPath = outDir + "/bad-sector3d.eve";
  {
    std::ofstream out(badPath);
    out << bad;
  }
  bool rejected = false;
  try {
    lota::StudioGame badGame(badPath);
  } catch (const std::exception &) {
    rejected = true;
  }
  check(rejected, "loader rejects sector with ceiling <= floor");

  std::cout << passed << " sector3d runtime checks passed\n";
  return 0;
}
