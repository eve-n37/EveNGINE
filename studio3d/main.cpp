// EveNGINE Studio 3D — native C++ + SDL3 + Dear ImGui Doom-style 2D Sector Editor with live
// software 3D preview powered directly by lota::renderSectorMap3D.
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "lota/core.hpp"
#include "project3d.hpp"
#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr float Pi = 3.14159265f;

enum class Tool { Select, DrawSector, SplitWall, PlaceObject, SetSpawn };
enum class SelectionKind { None, Sector, Wall, Vertex, Object };

struct PendingDialog {
  std::mutex mutex;
  bool openReady = false, saveReady = false;
  std::string path;
};

void SDLCALL onOpenDialog(void *userdata, const char *const *filelist, int) {
  if (!filelist || !filelist[0])
    return;
  auto *d = static_cast<PendingDialog *>(userdata);
  std::lock_guard<std::mutex> lock(d->mutex);
  d->path = filelist[0];
  d->openReady = true;
}

void SDLCALL onSaveDialog(void *userdata, const char *const *filelist, int) {
  if (!filelist || !filelist[0])
    return;
  auto *d = static_cast<PendingDialog *>(userdata);
  std::lock_guard<std::mutex> lock(d->mutex);
  d->path = filelist[0];
  d->saveReady = true;
}

float distPointSegment(lota::Vec2 p, lota::Vec2 a, lota::Vec2 b) {
  float dx = b.x - a.x, dy = b.y - a.y;
  float len2 = dx * dx + dy * dy;
  if (len2 < 1e-6f)
    return std::hypot(p.x - a.x, p.y - a.y);
  float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f);
  return std::hypot(p.x - (a.x + dx * t), p.y - (a.y + dy * t));
}

fs::path findRuntimeBinary() {
  const char *base = SDL_GetBasePath();
  if (!base)
    return {};
  fs::path dir(base);
  std::vector<fs::path> candidates = {
      dir / ".." / "Resources" / "Runtime", // macOS .app bundle
      dir / "resources" / "runtime",        // Linux package
      dir / "lota-studio-runtime",          // CMake build directory
  };
  for (const auto &c : candidates) {
    std::error_code ec;
    if (fs::exists(c, ec))
      return fs::weakly_canonical(c, ec);
  }
  return {};
}

fs::path findSampleProject() {
  const char *base = SDL_GetBasePath();
  if (!base)
    return {};
  fs::path dir(base);
  std::vector<fs::path> candidates = {
      dir / ".." / "Resources" / "Sector-Keep.eve",
      dir / "resources" / "Sector-Keep.eve",
      dir / ".." / "editor" / "examples" / "Sector-Keep.eve",
      fs::current_path() / "editor" / "examples" / "Sector-Keep.eve",
  };
  for (const auto &c : candidates) {
    std::error_code ec;
    if (fs::exists(c, ec))
      return fs::weakly_canonical(c, ec);
  }
  return {};
}

bool launchPlaytest(const fs::path &runtime, const fs::path &projectFile,
                    const std::string &sceneId, std::string &status) {
  if (runtime.empty()) {
    status = "Runtime binary not found next to Studio 3D.";
    return false;
  }
#if !defined(_WIN32)
  pid_t pid = fork();
  if (pid == 0) {
    std::string r = runtime.string();
    std::string p = projectFile.string();
    if (!sceneId.empty())
      execl(r.c_str(), r.c_str(), "--project", p.c_str(), "--scene", sceneId.c_str(),
            static_cast<char *>(nullptr));
    else
      execl(r.c_str(), r.c_str(), "--project", p.c_str(), static_cast<char *>(nullptr));
    _exit(127);
  }
  if (pid < 0) {
    status = "Failed to start playtest process.";
    return false;
  }
  status = "Playtest launched.";
  return true;
#else
  (void)projectFile;
  (void)sceneId;
  status = "Playtest launch is not yet implemented on Windows.";
  return false;
#endif
}

void applyStudioTheme() {
  ImGui::StyleColorsDark();
  ImGuiStyle &s = ImGui::GetStyle();
  s.WindowRounding = 0.0f;
  s.ChildRounding = 3.0f;
  s.FrameRounding = 3.0f;
  s.PopupRounding = 4.0f;
  s.GrabRounding = 3.0f;
  s.TabRounding = 3.0f;
  s.WindowPadding = ImVec2(8, 8);
  s.FramePadding = ImVec2(6, 4);
  s.ItemSpacing = ImVec2(6, 5);
  ImVec4 *c = s.Colors;
  c[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.10f, 0.12f, 1.0f);
  c[ImGuiCol_ChildBg] = ImVec4(0.10f, 0.12f, 0.15f, 1.0f);
  c[ImGuiCol_FrameBg] = ImVec4(0.15f, 0.18f, 0.22f, 1.0f);
  c[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.25f, 0.30f, 1.0f);
  c[ImGuiCol_Button] = ImVec4(0.18f, 0.24f, 0.29f, 1.0f);
  c[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.35f, 0.42f, 1.0f);
  c[ImGuiCol_ButtonActive] = ImVec4(0.20f, 0.48f, 0.56f, 1.0f);
  c[ImGuiCol_Header] = ImVec4(0.18f, 0.32f, 0.38f, 1.0f);
  c[ImGuiCol_HeaderHovered] = ImVec4(0.22f, 0.40f, 0.48f, 1.0f);
  c[ImGuiCol_TitleBgActive] = ImVec4(0.11f, 0.14f, 0.18f, 1.0f);
}

bool colorEditHex(const char *label, lota::Color &col) {
  float rgb[3] = {col.r / 255.0f, col.g / 255.0f, col.b / 255.0f};
  if (ImGui::ColorEdit3(label, rgb)) {
    col.r = uint8_t(std::clamp(int(std::lround(rgb[0] * 255.0f)), 0, 255));
    col.g = uint8_t(std::clamp(int(std::lround(rgb[1] * 255.0f)), 0, 255));
    col.b = uint8_t(std::clamp(int(std::lround(rgb[2] * 255.0f)), 0, 255));
    col.a = 255;
    return true;
  }
  return false;
}

bool tileCombo(const char *label, int &tileIndex, const std::vector<std::string> &names,
               bool allowNone) {
  bool changed = false;
  std::string preview = (tileIndex >= 0 && tileIndex < int(names.size()))
                            ? (std::to_string(tileIndex) + ": " + names[size_t(tileIndex)])
                            : "(None / Flat)";
  if (ImGui::BeginCombo(label, preview.c_str())) {
    if (allowNone) {
      bool sel = tileIndex < 0;
      if (ImGui::Selectable("(None / Flat)", sel)) {
        tileIndex = -1;
        changed = true;
      }
    }
    for (int i = 0; i < int(names.size()); ++i) {
      std::string item = std::to_string(i) + ": " + names[size_t(i)];
      bool sel = tileIndex == i;
      if (ImGui::Selectable(item.c_str(), sel)) {
        tileIndex = i;
        changed = true;
      }
    }
    ImGui::EndCombo();
  }
  return changed;
}

} // namespace

int main(int argc, char **argv) {
  bool smokeMode = false;
  std::string initialProject;
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--version") {
      std::cout << "EveNGINE Studio 3D (development build)\n";
      return 0;
    } else if (arg == "--smoke") {
      smokeMode = true;
    } else if (initialProject.empty() && !arg.empty() && arg[0] != '-') {
      initialProject = arg;
    }
  }

  SDL_SetMainReady();
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
    return 1;
  }

  SDL_Window *window =
      SDL_CreateWindow("EveNGINE Studio 3D (Development Build)", 1360, 860, SDL_WINDOW_RESIZABLE);
  if (!window) {
    std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
    SDL_Quit();
    return 1;
  }
  SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
  if (!renderer) {
    std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << "\n";
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_SetRenderVSync(renderer, 1);

  SDL_Texture *previewTex = SDL_CreateTexture(
      renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, lota::Width, lota::Height);
  if (previewTex)
    SDL_SetTextureScaleMode(previewTex, SDL_SCALEMODE_NEAREST);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr; // keep workspace clean
  applyStudioTheme();
  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);

  lota::studio3d::Project3D proj;
  std::string status = "Ready.";
  if (!initialProject.empty()) {
    std::string err;
    if (proj.load(initialProject, err))
      status = "Opened " + initialProject;
    else {
      status = "Failed to open " + initialProject + ": " + err;
      proj.createBlank();
    }
  } else {
    auto sample = findSampleProject();
    if (!sample.empty()) {
      std::string err;
      if (proj.load(sample.string(), err))
        status = "Loaded sample: " + sample.filename().string();
      else
        proj.createBlank();
    } else {
      proj.createBlank();
    }
  }

  Tool tool = Tool::Select;
  SelectionKind selKind = SelectionKind::Sector;
  int selIndex = 0;
  int gridStep = 16;
  bool snapToGrid = true;

  // 2D Sector canvas view state (world px -> screen px).
  lota::Vec2 pan{120.0f, 80.0f};
  float zoom = 2.0f;
  int draggingVertex = -1;
  int draggingObject = -1;
  std::vector<lota::Vec2> drawPoints;

  // Object placement defaults.
  int placeKindIdx = 0;
  const char *placeKinds[] = {"sign", "npc", "chest", "door", "collectible", "switch", "decor"};
  int placeSpriteIdx = 0;

  // Live 3D preview camera.
  bool freeFly = true;
  lota::Camera3D flyCam{{48.0f, 64.0f, 18.0f}, 0.0f, 0.0f, 1.15f};
  std::vector<lota::Color> previewFrame;
  bool previewDirty = true;

  auto resetFlyCamera = [&]() {
    if (auto *sc = proj.current()) {
      int sec = sc->sectorMap.sectorAt(sc->spawn.x, sc->spawn.y);
      float z = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].floor : 0.0f;
      flyCam.position = {sc->spawn.x, sc->spawn.y, z + 18.0f};
      flyCam.yaw = 0.0f;
      flyCam.pitch = 0.0f;
      previewDirty = true;
    }
  };
  resetFlyCamera();

  PendingDialog dialogState;
  static const SDL_DialogFileFilter eveFilters[] = {{"EveNGINE Project", "eve"}};

  auto triggerOpen = [&]() {
    SDL_ShowOpenFileDialog(onOpenDialog, &dialogState, window, eveFilters, 1, nullptr, false);
  };
  auto triggerSaveAs = [&]() {
    SDL_ShowSaveFileDialog(onSaveDialog, &dialogState, window, eveFilters, 1,
                           proj.path.empty() ? "project.eve" : proj.path.c_str());
  };
  auto triggerSave = [&]() {
    if (proj.path.empty()) {
      triggerSaveAs();
      return;
    }
    std::string err;
    if (proj.save(proj.path, err))
      status = "Saved " + proj.path;
    else
      status = "Save error: " + err;
  };
  auto triggerPlaytest = [&]() {
    fs::path tmp = fs::temp_directory_path() / "evengine-studio3d-playtest.eve";
    std::string err;
    std::string savedPath = proj.path;
    bool wasDirty = proj.dirty;
    if (!proj.save(tmp.string(), err)) {
      status = "Playtest export failed: " + err;
      return;
    }
    proj.path = savedPath;
    proj.dirty = wasDirty;
    std::string sid = proj.current() ? proj.current()->id : "";
    launchPlaytest(findRuntimeBinary(), tmp, sid, status);
  };

  bool running = true;
  int smokeFrames = 0;
  uint64_t lastTicks = SDL_GetTicksNS();

  while (running) {
    uint64_t nowTicks = SDL_GetTicksNS();
    float dt = std::clamp(float((nowTicks - lastTicks) / 1e9), 0.001f, 0.05f);
    lastTicks = nowTicks;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        running = false;
    }

    // Handle completed async native file dialogs.
    {
      std::lock_guard<std::mutex> lock(dialogState.mutex);
      if (dialogState.openReady) {
        dialogState.openReady = false;
        std::string err;
        if (proj.load(dialogState.path, err)) {
          selKind = SelectionKind::Sector;
          selIndex = 0;
          drawPoints.clear();
          resetFlyCamera();
          status = "Opened " + dialogState.path;
        } else {
          status = "Open error: " + err;
        }
      }
      if (dialogState.saveReady) {
        dialogState.saveReady = false;
        std::string outPath = dialogState.path;
        if (outPath.size() < 4 || outPath.substr(outPath.size() - 4) != ".eve")
          outPath += ".eve";
        std::string err;
        if (proj.save(outPath, err))
          status = "Saved " + outPath;
        else
          status = "Save error: " + err;
      }
    }

    // Keyboard shortcuts (Ctrl/Cmd + Z/Y/S/O).
    bool mod = io.KeyCtrl || io.KeySuper;
    if (mod && !io.WantTextInput) {
      if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        if (io.KeyShift ? proj.redo() : proj.undo()) {
          previewDirty = true;
          status = io.KeyShift ? "Redid change." : "Undid change.";
        }
      } else if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        triggerSave();
      } else if (ImGui::IsKeyPressed(ImGuiKey_O, false)) {
        triggerOpen();
      }
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    // ---- Top Menu Bar ----
    if (ImGui::BeginMainMenuBar()) {
      if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New 3D Project")) {
          proj.createBlank();
          selKind = SelectionKind::Sector;
          selIndex = 0;
          drawPoints.clear();
          resetFlyCamera();
          status = "Created blank 3D project.";
        }
        if (ImGui::MenuItem("Open...", "Ctrl+O"))
          triggerOpen();
        if (ImGui::MenuItem("Save", "Ctrl+S"))
          triggerSave();
        if (ImGui::MenuItem("Save As..."))
          triggerSaveAs();
        ImGui::Separator();
        if (ImGui::MenuItem("Quit"))
          running = false;
        ImGui::EndMenu();
      }
      if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, proj.canUndo())) {
          proj.undo();
          previewDirty = true;
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Shift+Z", false, proj.canRedo())) {
          proj.redo();
          previewDirty = true;
        }
        ImGui::EndMenu();
      }
      if (ImGui::BeginMenu("Run")) {
        if (ImGui::MenuItem("Playtest Current Map"))
          triggerPlaytest();
        ImGui::EndMenu();
      }
      ImGui::Separator();
      if (ImGui::SmallButton("Playtest"))
        triggerPlaytest();
      ImGui::SameLine();
      ImGui::TextDisabled("  %s%s  |  %s", proj.title.c_str(), proj.dirty ? " *" : "",
                          status.c_str());
      ImGui::EndMainMenuBar();
    }

    // ---- Main Fullscreen Workspace ----
    int winW = 1360, winH = 860;
    SDL_GetWindowSize(window, &winW, &winH);
    float menuH = ImGui::GetFrameHeight();
    ImGui::SetNextWindowPos(ImVec2(0, menuH));
    ImGui::SetNextWindowSize(ImVec2(float(winW), float(winH) - menuH));
    ImGui::Begin("##Workspace", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus);

    float leftW = 230.0f;
    float rightW = 424.0f;
    float centerW = std::max(300.0f, ImGui::GetContentRegionAvail().x - leftW - rightW - 16.0f);
    float availH = ImGui::GetContentRegionAvail().y;

    auto *sc = proj.current();

    // ==================== LEFT PANEL: Maps, Tools, Outliner ====================
    ImGui::BeginChild("##LeftPanel", ImVec2(leftW, availH), true);
    ImGui::TextUnformatted("MAPS");
    for (int i = 0; i < int(proj.scenes.size()); ++i) {
      std::string label =
          proj.scenes[size_t(i)].title + (proj.scenes[size_t(i)].isSector3D ? " [3D]" : " [2D]");
      if (ImGui::Selectable(label.c_str(), proj.activeScene == i)) {
        proj.activeScene = i;
        selKind = SelectionKind::Sector;
        selIndex = 0;
        drawPoints.clear();
        resetFlyCamera();
      }
    }
    if (ImGui::Button("+ New 3D Map", ImVec2(-1, 0))) {
      int n = int(proj.scenes.size()) + 1;
      proj.addScene3D("map-" + std::to_string(n), "Sector Map " + std::to_string(n));
      selKind = SelectionKind::Sector;
      selIndex = 0;
      resetFlyCamera();
    }

    ImGui::Separator();
    ImGui::TextUnformatted("SECTOR TOOLS");
    auto toolBtn = [&](const char *label, Tool t) {
      bool active = tool == t;
      if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.48f, 0.56f, 1.0f));
      if (ImGui::Button(label, ImVec2(-1, 0))) {
        tool = t;
        drawPoints.clear();
      }
      if (active)
        ImGui::PopStyleColor();
    };
    toolBtn("Select / Drag (V)", Tool::Select);
    toolBtn("Draw Sector (D)", Tool::DrawSector);
    toolBtn("Split Wall (S)", Tool::SplitWall);
    toolBtn("Place 2D Object (O)", Tool::PlaceObject);
    toolBtn("Set Spawn (P)", Tool::SetSpawn);

    ImGui::Checkbox("Snap to grid", &snapToGrid);
    ImGui::SetNextItemWidth(-1);
    const char *gridLabels[] = {"Grid: 8 px", "Grid: 16 px", "Grid: 32 px"};
    int gridIdx = gridStep == 8 ? 0 : gridStep == 32 ? 2 : 1;
    if (ImGui::Combo("##Grid", &gridIdx, gridLabels, 3))
      gridStep = gridIdx == 0 ? 8 : gridIdx == 2 ? 32 : 16;

    if (tool == Tool::PlaceObject) {
      ImGui::Separator();
      ImGui::TextUnformatted("NEW OBJECT");
      ImGui::SetNextItemWidth(-1);
      ImGui::Combo("##ObjKind", &placeKindIdx, placeKinds, 7);
      if (!proj.spriteIds.empty()) {
        placeSpriteIdx = std::clamp(placeSpriteIdx, 0, int(proj.spriteIds.size()) - 1);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##ObjSprite", proj.spriteIds[size_t(placeSpriteIdx)].c_str())) {
          for (int i = 0; i < int(proj.spriteIds.size()); ++i) {
            if (ImGui::Selectable(proj.spriteIds[size_t(i)].c_str(), placeSpriteIdx == i))
              placeSpriteIdx = i;
          }
          ImGui::EndCombo();
        }
      }
    }

    if (sc && sc->isSector3D) {
      ImGui::Separator();
      ImGui::Text("SECTORS (%zu)", sc->sectorMap.sectors.size());
      for (int i = 0; i < int(sc->sectorMap.sectors.size()); ++i) {
        const auto &sec = sc->sectorMap.sectors[size_t(i)];
        std::string lbl = "#" + std::to_string(i) + " " + (sec.id.empty() ? "sector" : sec.id) +
                          " [" + std::to_string(int(sec.floor)) + ".." +
                          std::to_string(int(sec.ceiling)) + "]";
        bool sel = selKind == SelectionKind::Sector && selIndex == i;
        if (ImGui::Selectable(lbl.c_str(), sel)) {
          selKind = SelectionKind::Sector;
          selIndex = i;
        }
      }
      ImGui::Separator();
      ImGui::Text("2D OBJECTS (%zu)", sc->objects.size());
      for (int i = 0; i < int(sc->objects.size()); ++i) {
        const auto &o = sc->objects[size_t(i)];
        std::string lbl = o.id + " (" + o.kind + ")";
        bool sel = selKind == SelectionKind::Object && selIndex == i;
        if (ImGui::Selectable(lbl.c_str(), sel)) {
          selKind = SelectionKind::Object;
          selIndex = i;
        }
      }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ==================== CENTER PANEL: Doom-Style 2D Sector Editor ====================
    ImGui::BeginChild("##SectorCanvasPanel", ImVec2(centerW, availH), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!sc || !sc->isSector3D) {
      ImGui::TextWrapped(
          "This scene is a 2D tile map. Select a [3D] sector map on the left or click '+ New 3D "
          "Map' to edit 3D sectors.");
    } else {
      auto &map = sc->sectorMap;
      ImGui::Text("2D Sector Editor — %s   |   Zoom: %.0f%%   |   Right/Middle drag to pan",
                  sc->title.c_str(), zoom * 100.0f);
      if (tool == Tool::DrawSector) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.95f, 1.0f),
                           "  [Click points, click start or Enter to close (%zu pts)]",
                           drawPoints.size());
      }

      ImVec2 canvasPos = ImGui::GetCursorScreenPos();
      ImVec2 canvasSize = ImGui::GetContentRegionAvail();
      canvasSize.x = std::max(canvasSize.x, 100.0f);
      canvasSize.y = std::max(canvasSize.y, 100.0f);

      ImGui::InvisibleButton("##SectorCanvas", canvasSize,
                             ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                 ImGuiButtonFlags_MouseButtonMiddle);
      bool hovered = ImGui::IsItemHovered();
      ImDrawList *dl = ImGui::GetWindowDrawList();
      dl->PushClipRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
                       true);
      dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
                        IM_COL32(18, 22, 28, 255));

      auto toScreen = [&](lota::Vec2 w) -> ImVec2 {
        return ImVec2(canvasPos.x + pan.x + w.x * zoom, canvasPos.y + pan.y + w.y * zoom);
      };
      auto toWorld = [&](ImVec2 s) -> lota::Vec2 {
        return {(s.x - canvasPos.x - pan.x) / zoom, (s.y - canvasPos.y - pan.y) / zoom};
      };
      auto snapPt = [&](lota::Vec2 w) -> lota::Vec2 {
        if (!snapToGrid)
          return w;
        return {std::round(w.x / gridStep) * gridStep, std::round(w.y / gridStep) * gridStep};
      };

      // Pan & zoom.
      if (hovered) {
        if (io.MouseWheel != 0.0f) {
          lota::Vec2 before = toWorld(io.MousePos);
          zoom = std::clamp(zoom * (io.MouseWheel > 0 ? 1.15f : 1.0f / 1.15f), 0.35f, 8.0f);
          ImVec2 after = toScreen(before);
          pan.x += io.MousePos.x - after.x;
          pan.y += io.MousePos.y - after.y;
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) ||
            ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
          pan.x += io.MouseDelta.x;
          pan.y += io.MouseDelta.y;
        }
      }

      // Draw grid.
      float stepPx = gridStep * zoom;
      if (stepPx >= 6.0f) {
        float startX = std::fmod(pan.x, stepPx);
        float startY = std::fmod(pan.y, stepPx);
        for (float x = startX; x < canvasSize.x; x += stepPx)
          dl->AddLine(ImVec2(canvasPos.x + x, canvasPos.y),
                      ImVec2(canvasPos.x + x, canvasPos.y + canvasSize.y),
                      IM_COL32(34, 42, 52, 255));
        for (float y = startY; y < canvasSize.y; y += stepPx)
          dl->AddLine(ImVec2(canvasPos.x, canvasPos.y + y),
                      ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + y),
                      IM_COL32(34, 42, 52, 255));
      }

      // Draw triangulated sector fills.
      for (int si = 0; si < int(map.sectors.size()); ++si) {
        const auto &sec = map.sectors[size_t(si)];
        bool sel = selKind == SelectionKind::Sector && selIndex == si;
        int l = int(std::clamp(sec.light, 0.2f, 1.0f) * 90.0f);
        ImU32 fill = sel ? IM_COL32(55, 130, 160, 115) : IM_COL32(l, l + 10, l + 22, 85);
        for (size_t i = 0; i + 2 < sec.triangles.size(); i += 3) {
          ImVec2 p0 = toScreen(map.vertices[size_t(sec.triangles[i])]);
          ImVec2 p1 = toScreen(map.vertices[size_t(sec.triangles[i + 1])]);
          ImVec2 p2 = toScreen(map.vertices[size_t(sec.triangles[i + 2])]);
          dl->AddTriangleFilled(p0, p1, p2, fill);
        }
      }

      // Draw walls (solid white/gold vs two-sided cyan portals).
      for (int wi = 0; wi < int(map.walls.size()); ++wi) {
        const auto &w = map.walls[size_t(wi)];
        ImVec2 a = toScreen(map.vertices[size_t(w.a)]);
        ImVec2 b = toScreen(map.vertices[size_t(w.b)]);
        bool sel = selKind == SelectionKind::Wall && selIndex == wi;
        ImU32 col = sel           ? IM_COL32(255, 210, 90, 255)
                    : w.back >= 0 ? IM_COL32(90, 210, 225, 220)
                                  : IM_COL32(225, 232, 240, 255);
        float thick = sel ? 3.5f : (w.back >= 0 ? 1.8f : 2.6f);
        dl->AddLine(a, b, col, thick);
      }

      // Draw vertices.
      for (int vi = 0; vi < int(map.vertices.size()); ++vi) {
        ImVec2 p = toScreen(map.vertices[size_t(vi)]);
        bool sel = selKind == SelectionKind::Vertex && selIndex == vi;
        dl->AddRectFilled(ImVec2(p.x - 3.5f, p.y - 3.5f), ImVec2(p.x + 3.5f, p.y + 3.5f),
                          sel ? IM_COL32(255, 215, 80, 255) : IM_COL32(150, 200, 255, 255));
      }

      // Draw spawn & preview camera marker.
      {
        ImVec2 sp = toScreen(sc->spawn);
        dl->AddCircleFilled(sp, 5.5f, IM_COL32(100, 230, 120, 255));
        dl->AddText(ImVec2(sp.x + 7, sp.y - 6), IM_COL32(150, 245, 165, 255), "Spawn");
        if (freeFly) {
          ImVec2 cp = toScreen({flyCam.position.x, flyCam.position.y});
          ImVec2 dir(std::cos(flyCam.yaw) * 14.0f, std::sin(flyCam.yaw) * 14.0f);
          dl->AddCircle(cp, 4.5f, IM_COL32(255, 165, 80, 255), 12, 2.0f);
          dl->AddLine(cp, ImVec2(cp.x + dir.x, cp.y + dir.y), IM_COL32(255, 165, 80, 255), 2.0f);
        }
      }

      // Draw 2D objects.
      for (int oi = 0; oi < int(sc->objects.size()); ++oi) {
        const auto &o = sc->objects[size_t(oi)];
        ImVec2 op = toScreen({o.x + 8.0f, o.y + 8.0f});
        bool sel = selKind == SelectionKind::Object && selIndex == oi;
        dl->AddCircleFilled(op, sel ? 6.0f : 4.5f,
                            sel ? IM_COL32(255, 220, 90, 255) : IM_COL32(235, 125, 165, 255));
        dl->AddText(ImVec2(op.x + 6, op.y - 6), IM_COL32(235, 220, 230, 220), o.id.c_str());
      }

      // Draw in-progress polygon for DrawSector tool.
      if (tool == Tool::DrawSector && !drawPoints.empty()) {
        for (size_t i = 0; i + 1 < drawPoints.size(); ++i)
          dl->AddLine(toScreen(drawPoints[i]), toScreen(drawPoints[i + 1]),
                      IM_COL32(100, 240, 200, 255), 2.5f);
        if (hovered) {
          lota::Vec2 cur = snapPt(toWorld(io.MousePos));
          dl->AddLine(toScreen(drawPoints.back()), toScreen(cur), IM_COL32(100, 240, 200, 180),
                      1.8f);
        }
        for (const auto &pt : drawPoints)
          dl->AddCircleFilled(toScreen(pt), 4.0f, IM_COL32(100, 240, 200, 255));
      }

      // Canvas mouse interaction.
      if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        lota::Vec2 wRaw = toWorld(io.MousePos);
        lota::Vec2 wSnap = snapPt(wRaw);
        float pickRadius = 8.0f / zoom;

        if (tool == Tool::DrawSector) {
          // Snap to existing vertex if close, or close polygon if clicking near first point.
          for (const auto &v : map.vertices) {
            if (std::hypot(v.x - wRaw.x, v.y - wRaw.y) <= pickRadius) {
              wSnap = v;
              break;
            }
          }
          if (drawPoints.size() >= 3 &&
              std::hypot(drawPoints[0].x - wSnap.x, drawPoints[0].y - wSnap.y) <= pickRadius) {
            int created =
                proj.addSectorPolygon(drawPoints, 0, 64, 0, proj.tileSources.size() > 1 ? 1 : 0);
            drawPoints.clear();
            if (created >= 0) {
              selKind = SelectionKind::Sector;
              selIndex = created;
              previewDirty = true;
              status = "Created sector #" + std::to_string(created);
            }
          } else {
            drawPoints.push_back(wSnap);
          }
        } else if (tool == Tool::SplitWall) {
          int bestWall = -1;
          float bestD = pickRadius;
          for (int wi = 0; wi < int(map.walls.size()); ++wi) {
            const auto &w = map.walls[size_t(wi)];
            float d = distPointSegment(wRaw, map.vertices[size_t(w.a)], map.vertices[size_t(w.b)]);
            if (d < bestD) {
              bestD = d;
              bestWall = wi;
            }
          }
          if (bestWall >= 0) {
            int nv = proj.splitWall(bestWall, wSnap);
            if (nv >= 0) {
              selKind = SelectionKind::Vertex;
              selIndex = nv;
              previewDirty = true;
              status = "Split wall #" + std::to_string(bestWall);
            }
          }
        } else if (tool == Tool::PlaceObject) {
          std::string spr = proj.spriteIds.empty() ? "" : proj.spriteIds[size_t(placeSpriteIdx)];
          int idx = proj.addObject(placeKinds[placeKindIdx], spr, wSnap);
          if (idx >= 0) {
            selKind = SelectionKind::Object;
            selIndex = idx;
            previewDirty = true;
            status = "Placed " + std::string(placeKinds[placeKindIdx]);
          }
        } else if (tool == Tool::SetSpawn) {
          proj.pushUndo();
          sc->spawn = wSnap;
          resetFlyCamera();
          status = "Moved spawn point.";
        } else {
          // Select / Drag: priority Vertex -> Object -> Wall -> Sector.
          bool picked = false;
          for (int vi = 0; vi < int(map.vertices.size()); ++vi) {
            if (std::hypot(map.vertices[size_t(vi)].x - wRaw.x,
                           map.vertices[size_t(vi)].y - wRaw.y) <= pickRadius) {
              selKind = SelectionKind::Vertex;
              selIndex = vi;
              draggingVertex = vi;
              proj.pushUndo();
              picked = true;
              break;
            }
          }
          if (!picked) {
            for (int oi = 0; oi < int(sc->objects.size()); ++oi) {
              if (std::hypot((sc->objects[size_t(oi)].x + 8.0f) - wRaw.x,
                             (sc->objects[size_t(oi)].y + 8.0f) - wRaw.y) <= pickRadius) {
                selKind = SelectionKind::Object;
                selIndex = oi;
                draggingObject = oi;
                proj.pushUndo();
                picked = true;
                break;
              }
            }
          }
          if (!picked) {
            int bestWall = -1;
            float bestD = pickRadius;
            for (int wi = 0; wi < int(map.walls.size()); ++wi) {
              const auto &w = map.walls[size_t(wi)];
              float d =
                  distPointSegment(wRaw, map.vertices[size_t(w.a)], map.vertices[size_t(w.b)]);
              if (d < bestD) {
                bestD = d;
                bestWall = wi;
              }
            }
            if (bestWall >= 0) {
              selKind = SelectionKind::Wall;
              selIndex = bestWall;
              picked = true;
            }
          }
          if (!picked) {
            int si = map.sectorAt(wRaw.x, wRaw.y);
            if (si >= 0) {
              selKind = SelectionKind::Sector;
              selIndex = si;
            }
          }
        }
      }

      if (draggingVertex >= 0) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          proj.moveVertex(draggingVertex, snapPt(toWorld(io.MousePos)));
          previewDirty = true;
        } else {
          draggingVertex = -1;
        }
      }
      if (draggingObject >= 0) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && draggingObject < int(sc->objects.size())) {
          lota::Vec2 p = snapPt(toWorld(io.MousePos));
          sc->objects[size_t(draggingObject)].x = p.x - 8.0f;
          sc->objects[size_t(draggingObject)].y = p.y - 8.0f;
          proj.dirty = true;
          previewDirty = true;
        } else {
          draggingObject = -1;
        }
      }

      if (tool == Tool::DrawSector && !drawPoints.empty()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
          drawPoints.clear();
        else if (ImGui::IsKeyPressed(ImGuiKey_Enter) && drawPoints.size() >= 3) {
          int created =
              proj.addSectorPolygon(drawPoints, 0, 64, 0, proj.tileSources.size() > 1 ? 1 : 0);
          drawPoints.clear();
          if (created >= 0) {
            selKind = SelectionKind::Sector;
            selIndex = created;
            previewDirty = true;
          }
        }
      }
      dl->PopClipRect();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ==================== RIGHT PANEL: Live 3D Preview + Inspector ====================
    ImGui::BeginChild("##RightPanel", ImVec2(rightW, availH), true);
    ImGui::TextUnformatted("LIVE 3D PREVIEW (C++ Software Rasterizer)");
    ImGui::Checkbox("Free-fly camera", &freeFly);
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset Cam"))
      resetFlyCamera();

    // Compute preview camera and render into SDL_Texture.
    lota::Camera3D activeCam = flyCam;
    if (!freeFly && sc && sc->isSector3D) {
      const auto &cs = sc->sectorMap.camera;
      int sec = sc->sectorMap.sectorAt(sc->spawn.x, sc->spawn.y);
      float z = sec >= 0 ? sc->sectorMap.sectors[size_t(sec)].floor : 0.0f;
      if (cs.mode == "first_person") {
        activeCam = {{sc->spawn.x, sc->spawn.y, z + 16.0f}, 0.0f, 0.0f, 1.15f};
      } else if (cs.mode == "third_person") {
        activeCam = {
            {sc->spawn.x - cs.distance, sc->spawn.y, z + cs.height}, 0.0f, cs.pitch, 1.15f};
      } else {
        activeCam = {cs.position, cs.yaw, cs.pitch, 1.15f};
        if (cs.trackPlayer) {
          float dx = sc->spawn.x - cs.position.x, dy = sc->spawn.y - cs.position.y,
                dz = (z + 16.0f) - cs.position.z;
          activeCam.yaw = std::atan2(dy, dx);
          activeCam.pitch = std::atan2(dz, std::max(1.0f, std::hypot(dx, dy)));
        }
      }
    }
    if (previewDirty || !freeFly) {
      proj.renderPreview(activeCam, previewFrame, !freeFly);
      if (previewTex && previewFrame.size() == size_t(lota::Width) * lota::Height)
        SDL_UpdateTexture(previewTex, nullptr, previewFrame.data(),
                          lota::Width * int(sizeof(lota::Color)));
      previewDirty = false;
    }

    if (previewTex) {
      ImVec2 pvPos = ImGui::GetCursorScreenPos();
      ImGui::Image(reinterpret_cast<ImTextureID>(previewTex), ImVec2(400, 240));
      bool pvHover = ImGui::IsItemHovered();
      if (freeFly && pvHover) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
          flyCam.yaw += io.MouseDelta.x * 0.008f;
          flyCam.pitch = std::clamp(flyCam.pitch - io.MouseDelta.y * 0.008f, -1.1f, 1.1f);
          previewDirty = true;
        }
        float moveSpeed = (io.KeyShift ? 160.0f : 80.0f) * dt;
        float fx = std::cos(flyCam.yaw), fy = std::sin(flyCam.yaw);
        float rx = -fy, ry = fx;
        if (ImGui::IsKeyDown(ImGuiKey_W)) {
          flyCam.position.x += fx * moveSpeed;
          flyCam.position.y += fy * moveSpeed;
          previewDirty = true;
        }
        if (ImGui::IsKeyDown(ImGuiKey_S)) {
          flyCam.position.x -= fx * moveSpeed;
          flyCam.position.y -= fy * moveSpeed;
          previewDirty = true;
        }
        if (ImGui::IsKeyDown(ImGuiKey_D)) {
          flyCam.position.x += rx * moveSpeed;
          flyCam.position.y += ry * moveSpeed;
          previewDirty = true;
        }
        if (ImGui::IsKeyDown(ImGuiKey_A)) {
          flyCam.position.x -= rx * moveSpeed;
          flyCam.position.y -= ry * moveSpeed;
          previewDirty = true;
        }
        if (ImGui::IsKeyDown(ImGuiKey_E)) {
          flyCam.position.z += moveSpeed;
          previewDirty = true;
        }
        if (ImGui::IsKeyDown(ImGuiKey_Q)) {
          flyCam.position.z -= moveSpeed;
          previewDirty = true;
        }
      }
      ImGui::GetWindowDrawList()->AddRect(pvPos, ImVec2(pvPos.x + 400, pvPos.y + 240),
                                          IM_COL32(70, 90, 110, 255));
    }
    ImGui::TextDisabled("Drag preview to look; hover + WASD / Q / E to fly.");
    ImGui::Separator();

    // ---- Inspector Tabs ----
    if (sc && sc->isSector3D && ImGui::BeginTabBar("##InspectorTabs")) {
      auto &map = sc->sectorMap;
      if (ImGui::BeginTabItem("Selection")) {
        if (selKind == SelectionKind::Sector && selIndex >= 0 &&
            selIndex < int(map.sectors.size())) {
          auto &sec = map.sectors[size_t(selIndex)];
          ImGui::Text("Sector #%d", selIndex);
          char idBuf[64];
          std::snprintf(idBuf, sizeof(idBuf), "%s", sec.id.c_str());
          if (ImGui::InputText("ID", idBuf, sizeof(idBuf))) {
            sec.id = idBuf;
            proj.dirty = true;
          }
          if (ImGui::DragFloat("Floor Z", &sec.floor, 1.0f, -512.0f, sec.ceiling - 4.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (ImGui::DragFloat("Ceiling Z", &sec.ceiling, 1.0f, sec.floor + 4.0f, 512.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (ImGui::SliderFloat("Light", &sec.light, 0.05f, 1.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (ImGui::Checkbox("Open Sky Ceiling", &sec.sky)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (tileCombo("Floor Tile", sec.floorTile, proj.tileNames, true)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (colorEditHex("Floor Color", sec.floorColor)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (!sec.sky) {
            if (tileCombo("Ceiling Tile", sec.ceilingTile, proj.tileNames, true)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (colorEditHex("Ceiling Color", sec.ceilingColor)) {
              proj.dirty = true;
              previewDirty = true;
            }
          }
          if (map.sectors.size() > 1 && ImGui::Button("Delete Sector")) {
            if (proj.deleteSector(selIndex)) {
              selIndex = 0;
              previewDirty = true;
            }
          }
        } else if (selKind == SelectionKind::Wall && selIndex >= 0 &&
                   selIndex < int(map.walls.size())) {
          auto &w = map.walls[size_t(selIndex)];
          ImGui::Text("Wall #%d (%s)", selIndex, w.back >= 0 ? "Two-sided Portal" : "Solid Wall");
          ImGui::TextDisabled("Vertices: %d -> %d   Sectors: front=%d, back=%d", w.a, w.b, w.front,
                              w.back);
          if (tileCombo("Mid Texture", w.midTile, proj.tileNames, false)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (w.back >= 0) {
            if (tileCombo("Upper Texture", w.upperTile, proj.tileNames, true)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (tileCombo("Lower Texture", w.lowerTile, proj.tileNames, true)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (ImGui::Checkbox("Impassable Barrier", &w.solid)) {
              proj.dirty = true;
            }
          }
        } else if (selKind == SelectionKind::Vertex && selIndex >= 0 &&
                   selIndex < int(map.vertices.size())) {
          auto &v = map.vertices[size_t(selIndex)];
          ImGui::Text("Vertex #%d", selIndex);
          float pos[2] = {v.x, v.y};
          if (ImGui::DragFloat2("Position", pos, 1.0f)) {
            proj.moveVertex(selIndex, {pos[0], pos[1]});
            previewDirty = true;
          }
        } else if (selKind == SelectionKind::Object && selIndex >= 0 &&
                   selIndex < int(sc->objects.size())) {
          auto &o = sc->objects[size_t(selIndex)];
          ImGui::Text("2D Object (%s)", o.kind.c_str());
          char idBuf[64];
          std::snprintf(idBuf, sizeof(idBuf), "%s", o.id.c_str());
          if (ImGui::InputText("ID", idBuf, sizeof(idBuf))) {
            o.id = idBuf;
            proj.dirty = true;
          }
          float pos[2] = {o.x, o.y};
          if (ImGui::DragFloat2("XY", pos, 1.0f)) {
            o.x = pos[0];
            o.y = pos[1];
            proj.dirty = true;
            previewDirty = true;
          }
          char txtBuf[256];
          std::snprintf(txtBuf, sizeof(txtBuf), "%s", o.text.c_str());
          if (ImGui::InputText("Text", txtBuf, sizeof(txtBuf))) {
            o.text = txtBuf;
            proj.dirty = true;
          }
          if (ImGui::Button("Delete Object")) {
            proj.pushUndo();
            sc->objects.erase(sc->objects.begin() + selIndex);
            selKind = SelectionKind::None;
            previewDirty = true;
          }
        } else {
          ImGui::TextDisabled("Click a sector, wall, vertex, or 2D object in the 2D view.");
        }
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Map & Camera")) {
        auto &cam = map.camera;
        const char *modes[] = {"first_person", "third_person", "fixed"};
        int modeIdx = cam.mode == "third_person" ? 1 : cam.mode == "fixed" ? 2 : 0;
        if (ImGui::Combo("Camera Mode", &modeIdx, modes, 3)) {
          cam.mode = modes[modeIdx];
          proj.dirty = true;
          previewDirty = true;
        }
        if (cam.mode == "first_person") {
          if (ImGui::Checkbox("Mouse-Look Enabled", &cam.mouseLook))
            proj.dirty = true;
        } else if (cam.mode == "third_person") {
          if (ImGui::DragFloat("Follow Distance", &cam.distance, 1.0f, 16.0f, 180.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (ImGui::DragFloat("Camera Height", &cam.height, 1.0f, 8.0f, 160.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          float pitchDeg = cam.pitch * 180.0f / Pi;
          if (ImGui::SliderFloat("Pitch (deg)", &pitchDeg, -65.0f, 45.0f)) {
            cam.pitch = pitchDeg * Pi / 180.0f;
            proj.dirty = true;
            previewDirty = true;
          }
        } else {
          float p[3] = {cam.position.x, cam.position.y, cam.position.z};
          if (ImGui::DragFloat3("Camera XYZ", p, 2.0f)) {
            cam.position = {p[0], p[1], p[2]};
            proj.dirty = true;
            previewDirty = true;
          }
          if (ImGui::Checkbox("Track Player", &cam.trackPlayer)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (!cam.trackPlayer) {
            float yawDeg = cam.yaw * 180.0f / Pi;
            float pitchDeg = cam.pitch * 180.0f / Pi;
            if (ImGui::SliderFloat("Yaw (deg)", &yawDeg, -180.0f, 180.0f)) {
              cam.yaw = yawDeg * Pi / 180.0f;
              proj.dirty = true;
              previewDirty = true;
            }
            if (ImGui::SliderFloat("Pitch (deg)", &pitchDeg, -75.0f, 75.0f)) {
              cam.pitch = pitchDeg * Pi / 180.0f;
              proj.dirty = true;
              previewDirty = true;
            }
          }
        }
        ImGui::Separator();
        if (colorEditHex("Sky Color", map.skyColor)) {
          proj.dirty = true;
          previewDirty = true;
        }
        if (colorEditHex("Fog Color", map.fogColor)) {
          proj.dirty = true;
          previewDirty = true;
        }
        if (ImGui::SliderFloat("Fog Distance", &map.fogDistance, 48.0f, 1024.0f)) {
          proj.dirty = true;
          previewDirty = true;
        }
        if (ImGui::DragFloat("Step Height", &map.stepHeight, 0.5f, 0.0f, 32.0f))
          proj.dirty = true;
        if (ImGui::DragFloat("Gravity", &map.gravity, 10.0f, 100.0f, 2000.0f))
          proj.dirty = true;
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::End();

    ImGui::Render();
    SDL_SetRenderDrawColor(renderer, 18, 22, 28, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);

    if (smokeMode && ++smokeFrames >= 3)
      running = false;
  }

  if (previewTex)
    SDL_DestroyTexture(previewTex);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
