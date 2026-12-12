// EveNGINE Studio 3D — standalone native C++ + SDL3 + Dear ImGui Doom-style 2D Sector Editor
// styled after the web Studio interface, with live 3D software preview and native playtest.
#include "assets3d.hpp"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "lota/core.hpp"
#include "lota/studio.hpp"
#include "project3d.hpp"
#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr float Pi = 3.14159265f;

// Palette matched directly to editor/ui/style.css.
constexpr ImVec4 rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

const ImVec4 kBg = rgba(0x11, 0x19, 0x22);           // --bg: #111922
const ImVec4 kHeaderBg = rgba(0x17, 0x21, 0x2b);     // header: #17212b
const ImVec4 kNavBg = rgba(0x14, 0x1e, 0x28);        // nav: #141e28
const ImVec4 kPanelBg = rgba(0x19, 0x23, 0x2e);      // --panel: #19232e
const ImVec4 kCardBg = rgba(0x19, 0x26, 0x30);       // card: #192630
const ImVec4 kWorkspaceBg = rgba(0x10, 0x17, 0x20);  // .workspace: #101720
const ImVec4 kInputBg = rgba(0x11, 0x1c, 0x27);      // input: #111c27
const ImVec4 kButtonBg = rgba(0x20, 0x2e, 0x3b);     // button: #202e3b
const ImVec4 kButtonHover = rgba(0x35, 0x46, 0x56);  // button:hover: #354656
const ImVec4 kEdge = rgba(0x2b, 0x3a, 0x46);         // --edge: #2b3a46
const ImVec4 kInputEdge = rgba(0x35, 0x46, 0x51);    // input border: #354651
const ImVec4 kText = rgba(0xdb, 0xe5, 0xdf);         // --text: #dbe5df
const ImVec4 kMuted = rgba(0x92, 0xa3, 0xad);        // --muted: #92a3ad
const ImVec4 kAccent = rgba(0xb8, 0xd6, 0xac);       // --accent: #b8d6ac
const ImVec4 kAccentHover = rgba(0xcc, 0xe7, 0xc1);  // .primary:hover: #cce7c1
const ImVec4 kAccentText = rgba(0x1a, 0x2d, 0x22);   // .primary text: #1a2d22
const ImVec4 kActive = rgba(0x30, 0x48, 0x37);       // --active: #304837
const ImVec4 kActiveBorder = rgba(0x6b, 0x94, 0x6c); // active border: #6b946c
const ImVec4 kActiveText = rgba(0xd3, 0xe8, 0xc9);   // active text: #d3e8c9
const ImVec4 kGold = rgba(0xe9, 0xc8, 0x8a);         // --gold: #e9c88a
const ImVec4 kDanger = rgba(0xf4, 0xa2, 0x9b);       // .health.bad: #f4a29b

const ImU32 kEdgeU32 = IM_COL32(0x2b, 0x3a, 0x46, 255);
const ImU32 kAccentU32 = IM_COL32(0xb8, 0xd6, 0xac, 255);
const ImU32 kTextU32 = IM_COL32(0xdb, 0xe5, 0xdf, 255);
const ImU32 kMutedU32 = IM_COL32(0x92, 0xa3, 0xad, 255);
const ImU32 kGoldU32 = IM_COL32(0xe9, 0xc8, 0x8a, 255);

enum class WorkspaceTab { SectorEditor, Preview3D, MapSetup, PremadeAssets };
enum class Tool { Select, DrawSector, SplitWall, PlaceObject, SetSpawn };
enum class SelectionKind { None, Sector, Wall, Vertex, Object };

struct StudioFonts {
  ImFont *body = nullptr;
  ImFont *heading = nullptr;
  ImFont *small = nullptr;
};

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

fs::path findExisting(const std::vector<fs::path> &candidates) {
  for (const auto &c : candidates) {
    std::error_code ec;
    if (fs::exists(c, ec))
      return fs::weakly_canonical(c, ec);
  }
  return {};
}

fs::path findRuntimeBinary() {
  const char *base = SDL_GetBasePath();
  if (!base)
    return {};
  fs::path dir(base);
  return findExisting({
      dir / "Runtime",                      // macOS .app Contents/Resources/Runtime
      dir / ".." / "Resources" / "Runtime", // macOS executable relative fallback
      dir / "resources" / "runtime",        // Linux package
      dir / "lota-studio-runtime",          // CMake build directory
  });
}

fs::path findSampleProject() {
  const char *base = SDL_GetBasePath();
  fs::path dir = base ? fs::path(base) : fs::current_path();
  return findExisting({
      dir / "Sector-Keep.eve",
      dir / ".." / "Resources" / "Sector-Keep.eve",
      dir / "resources" / "Sector-Keep.eve",
      dir / ".." / "editor" / "examples" / "Sector-Keep.eve",
      fs::current_path() / "editor" / "examples" / "Sector-Keep.eve",
  });
}

fs::path findFontFile() {
  const char *base = SDL_GetBasePath();
  fs::path dir = base ? fs::path(base) : fs::current_path();
  return findExisting({
      dir / "font.pam",
      dir / ".." / "Resources" / "font.pam",
      dir / "resources" / "font.pam",
      dir / ".." / "editor" / "examples" / "font.pam",
      fs::current_path() / "editor" / "examples" / "font.pam",
  });
}

fs::path findUiFontFile() {
  const char *base = SDL_GetBasePath();
  fs::path dir = base ? fs::path(base) : fs::current_path();
  return findExisting({
      dir / "DroidSans.ttf",
      dir / ".." / "Resources" / "DroidSans.ttf",
      dir / "resources" / "DroidSans.ttf",
      "/System/Library/Fonts/Supplemental/Arial.ttf",
      "/System/Library/Fonts/Supplemental/Verdana.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
  });
}

bool launchPlaytest(const fs::path &runtime, const fs::path &projectFile,
                    const std::string &sceneId, std::string &status
#if !defined(_WIN32)
                    ,
                    std::vector<pid_t> &pids
#endif
) {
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
  pids.push_back(pid);
  status = "Native playtest launched. F3 shows stats; Esc opens Pause.";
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
  s.ChildRounding = 0.0f;
  s.FrameRounding = 3.0f;
  s.PopupRounding = 4.0f;
  s.GrabRounding = 3.0f;
  s.ScrollbarRounding = 3.0f;
  s.TabRounding = 3.0f;
  s.WindowBorderSize = 0.0f;
  s.ChildBorderSize = 0.0f;
  s.PopupBorderSize = 1.0f;
  s.FrameBorderSize = 1.0f;
  s.WindowPadding = ImVec2(14.0f, 14.0f);
  s.FramePadding = ImVec2(10.0f, 6.0f);
  s.ItemSpacing = ImVec2(7.0f, 6.0f);
  s.ScrollbarSize = 10.0f;

  ImVec4 *c = s.Colors;
  c[ImGuiCol_WindowBg] = kBg;
  c[ImGuiCol_ChildBg] = kPanelBg;
  c[ImGuiCol_PopupBg] = kCardBg;
  c[ImGuiCol_Border] = kEdge;
  c[ImGuiCol_BorderShadow] = rgba(0, 0, 0, 0);
  c[ImGuiCol_FrameBg] = kInputBg;
  c[ImGuiCol_FrameBgHovered] = rgba(0x18, 0x26, 0x34);
  c[ImGuiCol_FrameBgActive] = rgba(0x1f, 0x30, 0x3d);
  c[ImGuiCol_Text] = kText;
  c[ImGuiCol_TextDisabled] = kMuted;
  c[ImGuiCol_Button] = kButtonBg;
  c[ImGuiCol_ButtonHovered] = kButtonHover;
  c[ImGuiCol_ButtonActive] = kActive;
  c[ImGuiCol_Header] = kActive;
  c[ImGuiCol_HeaderHovered] = kButtonHover;
  c[ImGuiCol_HeaderActive] = kActive;
  c[ImGuiCol_CheckMark] = kAccent;
  c[ImGuiCol_SliderGrab] = kAccent;
  c[ImGuiCol_SliderGrabActive] = kAccentHover;
  c[ImGuiCol_Separator] = kEdge;
  c[ImGuiCol_ScrollbarBg] = kBg;
  c[ImGuiCol_ScrollbarGrab] = kEdge;
  c[ImGuiCol_ScrollbarGrabHovered] = rgba(0x3b, 0x4f, 0x5e);
  c[ImGuiCol_ScrollbarGrabActive] = kMuted;
}

StudioFonts loadStudioFonts(ImGuiIO &io, float dpiScale) {
  StudioFonts fonts;
  std::string fontPath = findUiFontFile().string();
  static const ImWchar kUiGlyphRanges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0};
  auto addSized = [&](float px) -> ImFont * {
    ImFont *f = nullptr;
    if (!fontPath.empty()) {
      ImFontConfig cfg;
      cfg.RasterizerDensity = dpiScale;
      cfg.OversampleH = 2;
      cfg.OversampleV = 1;
      f = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), px, &cfg, kUiGlyphRanges);
    }
    if (!f) {
      ImFontConfig defCfg;
      defCfg.RasterizerDensity = dpiScale;
      defCfg.SizePixels = std::round(px);
      defCfg.OversampleH = 1;
      defCfg.PixelSnapH = true;
      f = io.Fonts->AddFontDefault(&defCfg);
    }
    return f;
  };
  fonts.body = addSized(13.5f);
  fonts.heading = addSized(18.0f);
  fonts.small = addSized(11.0f);
  io.FontDefault = fonts.body;
  return fonts;
}

bool saveRendererPpm(SDL_Renderer *renderer, const std::string &outPath) {
  SDL_Surface *raw = SDL_RenderReadPixels(renderer, nullptr);
  if (!raw)
    return false;
  SDL_Surface *rgb = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGB24);
  SDL_DestroySurface(raw);
  if (!rgb)
    return false;

  fs::path p(outPath);
  if (p.has_parent_path()) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
  }
  std::ofstream out(outPath, std::ios::binary);
  if (!out) {
    SDL_DestroySurface(rgb);
    return false;
  }
  out << "P6\n" << rgb->w << " " << rgb->h << "\n255\n";
  for (int y = 0; y < rgb->h; ++y) {
    out.write(static_cast<const char *>(rgb->pixels) + size_t(y) * size_t(rgb->pitch),
              std::streamsize(rgb->w) * 3);
  }
  bool ok = bool(out.good());
  SDL_DestroySurface(rgb);
  return ok;
}

void drawSectionHeader(const StudioFonts &fonts, const char *title) {
  ImGui::PushFont(fonts.small);
  ImGui::TextColored(kMuted, "%s", title);
  ImGui::PopFont();
}

void beginField(const StudioFonts &fonts, const char *label) {
  ImGui::PushFont(fonts.small);
  ImGui::TextColored(kMuted, "%s", label);
  ImGui::PopFont();
  ImGui::PushStyleColor(ImGuiCol_Border, kInputEdge);
  ImGui::SetNextItemWidth(-1);
}

void endField() {
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0.0f, 3.0f));
}

bool toggleButton(const char *label, bool active, ImVec2 size = ImVec2(0, 0)) {
  if (active) {
    ImGui::PushStyleColor(ImGuiCol_Button, kActive);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kActive);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kActive);
    ImGui::PushStyleColor(ImGuiCol_Border, kActiveBorder);
    ImGui::PushStyleColor(ImGuiCol_Text, kActiveText);
  }
  bool clicked = ImGui::Button(label, size);
  if (active)
    ImGui::PopStyleColor(5);
  return clicked;
}

bool mapRowCard(const char *id, const std::string &title, const std::string &subtitle, bool active,
                const StudioFonts &fonts) {
  ImGui::PushID(id);
  float w = ImGui::GetContentRegionAvail().x;
  float h = 48.0f;
  ImVec2 p = ImGui::GetCursorScreenPos();
  bool clicked = ImGui::InvisibleButton("##row", ImVec2(w, h));
  bool hovered = ImGui::IsItemHovered();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  ImU32 bg = active    ? ImGui::ColorConvertFloat4ToU32(kActive)
             : hovered ? ImGui::ColorConvertFloat4ToU32(kButtonHover)
                       : ImGui::ColorConvertFloat4ToU32(kButtonBg);
  ImU32 border = active    ? ImGui::ColorConvertFloat4ToU32(kActiveBorder)
                 : hovered ? ImGui::ColorConvertFloat4ToU32(rgba(0x64, 0x79, 0x69))
                           : kEdgeU32;
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, 3.0f);
  dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, 3.0f);
  ImVec2 clipMax(p.x + w - 8.0f, p.y + h - 4.0f);
  dl->PushClipRect(ImVec2(p.x + 8.0f, p.y + 4.0f), clipMax, true);
  dl->AddText(fonts.body, fonts.body->FontSize, ImVec2(p.x + 10.0f, p.y + 7.0f),
              active ? ImGui::ColorConvertFloat4ToU32(kActiveText) : kTextU32, title.c_str());
  dl->AddText(fonts.small, fonts.small->FontSize, ImVec2(p.x + 10.0f, p.y + 27.0f), kMutedU32,
              subtitle.c_str());
  dl->PopClipRect();
  ImGui::PopID();
  return clicked;
}

bool navTabButton(const char *label, bool active, const StudioFonts &fonts) {
  ImVec2 textSz = ImGui::CalcTextSize(label);
  float w = textSz.x + 34.0f;
  float h = 44.0f;
  ImVec2 p = ImGui::GetCursorScreenPos();
  bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
  bool hovered = ImGui::IsItemHovered();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  if (hovered && !active)
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(255, 255, 255, 8));
  ImVec2 tp(p.x + 17.0f, p.y + (h - fonts.body->FontSize) * 0.5f);
  dl->AddText(fonts.body, fonts.body->FontSize, tp, active ? kAccentU32 : kMutedU32, label);
  if (active)
    dl->AddRectFilled(ImVec2(p.x, p.y + h - 2.0f), ImVec2(p.x + w, p.y + h), kAccentU32);
  return clicked;
}

bool colorEditHex(const char *label, lota::Color &col, const StudioFonts &fonts) {
  beginField(fonts, label);
  float rgb[3] = {col.r / 255.0f, col.g / 255.0f, col.b / 255.0f};
  std::string widgetId = std::string("##") + label;
  bool changed = false;
  if (ImGui::ColorEdit3(widgetId.c_str(), rgb)) {
    col.r = uint8_t(std::clamp(int(std::lround(rgb[0] * 255.0f)), 0, 255));
    col.g = uint8_t(std::clamp(int(std::lround(rgb[1] * 255.0f)), 0, 255));
    col.b = uint8_t(std::clamp(int(std::lround(rgb[2] * 255.0f)), 0, 255));
    col.a = 255;
    changed = true;
  }
  endField();
  return changed;
}

bool tileCombo(const char *label, int &tileIndex, const std::vector<std::string> &names,
               bool allowNone, const StudioFonts &fonts) {
  bool changed = false;
  beginField(fonts, label);
  std::string preview = (tileIndex >= 0 && tileIndex < int(names.size()))
                            ? (std::to_string(tileIndex) + ": " + names[size_t(tileIndex)])
                            : "(None / Flat)";
  std::string widgetId = std::string("##") + label;
  if (ImGui::BeginCombo(widgetId.c_str(), preview.c_str())) {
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
  endField();
  return changed;
}

} // namespace

int main(int argc, char **argv) {
  bool smokeMode = false;
  std::string captureUiPath;
  float testScale = 0.0f;
  WorkspaceTab initialTab = WorkspaceTab::SectorEditor;
  std::string initialProject;
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--version") {
      std::cout << "EveNGINE Studio 3D (development build)\n";
      return 0;
    } else if (arg == "--smoke") {
      smokeMode = true;
    } else if (arg == "--capture-ui" && i + 1 < argc) {
      captureUiPath = argv[++i];
      smokeMode = true;
    } else if (arg == "--test-scale" && i + 1 < argc) {
      try {
        testScale = std::clamp(std::stof(argv[++i]), 1.0f, 3.0f);
      } catch (...) {
        std::cerr << "Invalid --test-scale value\n";
        return 1;
      }
    } else if (arg == "--tab" && i + 1 < argc) {
      std::string tab = argv[++i];
      if (tab == "preview")
        initialTab = WorkspaceTab::Preview3D;
      else if (tab == "setup")
        initialTab = WorkspaceTab::MapSetup;
      else if (tab == "assets")
        initialTab = WorkspaceTab::PremadeAssets;
      else
        initialTab = WorkspaceTab::SectorEditor;
    } else if (initialProject.empty() && !arg.empty() && arg[0] != '-') {
      initialProject = arg;
    }
  }

  SDL_SetMainReady();
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
    return 1;
  }

  SDL_Window *window = SDL_CreateWindow("EveNGINE Studio 3D (Development Build)", 1360, 860,
                                        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) {
    std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
    SDL_Quit();
    return 1;
  }
  SDL_SetWindowMinimumSize(window, 1080, 700);
  SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
  if (!renderer) {
    std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << "\n";
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_SetRenderVSync(renderer, 1);

  SDL_Texture *hiDpiTarget = nullptr;
  if (testScale > 0.0f) {
    hiDpiTarget = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                    int(std::lround(1360.0f * testScale)),
                                    int(std::lround(860.0f * testScale)));
    if (!hiDpiTarget) {
      std::cerr << "SDL_CreateTexture(hiDpiTarget) failed: " << SDL_GetError() << "\n";
      SDL_DestroyRenderer(renderer);
      SDL_DestroyWindow(window);
      SDL_Quit();
      return 1;
    }
  }

  float rawScale = SDL_GetWindowDisplayScale(window);
  {
    int lw = 0, lh = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(window, &lw, &lh);
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    if (lw > 0 && pw > 0)
      rawScale = float(pw) / float(lw);
  }
  float dpiScale =
      testScale > 0.0f ? testScale : std::clamp(rawScale > 0.0f ? rawScale : 1.0f, 1.0f, 3.0f);
  float loadedDpiScale = dpiScale;

  SDL_Texture *previewTex = SDL_CreateTexture(
      renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, lota::Width, lota::Height);
  if (previewTex)
    SDL_SetTextureScaleMode(previewTex, SDL_SCALEMODE_NEAREST);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr;
  StudioFonts fonts = loadStudioFonts(io, dpiScale);
  applyStudioTheme();
  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);

  lota::studio3d::Project3D proj;
  SDL_Texture *atlasTex = nullptr;
  int activeTile = 0;

  std::vector<lota::Rect> premadeRects;
  lota::Atlas premadeAtlas = lota::studio3d::buildPremadeAtlas3D(premadeRects);
  int premadeAtlasW = premadeAtlas.width, premadeAtlasH = premadeAtlas.height;
  SDL_Texture *premadeAtlasTex = nullptr;
  if (premadeAtlasW > 0 && premadeAtlasH > 0) {
    premadeAtlasTex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                        premadeAtlasW, premadeAtlasH);
    if (premadeAtlasTex) {
      SDL_SetTextureScaleMode(premadeAtlasTex, SDL_SCALEMODE_NEAREST);
      SDL_SetTextureBlendMode(premadeAtlasTex, SDL_BLENDMODE_BLEND);
      SDL_UpdateTexture(premadeAtlasTex, nullptr, premadeAtlas.pixels.data(),
                        premadeAtlasW * int(sizeof(lota::Color)));
    }
  }
  std::string premadePackFilter;

  auto rebuildAtlasTexture = [&]() {
    if (atlasTex) {
      SDL_DestroyTexture(atlasTex);
      atlasTex = nullptr;
    }
    if (proj.atlas.width <= 0 || proj.atlas.height <= 0 ||
        proj.atlas.pixels.size() < size_t(proj.atlas.width) * size_t(proj.atlas.height))
      return;
    atlasTex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                 proj.atlas.width, proj.atlas.height);
    if (atlasTex) {
      SDL_SetTextureScaleMode(atlasTex, SDL_SCALEMODE_NEAREST);
      SDL_SetTextureBlendMode(atlasTex, SDL_BLENDMODE_BLEND);
      SDL_UpdateTexture(atlasTex, nullptr, proj.atlas.pixels.data(),
                        proj.atlas.width * int(sizeof(lota::Color)));
    }
    if (!proj.tileSources.empty())
      activeTile = std::clamp(activeTile, 0, int(proj.tileSources.size()) - 1);
    else
      activeTile = 0;
  };

  std::string status = "Ready.";
  bool healthOk = true;
  std::string healthText = "Ready to validate";

  if (!initialProject.empty()) {
    std::string err;
    if (proj.load(initialProject, err))
      status = "Project opened.";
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
  rebuildAtlasTexture();

  WorkspaceTab activeTab = initialTab;
  Tool tool = Tool::Select;
  SelectionKind selKind = SelectionKind::Sector;
  int selIndex = 0;
  int gridStep = 16;
  bool showGrid = true;
  bool snapToGrid = true;

  // 2D Sector canvas view state (world px -> screen px).
  lota::Vec2 pan{120.0f, 80.0f};
  float zoom = 2.0f;
  bool needsCanvasFit = true;
  int draggingVertex = -1;
  int draggingObject = -1;
  std::vector<lota::Vec2> drawPoints;
  bool canvasHasHover = false;
  lota::Vec2 canvasHoverWorld{};

  // Object placement defaults.
  int placeKindIdx = 0;
  const char *placeKinds[] = {"sign", "npc", "chest", "door", "collectible", "switch", "decor"};
  int placeSpriteIdx = 0;

  // Live 3D preview camera.
  bool freeFly = true;
  lota::Camera3D flyCam{{48.0f, 64.0f, 18.0f}, 0.0f, 0.0f, 1.15f};
  std::vector<lota::Color> previewFrame;
  bool previewDirty = true;

#if !defined(_WIN32)
  std::vector<pid_t> playtestPids;
#endif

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
      status = "Saved " + fs::path(proj.path).filename().string();
    else
      status = "Save error: " + err;
  };

  auto stageAndValidate = [&](fs::path &outProjectFile) -> bool {
    fs::path playDir = fs::temp_directory_path() / "evengine-studio3d-playtest";
    std::error_code ec;
    fs::create_directories(playDir, ec);
    outProjectFile = playDir / "project.lota";
    std::string err;
    std::string savedPath = proj.path;
    bool wasDirty = proj.dirty;
    bool savedOk = proj.save(outProjectFile.string(), err);
    proj.path = savedPath;
    proj.dirty = wasDirty;
    if (!savedOk) {
      healthOk = false;
      healthText = err;
      status = "Validation failed: " + err;
      return false;
    }
    fs::path fontSrc = findFontFile();
    if (!fontSrc.empty())
      fs::copy_file(fontSrc, playDir / "font.pam", fs::copy_options::overwrite_existing, ec);
    try {
      lota::StudioGame checkGame(outProjectFile.string());
      healthOk = true;
      healthText =
          "All " + std::to_string(checkGame.project.scenes.size()) + " map(s) validated cleanly.";
      return true;
    } catch (const std::exception &e) {
      healthOk = false;
      healthText = e.what();
      status = "Validation error: " + healthText;
      return false;
    }
  };

  auto runValidate = [&]() {
    fs::path playFile;
    if (stageAndValidate(playFile))
      status = "Project validated.";
  };

  auto triggerPlaytest = [&]() {
    fs::path playFile;
    if (!stageAndValidate(playFile))
      return;
    std::string sid = proj.current() ? proj.current()->id : "";
#if !defined(_WIN32)
    launchPlaytest(findRuntimeBinary(), playFile, sid, status, playtestPids);
#else
    launchPlaytest(findRuntimeBinary(), playFile, sid, status);
#endif
  };

  auto handleFlyInput = [&](bool allowFlight) {
    if (!freeFly || !allowFlight)
      return;
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      flyCam.yaw += io.MouseDelta.x * 0.008f;
      flyCam.pitch = std::clamp(flyCam.pitch - io.MouseDelta.y * 0.008f, -1.1f, 1.1f);
      previewDirty = true;
    }
    float moveSpeed = (io.KeyShift ? 160.0f : 80.0f) * io.DeltaTime;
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
  };

  bool running = true;
  int smokeFrames = 0;
  int exitCode = 0;

  while (running) {
#if !defined(_WIN32)
    for (auto it = playtestPids.begin(); it != playtestPids.end();) {
      int st = 0;
      if (waitpid(*it, &st, WNOHANG) > 0)
        it = playtestPids.erase(it);
      else
        ++it;
    }
#endif

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        running = false;
    }

    if (!smokeMode && !hiDpiTarget && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) {
      SDL_Delay(16);
      continue;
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
          rebuildAtlasTexture();
          resetFlyCamera();
          needsCanvasFit = true;
          healthOk = true;
          healthText = "Ready to validate";
          status = "Opened " + fs::path(dialogState.path).filename().string();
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
          status = "Saved " + fs::path(outPath).filename().string();
        else
          status = "Save error: " + err;
      }
    }

    float targetDpi = loadedDpiScale;
    if (testScale > 0.0f) {
      targetDpi = testScale;
    } else {
      int lw = 0, lh = 0, pw = 0, ph = 0;
      SDL_GetWindowSize(window, &lw, &lh);
      SDL_GetWindowSizeInPixels(window, &pw, &ph);
      float raw = (lw > 0 && pw > 0) ? (float(pw) / float(lw)) : SDL_GetWindowDisplayScale(window);
      targetDpi = std::clamp(raw > 0.0f ? raw : 1.0f, 1.0f, 3.0f);
    }
    if (std::fabs(targetDpi - loadedDpiScale) > 0.05f) {
      loadedDpiScale = targetDpi;
      io.Fonts->Clear();
      fonts = loadStudioFonts(io, loadedDpiScale);
      ImGui_ImplSDLRenderer3_DestroyFontsTexture();
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    if (hiDpiTarget) {
      io.DisplaySize = ImVec2(1360.0f, 860.0f);
      io.DisplayFramebufferScale = ImVec2(testScale, testScale);
    }
    ImGui::NewFrame();

    // Keyboard shortcuts.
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
    } else if (!mod && !io.WantTextInput && activeTab == WorkspaceTab::SectorEditor) {
      if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
        tool = Tool::Select;
        drawPoints.clear();
      } else if (ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        tool = Tool::DrawSector;
        drawPoints.clear();
      } else if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        tool = Tool::SplitWall;
        drawPoints.clear();
      } else if (ImGui::IsKeyPressed(ImGuiKey_O, false)) {
        tool = Tool::PlaceObject;
        drawPoints.clear();
      } else if (ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        tool = Tool::SetSpawn;
        drawPoints.clear();
      }
    }

    // Compute live 3D preview frame when needed.
    auto *sc = proj.current();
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

    // ==================== FULLSCREEN 5-ZONE WEB-STYLE SHELL ====================
    const float totalW = std::max(640.0f, io.DisplaySize.x);
    const float totalH = std::max(400.0f, io.DisplaySize.y);
    const float headerH = 64.0f;
    const float navH = 44.0f;
    const float footerH = 28.0f;
    const float mainH = std::max(200.0f, totalH - headerH - navH - footerH);
    const float leftW = 236.0f;
    const float rightW = 340.0f;
    const float centerW = std::max(320.0f, totalW - leftW - rightW);

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(totalW, totalH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##Host", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(3);

    // -------------------- 1. HEADER BAR (64px) --------------------
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kHeaderBg);
    ImGui::BeginChild("##Header", ImVec2(totalW, headerH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
      ImDrawList *dl = ImGui::GetWindowDrawList();
      ImVec2 p = ImGui::GetWindowPos();
      dl->AddLine(ImVec2(p.x, p.y + headerH - 1), ImVec2(p.x + totalW, p.y + headerH - 1),
                  kEdgeU32);

      // Sage-green "E" brand badge + title matching editor/ui/style.css & Studio icon.
      ImVec2 badgeMin(p.x + 16.0f, p.y + 18.0f);
      ImVec2 badgeMax(p.x + 44.0f, p.y + 46.0f);
      dl->AddRectFilled(badgeMin, badgeMax, kAccentU32, 4.0f);
      ImVec2 eSz = fonts.heading->CalcTextSizeA(fonts.heading->FontSize, FLT_MAX, 0.0f, "E");
      dl->AddText(fonts.heading, fonts.heading->FontSize,
                  ImVec2(badgeMin.x + (28.0f - eSz.x) * 0.5f, badgeMin.y + (28.0f - eSz.y) * 0.5f),
                  ImGui::ColorConvertFloat4ToU32(kAccentText), "E");
      dl->AddText(fonts.body, fonts.body->FontSize, ImVec2(p.x + 54.0f, p.y + 15.0f), kTextU32,
                  "EveNGINE");
      dl->AddText(fonts.small, fonts.small->FontSize, ImVec2(p.x + 54.0f, p.y + 34.0f), kMutedU32,
                  "STUDIO 3D · DEV BUILD");
      dl->AddLine(ImVec2(p.x + 194.0f, p.y + 16.0f), ImVec2(p.x + 194.0f, p.y + 48.0f), kEdgeU32);

      // Project title + SAVED/UNSAVED badge.
      ImVec2 projClipMax(p.x + 372.0f, p.y + headerH - 6.0f);
      dl->PushClipRect(ImVec2(p.x + 204.0f, p.y + 8.0f), projClipMax, true);
      dl->AddText(fonts.body, fonts.body->FontSize, ImVec2(p.x + 206.0f, p.y + 15.0f), kTextU32,
                  proj.title.c_str());
      dl->AddText(fonts.small, fonts.small->FontSize, ImVec2(p.x + 206.0f, p.y + 35.0f),
                  proj.dirty ? kGoldU32 : kMutedU32, proj.dirty ? "UNSAVED" : "SAVED");
      dl->PopClipRect();

      // Header buttons.
      ImGui::SetCursorPos(ImVec2(382.0f, 17.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(7.0f, 0.0f));
      if (ImGui::Button("New", ImVec2(0, 30.0f))) {
        proj.createBlank();
        selKind = SelectionKind::Sector;
        selIndex = 0;
        drawPoints.clear();
        rebuildAtlasTexture();
        resetFlyCamera();
        needsCanvasFit = true;
        healthOk = true;
        healthText = "Ready to validate";
        status = "Created blank 3D project.";
      }
      ImGui::SameLine();
      if (ImGui::Button("Open", ImVec2(0, 30.0f)))
        triggerOpen();
      ImGui::SameLine();
      if (ImGui::Button("Save", ImVec2(0, 30.0f)))
        triggerSave();
      ImGui::SameLine();
      if (ImGui::Button("Save As", ImVec2(0, 30.0f)))
        triggerSaveAs();
      ImGui::SameLine();
      ImGui::BeginDisabled(!proj.canUndo());
      if (ImGui::Button("Undo", ImVec2(0, 30.0f))) {
        proj.undo();
        previewDirty = true;
        status = "Undid change.";
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(!proj.canRedo());
      if (ImGui::Button("Redo", ImVec2(0, 30.0f))) {
        proj.redo();
        previewDirty = true;
        status = "Redid change.";
      }
      ImGui::EndDisabled();

      // Right-aligned Validate + Playtest.
      float valW = ImGui::CalcTextSize("Validate").x + 22.0f;
      ImVec2 playTextSz = ImGui::CalcTextSize("Playtest");
      float triW = 8.0f, triGap = 6.0f;
      float playW = playTextSz.x + triW + triGap + 24.0f;
      float rightStart = std::max(770.0f, totalW - 18.0f - valW - 7.0f - playW);
      ImGui::SetCursorPos(ImVec2(rightStart, 17.0f));
      if (ImGui::Button("Validate", ImVec2(valW, 30.0f)))
        runValidate();
      ImGui::SameLine();
      {
        ImVec2 pbPos = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccent);
        ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
        bool playClicked = ImGui::Button("##PlaytestBtn", ImVec2(playW, 30.0f));
        ImGui::PopStyleColor(4);
        ImU32 darkInk = ImGui::ColorConvertFloat4ToU32(kAccentText);
        float contentW = triW + triGap + playTextSz.x;
        float startX = pbPos.x + (playW - contentW) * 0.5f;
        float midY = pbPos.y + 15.0f;
        dl->AddTriangleFilled(ImVec2(startX, midY - 4.5f), ImVec2(startX + triW, midY),
                              ImVec2(startX, midY + 4.5f), darkInk);
        dl->AddText(fonts.body, fonts.body->FontSize,
                    ImVec2(startX + triW + triGap, pbPos.y + (30.0f - fonts.body->FontSize) * 0.5f),
                    darkInk, "Playtest");
        if (playClicked)
          triggerPlaytest();
      }
      ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // -------------------- 2. PRIMARY NAVIGATION BAR (44px) --------------------
    ImGui::SetCursorPos(ImVec2(0.0f, headerH));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kNavBg);
    ImGui::BeginChild("##Nav", ImVec2(totalW, navH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
      ImDrawList *dl = ImGui::GetWindowDrawList();
      ImVec2 p = ImGui::GetWindowPos();
      dl->AddLine(ImVec2(p.x, p.y + navH - 1), ImVec2(p.x + totalW, p.y + navH - 1), kEdgeU32);

      ImGui::SetCursorPos(ImVec2(14.0f, 0.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 0.0f));
      if (navTabButton("Sector editor", activeTab == WorkspaceTab::SectorEditor, fonts))
        activeTab = WorkspaceTab::SectorEditor;
      ImGui::SameLine();
      if (navTabButton("3D Preview", activeTab == WorkspaceTab::Preview3D, fonts))
        activeTab = WorkspaceTab::Preview3D;
      ImGui::SameLine();
      if (navTabButton("Map setup", activeTab == WorkspaceTab::MapSetup, fonts))
        activeTab = WorkspaceTab::MapSetup;
      ImGui::SameLine();
      if (navTabButton("Premade assets", activeTab == WorkspaceTab::PremadeAssets, fonts))
        activeTab = WorkspaceTab::PremadeAssets;
      ImGui::PopStyleVar();

      char meta[128];
      std::snprintf(meta, sizeof(meta), "%zu MAPS  ·  %zu TILES  ·  %zu SPRITES",
                    proj.scenes.size(), proj.tileSources.size(), proj.spriteIds.size());
      ImVec2 metaSz = fonts.small->CalcTextSizeA(fonts.small->FontSize, FLT_MAX, 0.0f, meta);
      dl->AddText(
          fonts.small, fonts.small->FontSize,
          ImVec2(p.x + totalW - 18.0f - metaSz.x, p.y + (navH - fonts.small->FontSize) * 0.5f),
          kMutedU32, meta);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // -------------------- 3. MAIN 3-COLUMN REGION --------------------
    float mainTop = headerH + navH;

    // ============ LEFT SIDEBAR (236px) ============
    ImGui::SetCursorPos(ImVec2(0.0f, mainTop));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 5.0f));
    ImGui::BeginChild("##LeftSidebar", ImVec2(leftW, mainH), false,
                      ImGuiWindowFlags_AlwaysUseWindowPadding);
    {
      // MAPS section header + [+] button.
      float leftEdgeX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
      drawSectionHeader(fonts, "MAPS");
      ImGui::SameLine();
      ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 6.0f, leftEdgeX - 24.0f));
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 3.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 1.0f));
      if (ImGui::Button("+##AddMap", ImVec2(24.0f, 19.0f))) {
        int n = int(proj.scenes.size()) + 1;
        proj.addScene3D("map-" + std::to_string(n), "Sector Map " + std::to_string(n));
        selKind = SelectionKind::Sector;
        selIndex = 0;
        drawPoints.clear();
        resetFlyCamera();
        needsCanvasFit = true;
        status = "Added 3D map.";
      }
      ImGui::PopStyleVar();
      ImGui::Dummy(ImVec2(0.0f, 2.0f));

      for (int i = 0; i < int(proj.scenes.size()); ++i) {
        const auto &m = proj.scenes[size_t(i)];
        std::string sub;
        if (m.isSector3D)
          sub = std::to_string(m.sectorMap.sectors.size()) + " sectors · " +
                std::to_string(m.objects.size()) + " objects";
        else
          sub = "2D tile map";
        if (m.id == proj.startScene)
          sub += " · START";
        std::string cardId = "map_" + std::to_string(i);
        if (mapRowCard(cardId.c_str(), m.title, sub, proj.activeScene == i, fonts)) {
          proj.activeScene = i;
          selKind = SelectionKind::Sector;
          selIndex = 0;
          drawPoints.clear();
          resetFlyCamera();
          needsCanvasFit = true;
        }
      }

      if (sc && sc->isSector3D) {
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        drawSectionHeader(fonts, "SECTORS");
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        for (int i = 0; i < int(sc->sectorMap.sectors.size()); ++i) {
          const auto &sec = sc->sectorMap.sectors[size_t(i)];
          std::string t = "#" + std::to_string(i) + " " + (sec.id.empty() ? "sector" : sec.id);
          std::string sub = "Floor " + std::to_string(int(sec.floor)) + " · Ceil " +
                            std::to_string(int(sec.ceiling)) + " · " +
                            std::to_string(int(std::lround(sec.light * 100.0f))) + "%";
          bool sel = selKind == SelectionKind::Sector && selIndex == i;
          std::string cardId = "sec_" + std::to_string(i);
          if (mapRowCard(cardId.c_str(), t, sub, sel, fonts)) {
            selKind = SelectionKind::Sector;
            selIndex = i;
          }
        }

        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        drawSectionHeader(fonts, "2D OBJECTS");
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        if (sc->objects.empty()) {
          ImGui::PushFont(fonts.small);
          ImGui::TextColored(kMuted, "None placed on this map.");
          ImGui::PopFont();
        }
        for (int i = 0; i < int(sc->objects.size()); ++i) {
          const auto &o = sc->objects[size_t(i)];
          std::string sub =
              o.kind + " · " + std::to_string(int(o.x)) + ", " + std::to_string(int(o.y));
          bool sel = selKind == SelectionKind::Object && selIndex == i;
          std::string cardId = "obj_" + std::to_string(i);
          if (mapRowCard(cardId.c_str(), o.id, sub, sel, fonts)) {
            selKind = SelectionKind::Object;
            selIndex = i;
          }
        }
      }

      // TILE PALETTE (4-column grid of real pixel-art swatches from atlasTex).
      ImGui::Dummy(ImVec2(0.0f, 10.0f));
      float palEdgeX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
      drawSectionHeader(fonts, "TILE PALETTE");
      ImGui::SameLine();
      ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 6.0f, palEdgeX - 24.0f));
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 3.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 1.0f));
      if (ImGui::Button("+##BrowsePremade", ImVec2(24.0f, 19.0f)))
        activeTab = WorkspaceTab::PremadeAssets;
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Browse premade 3D assets");
      ImGui::PopStyleVar();
      ImGui::Dummy(ImVec2(0.0f, 2.0f));
      if (atlasTex && !proj.tileSources.empty()) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.5f, 7.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
        for (int i = 0; i < int(proj.tileSources.size()); ++i) {
          if (i % 4 != 0)
            ImGui::SameLine();
          const auto &r = proj.tileSources[size_t(i)];
          ImVec2 uv0(r.x / proj.atlas.width, r.y / proj.atlas.height);
          ImVec2 uv1((r.x + r.w) / proj.atlas.width, (r.y + r.h) / proj.atlas.height);
          bool sel = activeTile == i;
          if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, kActive);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kActive);
            ImGui::PushStyleColor(ImGuiCol_Border, kActiveBorder);
          }
          ImGui::PushID(i);
          if (ImGui::ImageButton("##tile", reinterpret_cast<ImTextureID>(atlasTex),
                                 ImVec2(28.0f, 28.0f), uv0, uv1)) {
            activeTile = i;
            status = "Selected tile: " + (i < int(proj.tileNames.size()) ? proj.tileNames[size_t(i)]
                                                                         : std::to_string(i));
          }
          if (ImGui::IsItemHovered() && i < int(proj.tileNames.size()))
            ImGui::SetTooltip("%d: %s", i, proj.tileNames[size_t(i)].c_str());
          ImGui::PopID();
          if (sel)
            ImGui::PopStyleColor(3);
        }
        ImGui::PopStyleVar(2);
      }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    // 1px right border on left sidebar.
    ImGui::GetWindowDrawList()->AddLine(ImVec2(leftW - 1, mainTop),
                                        ImVec2(leftW - 1, mainTop + mainH), kEdgeU32);

    // ============ CENTER WORKSPACE ============
    ImGui::SetCursorPos(ImVec2(leftW, mainTop));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kWorkspaceBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##CenterWorkspace", ImVec2(centerW, mainH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
      if (activeTab == WorkspaceTab::SectorEditor) {
        if (!sc || !sc->isSector3D) {
          ImGui::SetCursorPos(ImVec2(24.0f, 24.0f));
          ImGui::TextWrapped(
              "This scene is a 2D tile map. Select a 3D map on the left or click '+' in MAPS "
              "to create a 3D sector map.");
        } else {
          auto &map = sc->sectorMap;
          const float toolsH = 46.0f;
          const float subBarH = (tool == Tool::PlaceObject) ? 38.0f : 0.0f;
          const float cFootH = 28.0f;
          const float canvasH = std::max(100.0f, mainH - toolsH - subBarH - cFootH);

          // Tools bar.
          ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelBg);
          ImGui::BeginChild("##ToolsBar", ImVec2(centerW, toolsH), false,
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
          {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            ImVec2 tp = ImGui::GetWindowPos();
            dl->AddLine(ImVec2(tp.x, tp.y + toolsH - 1), ImVec2(tp.x + centerW, tp.y + toolsH - 1),
                        kEdgeU32);

            ImGui::SetCursorPos(ImVec2(12.0f, 9.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 5.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(5.0f, 0.0f));
            if (toggleButton("Select", tool == Tool::Select, ImVec2(0, 28.0f))) {
              tool = Tool::Select;
              drawPoints.clear();
            }
            ImGui::SameLine();
            if (toggleButton("Draw sector", tool == Tool::DrawSector, ImVec2(0, 28.0f))) {
              tool = Tool::DrawSector;
              drawPoints.clear();
            }
            ImGui::SameLine();
            if (toggleButton("Split wall", tool == Tool::SplitWall, ImVec2(0, 28.0f))) {
              tool = Tool::SplitWall;
              drawPoints.clear();
            }
            ImGui::SameLine();
            if (toggleButton("Object", tool == Tool::PlaceObject, ImVec2(0, 28.0f))) {
              tool = Tool::PlaceObject;
              drawPoints.clear();
            }
            ImGui::SameLine();
            if (toggleButton("Spawn", tool == Tool::SetSpawn, ImVec2(0, 28.0f))) {
              tool = Tool::SetSpawn;
              drawPoints.clear();
            }

            // Right-side Grid, Snap, Zoom & Fit controls.
            float checkPad = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
            float spacing = ImGui::GetStyle().ItemSpacing.x;
            float zoomTextW = ImGui::CalcTextSize("100%").x;
            float rightControlsW = (checkPad + ImGui::CalcTextSize("Grid").x) + spacing +
                                   (checkPad + ImGui::CalcTextSize("Snap").x) + spacing + 60.0f +
                                   spacing + 24.0f + spacing + zoomTextW + spacing + 24.0f +
                                   spacing + 34.0f;
            ImGui::SameLine();
            ImGui::SetCursorPosX(
                std::max(ImGui::GetCursorPosX() + 8.0f, centerW - 12.0f - rightControlsW));
            ImGui::Checkbox("Grid", &showGrid);
            ImGui::SameLine();
            ImGui::Checkbox("Snap", &snapToGrid);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(60.0f);
            const char *gridLabels[] = {"8 px", "16 px", "32 px"};
            int gridIdx = gridStep == 8 ? 0 : gridStep == 32 ? 2 : 1;
            if (ImGui::Combo("##GridStep", &gridIdx, gridLabels, 3))
              gridStep = gridIdx == 0 ? 8 : gridIdx == 2 ? 32 : 16;
            ImGui::SameLine();
            if (ImGui::Button("-##ZoomOut", ImVec2(24.0f, 26.0f)))
              zoom = std::clamp(zoom / 1.25f, 0.35f, 8.0f);
            ImGui::SameLine();
            ImGui::TextColored(kMuted, "%3.0f%%", zoom * 100.0f);
            ImGui::SameLine();
            if (ImGui::Button("+##ZoomIn", ImVec2(24.0f, 26.0f)))
              zoom = std::clamp(zoom * 1.25f, 0.35f, 8.0f);
            ImGui::SameLine();
            if (ImGui::Button("Fit", ImVec2(34.0f, 26.0f)))
              needsCanvasFit = true;

            ImGui::PopStyleVar(2);
          }
          ImGui::EndChild();
          ImGui::PopStyleColor();

          // Optional PlaceObject sub-bar (like #regionTools in index.html).
          if (subBarH > 0.0f) {
            ImGui::SetCursorPos(ImVec2(0.0f, toolsH));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, kNavBg);
            ImGui::BeginChild("##ObjSubBar", ImVec2(centerW, subBarH), false,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            {
              ImDrawList *dl = ImGui::GetWindowDrawList();
              ImVec2 sp = ImGui::GetWindowPos();
              dl->AddLine(ImVec2(sp.x, sp.y + subBarH - 1),
                          ImVec2(sp.x + centerW, sp.y + subBarH - 1), kEdgeU32);
              ImGui::SetCursorPos(ImVec2(12.0f, 6.0f));
              ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
              ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 0.0f));
              ImGui::TextColored(kGold, "Place 2D object:");
              ImGui::SameLine();
              ImGui::SetNextItemWidth(120.0f);
              ImGui::Combo("##ObjKind", &placeKindIdx, placeKinds, 7);
              if (!proj.spriteIds.empty()) {
                ImGui::SameLine();
                placeSpriteIdx = std::clamp(placeSpriteIdx, 0, int(proj.spriteIds.size()) - 1);
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::BeginCombo("##ObjSprite",
                                      proj.spriteIds[size_t(placeSpriteIdx)].c_str())) {
                  for (int i = 0; i < int(proj.spriteIds.size()); ++i) {
                    if (ImGui::Selectable(proj.spriteIds[size_t(i)].c_str(), placeSpriteIdx == i))
                      placeSpriteIdx = i;
                  }
                  ImGui::EndCombo();
                }
              }
              ImGui::PopStyleVar(2);
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
          }

          // 2D Vector Sector Canvas.
          ImGui::SetCursorPos(ImVec2(0.0f, toolsH + subBarH));
          ImVec2 canvasPos = ImGui::GetCursorScreenPos();
          ImVec2 canvasSize(centerW, canvasH);
          ImGui::InvisibleButton("##SectorCanvas", canvasSize,
                                 ImGuiButtonFlags_MouseButtonLeft |
                                     ImGuiButtonFlags_MouseButtonRight |
                                     ImGuiButtonFlags_MouseButtonMiddle);
          bool hovered = ImGui::IsItemHovered();
          canvasHasHover = hovered;
          ImDrawList *dl = ImGui::GetWindowDrawList();
          dl->PushClipRect(canvasPos,
                           ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), true);
          // Deep slate gradient matching radial-gradient(#22333b, #111820).
          dl->AddRectFilledMultiColor(
              canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
              IM_COL32(0x18, 0x24, 0x2b, 255), IM_COL32(0x18, 0x24, 0x2b, 255),
              IM_COL32(0x10, 0x17, 0x20, 255), IM_COL32(0x10, 0x17, 0x20, 255));

          if (needsCanvasFit && canvasSize.x > 64.0f && canvasSize.y > 64.0f) {
            float minX = 0.0f, minY = 0.0f, maxX = 160.0f, maxY = 160.0f;
            if (!map.vertices.empty()) {
              minX = maxX = map.vertices[0].x;
              minY = maxY = map.vertices[0].y;
              for (const auto &v : map.vertices) {
                minX = std::min(minX, v.x);
                minY = std::min(minY, v.y);
                maxX = std::max(maxX, v.x);
                maxY = std::max(maxY, v.y);
              }
            }
            float fitW = std::max(32.0f, maxX - minX);
            float fitH = std::max(32.0f, maxY - minY);
            zoom = std::clamp(
                std::min((canvasSize.x - 96.0f) / fitW, (canvasSize.y - 96.0f) / fitH), 0.5f, 3.0f);
            pan.x = canvasSize.x * 0.5f - 0.5f * (minX + maxX) * zoom;
            pan.y = canvasSize.y * 0.5f - 0.5f * (minY + maxY) * zoom;
            needsCanvasFit = false;
          }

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

          if (hovered) {
            canvasHoverWorld = snapPt(toWorld(io.MousePos));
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

          if (showGrid) {
            float stepPx = gridStep * zoom;
            if (stepPx >= 6.0f) {
              float startX = std::fmod(pan.x, stepPx);
              if (startX < 0.0f)
                startX += stepPx;
              float startY = std::fmod(pan.y, stepPx);
              if (startY < 0.0f)
                startY += stepPx;
              for (float x = startX; x < canvasSize.x; x += stepPx)
                dl->AddLine(ImVec2(canvasPos.x + x, canvasPos.y),
                            ImVec2(canvasPos.x + x, canvasPos.y + canvasSize.y),
                            IM_COL32(0x22, 0x30, 0x3b, 255));
              for (float y = startY; y < canvasSize.y; y += stepPx)
                dl->AddLine(ImVec2(canvasPos.x, canvasPos.y + y),
                            ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + y),
                            IM_COL32(0x22, 0x30, 0x3b, 255));
            }
          }

          // Triangulated sectors.
          for (int si = 0; si < int(map.sectors.size()); ++si) {
            const auto &sec = map.sectors[size_t(si)];
            bool sel = selKind == SelectionKind::Sector && selIndex == si;
            float l = std::clamp(sec.light, 0.2f, 1.0f);
            ImU32 fill = sel ? IM_COL32(0x30, 0x48, 0x37, 165)
                             : IM_COL32(uint8_t(36 + 44 * l), uint8_t(52 + 50 * l),
                                        uint8_t(62 + 46 * l), 100);
            for (size_t i = 0; i + 2 < sec.triangles.size(); i += 3) {
              ImVec2 p0 = toScreen(map.vertices[size_t(sec.triangles[i])]);
              ImVec2 p1 = toScreen(map.vertices[size_t(sec.triangles[i + 1])]);
              ImVec2 p2 = toScreen(map.vertices[size_t(sec.triangles[i + 2])]);
              dl->AddTriangleFilled(p0, p1, p2, fill);
            }
          }

          // Walls: solid #dbe5df, portals #b8d6ac, selected #e9c88a.
          for (int wi = 0; wi < int(map.walls.size()); ++wi) {
            const auto &w = map.walls[size_t(wi)];
            ImVec2 a = toScreen(map.vertices[size_t(w.a)]);
            ImVec2 b = toScreen(map.vertices[size_t(w.b)]);
            bool sel = selKind == SelectionKind::Wall && selIndex == wi;
            ImU32 col = sel ? kGoldU32 : (w.back >= 0 ? kAccentU32 : kTextU32);
            float thick = sel ? 3.5f : (w.back >= 0 ? 1.8f : 2.5f);
            dl->AddLine(a, b, col, thick);
          }

          // Vertices.
          for (int vi = 0; vi < int(map.vertices.size()); ++vi) {
            ImVec2 p = toScreen(map.vertices[size_t(vi)]);
            bool sel = selKind == SelectionKind::Vertex && selIndex == vi;
            dl->AddRectFilled(ImVec2(p.x - 3.5f, p.y - 3.5f), ImVec2(p.x + 3.5f, p.y + 3.5f),
                              sel ? kGoldU32 : kMutedU32);
            dl->AddRect(ImVec2(p.x - 3.5f, p.y - 3.5f), ImVec2(p.x + 3.5f, p.y + 3.5f),
                        sel ? kGoldU32 : kTextU32);
          }

          // Spawn & preview camera marker.
          {
            ImVec2 sp = toScreen(sc->spawn);
            dl->AddCircleFilled(sp, 5.5f, kAccentU32);
            dl->AddText(fonts.small, fonts.small->FontSize, ImVec2(sp.x + 8.0f, sp.y - 17.0f),
                        kAccentU32, "Spawn");
            if (freeFly) {
              ImVec2 cp = toScreen({flyCam.position.x, flyCam.position.y});
              ImVec2 dir(std::cos(flyCam.yaw) * 16.0f, std::sin(flyCam.yaw) * 16.0f);
              dl->AddCircle(cp, 4.5f, kGoldU32, 12, 2.0f);
              dl->AddLine(cp, ImVec2(cp.x + dir.x, cp.y + dir.y), kGoldU32, 2.0f);
            }
          }

          // 2D objects.
          for (int oi = 0; oi < int(sc->objects.size()); ++oi) {
            const auto &o = sc->objects[size_t(oi)];
            ImVec2 op = toScreen({o.x + 8.0f, o.y + 8.0f});
            bool sel = selKind == SelectionKind::Object && selIndex == oi;
            dl->AddCircleFilled(op, sel ? 6.0f : 4.5f,
                                sel ? kGoldU32 : IM_COL32(0xe2, 0x9b, 0x94, 255));
            dl->AddText(fonts.small, fonts.small->FontSize, ImVec2(op.x + 7.0f, op.y - 6.0f),
                        sel ? kGoldU32 : kTextU32, o.id.c_str());
          }

          // In-progress DrawSector polygon.
          if (tool == Tool::DrawSector && !drawPoints.empty()) {
            for (size_t i = 0; i + 1 < drawPoints.size(); ++i)
              dl->AddLine(toScreen(drawPoints[i]), toScreen(drawPoints[i + 1]), kAccentU32, 2.5f);
            if (hovered) {
              lota::Vec2 cur = snapPt(toWorld(io.MousePos));
              dl->AddLine(toScreen(drawPoints.back()), toScreen(cur),
                          IM_COL32(0xb8, 0xd6, 0xac, 170), 1.8f);
            }
            for (const auto &pt : drawPoints)
              dl->AddCircleFilled(toScreen(pt), 4.0f, kAccentU32);
          }

          // Canvas click & drag handling.
          if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            lota::Vec2 wRaw = toWorld(io.MousePos);
            lota::Vec2 wSnap = snapPt(wRaw);
            float pickRadius = 8.0f / zoom;

            if (tool == Tool::DrawSector) {
              for (const auto &v : map.vertices) {
                if (std::hypot(v.x - wRaw.x, v.y - wRaw.y) <= pickRadius) {
                  wSnap = v;
                  break;
                }
              }
              if (drawPoints.size() >= 3 &&
                  std::hypot(drawPoints[0].x - wSnap.x, drawPoints[0].y - wSnap.y) <= pickRadius) {
                int created = proj.addSectorPolygon(drawPoints, 0, 64, activeTile, activeTile);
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
                float d =
                    distPointSegment(wRaw, map.vertices[size_t(w.a)], map.vertices[size_t(w.b)]);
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
              std::string spr =
                  proj.spriteIds.empty() ? "" : proj.spriteIds[size_t(placeSpriteIdx)];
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
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                draggingObject < int(sc->objects.size())) {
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
              int created = proj.addSectorPolygon(drawPoints, 0, 64, activeTile, activeTile);
              drawPoints.clear();
              if (created >= 0) {
                selKind = SelectionKind::Sector;
                selIndex = created;
                previewDirty = true;
              }
            }
          }
          dl->PopClipRect();

          // Canvas footer (28px).
          ImGui::SetCursorPos(ImVec2(0.0f, toolsH + subBarH + canvasH));
          ImGui::PushStyleColor(ImGuiCol_ChildBg, kWorkspaceBg);
          ImGui::BeginChild("##CanvasFooter", ImVec2(centerW, cFootH), false,
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
          {
            ImDrawList *fdl = ImGui::GetWindowDrawList();
            ImVec2 fp = ImGui::GetWindowPos();
            fdl->AddLine(fp, ImVec2(fp.x + centerW, fp.y), kEdgeU32);
            char leftInfo[128];
            if (tool == Tool::DrawSector && !drawPoints.empty()) {
              std::snprintf(leftInfo, sizeof(leftInfo),
                            "Drawing sector (%zu pts) — click start or Enter to close",
                            drawPoints.size());
            } else if (canvasHasHover) {
              std::snprintf(leftInfo, sizeof(leftInfo),
                            "X %d · Y %d    %zu sectors · %zu walls · %zu objects",
                            int(canvasHoverWorld.x), int(canvasHoverWorld.y), map.sectors.size(),
                            map.walls.size(), sc->objects.size());
            } else {
              std::snprintf(leftInfo, sizeof(leftInfo),
                            "Ready    %zu sectors · %zu walls · %zu objects", map.sectors.size(),
                            map.walls.size(), sc->objects.size());
            }
            fdl->AddText(fonts.small, fonts.small->FontSize,
                         ImVec2(fp.x + 13.0f, fp.y + (cFootH - fonts.small->FontSize) * 0.5f),
                         kMutedU32, leftInfo);
            ImVec2 stSz =
                fonts.small->CalcTextSizeA(fonts.small->FontSize, FLT_MAX, 0.0f, status.c_str());
            fdl->AddText(fonts.small, fonts.small->FontSize,
                         ImVec2(fp.x + centerW - 13.0f - stSz.x,
                                fp.y + (cFootH - fonts.small->FontSize) * 0.5f),
                         kMutedU32, status.c_str());
          }
          ImGui::EndChild();
          ImGui::PopStyleColor();
        }
      } else if (activeTab == WorkspaceTab::Preview3D) {
        const float toolsH = 46.0f;
        const float cFootH = 28.0f;
        const float viewH = std::max(100.0f, mainH - toolsH - cFootH);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelBg);
        ImGui::BeginChild("##PreviewTools", ImVec2(centerW, toolsH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
          ImDrawList *dl = ImGui::GetWindowDrawList();
          ImVec2 tp = ImGui::GetWindowPos();
          dl->AddLine(ImVec2(tp.x, tp.y + toolsH - 1), ImVec2(tp.x + centerW, tp.y + toolsH - 1),
                      kEdgeU32);
          ImGui::SetCursorPos(ImVec2(14.0f, 10.0f));
          ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 0.0f));
          ImGui::Checkbox("Free-fly camera", &freeFly);
          ImGui::SameLine();
          if (ImGui::Button("Reset camera", ImVec2(0, 26.0f)))
            resetFlyCamera();
          ImGui::SameLine();
          ImGui::TextColored(kMuted, "  Mode: %s  ·  Drag to look · WASD / Q / E to fly",
                             sc && sc->isSector3D ? sc->sectorMap.camera.mode.c_str() : "none");
          ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SetCursorPos(ImVec2(0.0f, toolsH));
        if (previewTex) {
          float pad = 28.0f;
          float maxW = std::max(160.0f, centerW - pad * 2.0f);
          float maxH = std::max(96.0f, viewH - pad * 2.0f);
          float drawW = maxW;
          float drawH = drawW * (float(lota::Height) / float(lota::Width));
          if (drawH > maxH) {
            drawH = maxH;
            drawW = drawH * (float(lota::Width) / float(lota::Height));
          }
          ImGui::SetCursorPos(ImVec2((centerW - drawW) * 0.5f, toolsH + (viewH - drawH) * 0.5f));
          ImVec2 pvPos = ImGui::GetCursorScreenPos();
          ImGui::Image(reinterpret_cast<ImTextureID>(previewTex), ImVec2(drawW, drawH));
          handleFlyInput(ImGui::IsItemHovered());
          ImGui::GetWindowDrawList()->AddRect(pvPos, ImVec2(pvPos.x + drawW, pvPos.y + drawH),
                                              kEdgeU32);
        }

        ImGui::SetCursorPos(ImVec2(0.0f, toolsH + viewH));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, kWorkspaceBg);
        ImGui::BeginChild("##PreviewFooter", ImVec2(centerW, cFootH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
          ImDrawList *fdl = ImGui::GetWindowDrawList();
          ImVec2 fp = ImGui::GetWindowPos();
          fdl->AddLine(fp, ImVec2(fp.x + centerW, fp.y), kEdgeU32);
          char camInfo[128];
          std::snprintf(camInfo, sizeof(camInfo), "Cam X %.0f · Y %.0f · Z %.0f  |  Yaw %.0f°",
                        activeCam.position.x, activeCam.position.y, activeCam.position.z,
                        activeCam.yaw * 180.0f / Pi);
          fdl->AddText(fonts.small, fonts.small->FontSize,
                       ImVec2(fp.x + 13.0f, fp.y + (cFootH - fonts.small->FontSize) * 0.5f),
                       kMutedU32, camInfo);
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
      } else if (activeTab == WorkspaceTab::MapSetup) {
        // Map setup tab (.featureWorkspace with .setupSection cards).
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26.0f, 24.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 10.0f));
        ImGui::BeginChild("##MapSetupScroll", ImVec2(centerW, mainH), false,
                          ImGuiWindowFlags_AlwaysUseWindowPadding);
        if (!sc) {
          ImGui::TextColored(kMuted, "No map selected.");
        } else {
          ImGui::PushFont(fonts.heading);
          ImGui::TextColored(kText, "Map setup");
          ImGui::PopFont();
          ImGui::TextColored(kMuted, "Configure the active map, camera, atmosphere and physics.");
          ImGui::Dummy(ImVec2(0.0f, 8.0f));

          auto beginCard = [&](const char *cardId, const char *heading, float cardH) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
            ImGui::BeginChild(cardId, ImVec2(std::min(760.0f, centerW - 52.0f), cardH), true,
                              ImGuiWindowFlags_AlwaysUseWindowPadding);
            ImGui::TextColored(kAccent, "%s", heading);
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
          };
          auto endCard = []() {
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0.0f, 8.0f));
          };

          // Card 1: Map & Spawn.
          beginCard("##CardMap", "Map & spawn", 218.0f);
          {
            char tBuf[128];
            std::snprintf(tBuf, sizeof(tBuf), "%s", sc->title.c_str());
            beginField(fonts, "Map title");
            if (ImGui::InputText("##MapTitle", tBuf, sizeof(tBuf))) {
              sc->title = tBuf;
              proj.dirty = true;
            }
            endField();

            float sp[2] = {sc->spawn.x, sc->spawn.y};
            beginField(fonts, "Player spawn (X, Y)");
            if (ImGui::DragFloat2("##SpawnXY", sp, 1.0f, 0.0f, 4096.0f)) {
              sc->spawn = {sp[0], sp[1]};
              proj.dirty = true;
              resetFlyCamera();
            }
            endField();

            if (toggleButton(proj.startScene == sc->id ? "Starting map" : "Use as starting map",
                             proj.startScene == sc->id)) {
              proj.startScene = sc->id;
              proj.dirty = true;
              status = "Starting map set to " + sc->title;
            }
          }
          endCard();

          if (sc->isSector3D) {
            auto &map = sc->sectorMap;
            // Card 2: Camera.
            float camH = map.camera.mode == "first_person" ? 172.0f
                         : map.camera.mode == "third_person"
                             ? 304.0f
                             : (map.camera.trackPlayer ? 196.0f : 300.0f);
            beginCard("##CardCam", "Camera", camH);
            {
              auto &cam = map.camera;
              const char *modes[] = {"first_person", "third_person", "fixed"};
              int modeIdx = cam.mode == "third_person" ? 1 : cam.mode == "fixed" ? 2 : 0;
              beginField(fonts, "Camera mode");
              if (ImGui::Combo("##CamMode", &modeIdx, modes, 3)) {
                cam.mode = modes[modeIdx];
                proj.dirty = true;
                previewDirty = true;
              }
              endField();

              if (cam.mode == "first_person" || cam.mode == "third_person") {
                if (ImGui::Checkbox("Mouse-look enabled", &cam.mouseLook))
                  proj.dirty = true;
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(
                    kMuted, "When enabled, A / D strafe; when disabled, A / D turn the camera.");
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 3.0f));
              }
              if (cam.mode == "third_person") {
                beginField(fonts, "Follow distance");
                if (ImGui::DragFloat("##FollowDist", &cam.distance, 1.0f, 16.0f, 180.0f)) {
                  proj.dirty = true;
                  previewDirty = true;
                }
                endField();
                beginField(fonts, "Camera height");
                if (ImGui::DragFloat("##CamH", &cam.height, 1.0f, 8.0f, 160.0f)) {
                  proj.dirty = true;
                  previewDirty = true;
                }
                endField();
                beginField(fonts, "Pitch (degrees)");
                float pitchDeg = cam.pitch * 180.0f / Pi;
                if (ImGui::SliderFloat("##CamPitch", &pitchDeg, -65.0f, 45.0f)) {
                  cam.pitch = pitchDeg * Pi / 180.0f;
                  proj.dirty = true;
                  previewDirty = true;
                }
                endField();
              } else if (cam.mode == "fixed") {
                beginField(fonts, "Fixed camera XYZ");
                float p[3] = {cam.position.x, cam.position.y, cam.position.z};
                if (ImGui::DragFloat3("##CamXYZ", p, 2.0f)) {
                  cam.position = {p[0], p[1], p[2]};
                  proj.dirty = true;
                  previewDirty = true;
                }
                endField();
                if (ImGui::Checkbox("Track player", &cam.trackPlayer)) {
                  proj.dirty = true;
                  previewDirty = true;
                }
                if (!cam.trackPlayer) {
                  beginField(fonts, "Yaw (degrees)");
                  float yawDeg = cam.yaw * 180.0f / Pi;
                  if (ImGui::SliderFloat("##FixedYaw", &yawDeg, -180.0f, 180.0f)) {
                    cam.yaw = yawDeg * Pi / 180.0f;
                    proj.dirty = true;
                    previewDirty = true;
                  }
                  endField();
                  beginField(fonts, "Pitch (degrees)");
                  float pitchDeg = cam.pitch * 180.0f / Pi;
                  if (ImGui::SliderFloat("##FixedPitch", &pitchDeg, -75.0f, 75.0f)) {
                    cam.pitch = pitchDeg * Pi / 180.0f;
                    proj.dirty = true;
                    previewDirty = true;
                  }
                  endField();
                }
              }
            }
            endCard();

            // Card 3: Atmosphere & lighting.
            beginCard("##CardAtmos", "Atmosphere & lighting", 216.0f);
            {
              if (colorEditHex("Sky colour", map.skyColor, fonts)) {
                proj.dirty = true;
                previewDirty = true;
              }
              if (colorEditHex("Fog colour", map.fogColor, fonts)) {
                proj.dirty = true;
                previewDirty = true;
              }
              beginField(fonts, "Fog distance");
              if (ImGui::SliderFloat("##FogDist", &map.fogDistance, 48.0f, 1024.0f)) {
                proj.dirty = true;
                previewDirty = true;
              }
              endField();
            }
            endCard();

            // Card 4: Movement & physics.
            beginCard("##CardPhys", "Movement & physics", 162.0f);
            {
              beginField(fonts, "Stair step height (pixels)");
              if (ImGui::DragFloat("##StepH", &map.stepHeight, 0.5f, 0.0f, 32.0f))
                proj.dirty = true;
              endField();
              beginField(fonts, "Gravity (pixels/sec^2)");
              if (ImGui::DragFloat("##Grav", &map.gravity, 10.0f, 100.0f, 2000.0f))
                proj.dirty = true;
              endField();
            }
            endCard();
          }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
      } else if (activeTab == WorkspaceTab::PremadeAssets) {
        // Premade 3D asset library browser (24 seamless wall/floor tiles + 16 2D billboards).
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 22.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));
        ImGui::BeginChild("##PremadeScroll", ImVec2(centerW, mainH), false,
                          ImGuiWindowFlags_AlwaysUseWindowPadding);
        {
          float availRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
          ImGui::PushFont(fonts.heading);
          ImGui::TextColored(kText, "Premade 3D assets");
          ImGui::PopFont();
          ImGui::SameLine();
          const char *importLabel =
              premadePackFilter.empty() ? "Import all 40" : "Import this pack";
          ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 5.0f));
          float impW = ImGui::CalcTextSize(importLabel).x + 22.0f;
          ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 12.0f, availRight - impW));
          if (toggleButton(importLabel, true, ImVec2(impW, 26.0f))) {
            int added = proj.importPremadePack(premadePackFilter);
            if (added > 0) {
              rebuildAtlasTexture();
              previewDirty = true;
              status = "Imported " + std::to_string(added) + " premade 3D asset(s).";
            } else {
              status = "All assets in this pack are already in your project.";
            }
          }
          ImGui::PopStyleVar();
          ImGui::TextColored(
              kMuted, "24 wall & floor textures and 16 2D billboard sprites built for Studio 3D. "
                      "Add individual assets or an entire pack into your open project.");
          ImGui::Dummy(ImVec2(0.0f, 4.0f));

          struct PackFilter {
            const char *id;
            const char *label;
          };
          static const PackFilter filters[] = {
              {"", "All (40)"},
              {"castle", "Castle & Dungeon"},
              {"tech", "Tech & Industrial"},
              {"outdoors", "Outdoors & Natural"},
              {"characters", "Characters"},
              {"props", "Props & Scenery"},
              {"interactive", "Interactive"},
          };
          ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 5.0f));
          ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
          for (int fi = 0; fi < 7; ++fi) {
            if (fi > 0) {
              float btnW = ImGui::CalcTextSize(filters[fi].label).x + 20.0f;
              if (ImGui::GetCursorPosX() + btnW <= availRight)
                ImGui::SameLine();
            }
            if (toggleButton(filters[fi].label, premadePackFilter == filters[fi].id,
                             ImVec2(0, 26.0f))) {
              premadePackFilter = filters[fi].id;
            }
          }
          ImGui::PopStyleVar(2);
          ImGui::Dummy(ImVec2(0.0f, 6.0f));

          const auto &allAssets = lota::studio3d::premadeAssets3D();
          const float cardW = 148.0f;
          const float cardH = 166.0f;
          const float gap = 10.0f;
          float regionW = std::max(cardW, ImGui::GetContentRegionAvail().x);
          int cols = std::max(1, int((regionW + gap) / (cardW + gap)));
          int col = 0;

          for (size_t i = 0; i < allAssets.size(); ++i) {
            const auto &a = allAssets[i];
            if (!premadePackFilter.empty() && a.pack != premadePackFilter)
              continue;
            if (col > 0)
              ImGui::SameLine(0.0f, gap);

            bool imported = proj.hasPremadeAsset(a.id);
            ImGui::PushID(int(i));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
            ImGui::PushStyleColor(ImGuiCol_Border, imported ? kActiveBorder : kEdge);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
            ImGui::BeginChild("##PremadeCard", ImVec2(cardW, cardH), true,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                  ImGuiWindowFlags_AlwaysUseWindowPadding);
            {
              // 64x64 crisp pixel-art preview centered in card.
              ImVec2 previewPos = ImGui::GetCursorScreenPos();
              float boxX = previewPos.x + (cardW - 20.0f - 64.0f) * 0.5f;
              ImDrawList *cdl = ImGui::GetWindowDrawList();
              cdl->AddRectFilled(ImVec2(boxX - 4.0f, previewPos.y),
                                 ImVec2(boxX + 68.0f, previewPos.y + 72.0f),
                                 IM_COL32(0x10, 0x17, 0x20, 255), 3.0f);
              cdl->AddRect(ImVec2(boxX - 4.0f, previewPos.y),
                           ImVec2(boxX + 68.0f, previewPos.y + 72.0f), kEdgeU32, 3.0f);
              if (premadeAtlasTex && i < premadeRects.size() && premadeAtlasW > 0 &&
                  premadeAtlasH > 0) {
                const auto &r = premadeRects[i];
                ImVec2 uv0(r.x / float(premadeAtlasW), r.y / float(premadeAtlasH));
                ImVec2 uv1((r.x + r.w) / float(premadeAtlasW), (r.y + r.h) / float(premadeAtlasH));
                ImGui::SetCursorPos(ImVec2((cardW - 64.0f) * 0.5f, 14.0f));
                ImGui::Image(reinterpret_cast<ImTextureID>(premadeAtlasTex), ImVec2(64.0f, 64.0f),
                             uv0, uv1);
              }
              ImGui::SetCursorPos(ImVec2(10.0f, 88.0f));
              ImGui::TextColored(kText, "%s", a.name.c_str());
              ImGui::SetCursorPos(ImVec2(10.0f, 106.0f));
              ImGui::PushFont(fonts.small);
              ImGui::TextColored(kMuted, "%s", a.isTile ? "Wall / Floor tile" : "2D Billboard");
              ImGui::PopFont();

              ImGui::SetCursorPos(ImVec2(10.0f, 128.0f));
              ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f));
              if (imported) {
                ImGui::BeginDisabled();
                toggleButton("In project", true, ImVec2(cardW - 20.0f, 26.0f));
                ImGui::EndDisabled();
              } else if (ImGui::Button("Add to project", ImVec2(cardW - 20.0f, 26.0f))) {
                if (proj.importPremadeAsset(a.id)) {
                  rebuildAtlasTexture();
                  previewDirty = true;
                  status = "Added premade asset: " + a.name;
                }
              }
              ImGui::PopStyleVar();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
            ImGui::PopID();

            col = (col + 1) % cols;
          }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
      }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // ============ RIGHT SIDEBAR (340px) ============
    ImGui::SetCursorPos(ImVec2(leftW + centerW, mainTop));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 5.0f));
    ImGui::BeginChild("##RightSidebar", ImVec2(rightW, mainH), false,
                      ImGuiWindowFlags_AlwaysUseWindowPadding);
    {
      if (activeTab == WorkspaceTab::SectorEditor) {
        float rightEdgeX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        drawSectionHeader(fonts, "LIVE 3D PREVIEW");
        ImGui::SameLine();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 2.0f));
        float ctrlW = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x +
                      ImGui::CalcTextSize("Free-fly").x + ImGui::GetStyle().ItemSpacing.x + 48.0f;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 6.0f, rightEdgeX - ctrlW));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 2.0f);
        ImGui::Checkbox("Free-fly", &freeFly);
        ImGui::SameLine();
        if (ImGui::Button("Reset", ImVec2(48.0f, 20.0f)))
          resetFlyCamera();
        ImGui::PopStyleVar();
        ImGui::Dummy(ImVec2(0.0f, 2.0f));

        if (previewTex) {
          float pvW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
          float pvH = pvW * (float(lota::Height) / float(lota::Width));
          ImVec2 pvPos = ImGui::GetCursorScreenPos();
          ImGui::Image(reinterpret_cast<ImTextureID>(previewTex), ImVec2(pvW, pvH));
          handleFlyInput(ImGui::IsItemHovered());
          ImGui::GetWindowDrawList()->AddRect(pvPos, ImVec2(pvPos.x + pvW, pvPos.y + pvH),
                                              kEdgeU32);
        }
        ImGui::PushFont(fonts.small);
        ImGui::TextColored(kMuted, "Drag preview to look; hover + WASD / Q / E.");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
      }

      drawSectionHeader(fonts, "INSPECTOR");
      ImGui::Dummy(ImVec2(0.0f, 2.0f));
      if (!sc || !sc->isSector3D) {
        ImGui::PushFont(fonts.small);
        ImGui::TextColored(kMuted, "Select a 3D sector map to inspect.");
        ImGui::PopFont();
      } else {
        auto &map = sc->sectorMap;
        std::string heading = "No selection";
        if (selKind == SelectionKind::Sector && selIndex >= 0 &&
            selIndex < int(map.sectors.size())) {
          const auto &sec = map.sectors[size_t(selIndex)];
          heading = "Sector #" + std::to_string(selIndex) + (sec.id.empty() ? "" : " · " + sec.id);
        } else if (selKind == SelectionKind::Wall && selIndex >= 0 &&
                   selIndex < int(map.walls.size())) {
          heading = map.walls[size_t(selIndex)].back >= 0 ? ("Portal #" + std::to_string(selIndex))
                                                          : ("Wall #" + std::to_string(selIndex));
        } else if (selKind == SelectionKind::Vertex && selIndex >= 0 &&
                   selIndex < int(map.vertices.size())) {
          heading = "Vertex #" + std::to_string(selIndex);
        } else if (selKind == SelectionKind::Object && selIndex >= 0 &&
                   selIndex < int(sc->objects.size())) {
          heading = sc->objects[size_t(selIndex)].id;
        }

        ImGui::PushFont(fonts.heading);
        ImGui::TextWrapped("%s", heading.c_str());
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, 6.0f));

        if (selKind == SelectionKind::Sector && selIndex >= 0 &&
            selIndex < int(map.sectors.size())) {
          auto &sec = map.sectors[size_t(selIndex)];
          char idBuf[64];
          std::snprintf(idBuf, sizeof(idBuf), "%s", sec.id.c_str());
          beginField(fonts, "Sector ID");
          if (ImGui::InputText("##SecId", idBuf, sizeof(idBuf))) {
            sec.id = idBuf;
            proj.dirty = true;
          }
          endField();

          beginField(fonts, "Floor elevation");
          if (ImGui::DragFloat("##FloorZ", &sec.floor, 1.0f, -512.0f, sec.ceiling - 4.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          endField();

          beginField(fonts, "Ceiling elevation");
          if (ImGui::DragFloat("##CeilZ", &sec.ceiling, 1.0f, sec.floor + 4.0f, 512.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          endField();

          beginField(fonts, "Sector light");
          if (ImGui::SliderFloat("##SecLight", &sec.light, 0.05f, 1.0f)) {
            proj.dirty = true;
            previewDirty = true;
          }
          endField();

          if (ImGui::Checkbox("Open sky ceiling", &sec.sky)) {
            proj.dirty = true;
            previewDirty = true;
          }
          ImGui::Dummy(ImVec2(0.0f, 2.0f));

          if (tileCombo("Floor tile", sec.floorTile, proj.tileNames, true, fonts)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (!proj.tileSources.empty() &&
              ImGui::Button("Apply palette tile to floor", ImVec2(-1, 0))) {
            proj.pushUndo();
            sec.floorTile = activeTile;
            previewDirty = true;
          }
          if (colorEditHex("Floor colour", sec.floorColor, fonts)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (!sec.sky) {
            if (tileCombo("Ceiling tile", sec.ceilingTile, proj.tileNames, true, fonts)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (colorEditHex("Ceiling colour", sec.ceilingColor, fonts)) {
              proj.dirty = true;
              previewDirty = true;
            }
          }
          if (map.sectors.size() > 1) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            if (ImGui::Button("Delete sector", ImVec2(-1, 0))) {
              if (proj.deleteSector(selIndex)) {
                selIndex = 0;
                previewDirty = true;
              }
            }
          }
        } else if (selKind == SelectionKind::Wall && selIndex >= 0 &&
                   selIndex < int(map.walls.size())) {
          auto &w = map.walls[size_t(selIndex)];
          ImGui::PushFont(fonts.small);
          ImGui::TextColored(kMuted, "Vertices %d -> %d  ·  front %d, back %d", w.a, w.b, w.front,
                             w.back);
          ImGui::PopFont();
          ImGui::Dummy(ImVec2(0.0f, 4.0f));

          if (tileCombo("Mid texture", w.midTile, proj.tileNames, false, fonts)) {
            proj.dirty = true;
            previewDirty = true;
          }
          if (!proj.tileSources.empty() &&
              ImGui::Button("Apply palette tile to mid", ImVec2(-1, 0))) {
            proj.pushUndo();
            w.midTile = activeTile;
            previewDirty = true;
          }
          if (w.back >= 0) {
            if (tileCombo("Upper texture", w.upperTile, proj.tileNames, true, fonts)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (tileCombo("Lower texture", w.lowerTile, proj.tileNames, true, fonts)) {
              proj.dirty = true;
              previewDirty = true;
            }
            if (ImGui::Checkbox("Impassable barrier", &w.solid))
              proj.dirty = true;
          }
        } else if (selKind == SelectionKind::Vertex && selIndex >= 0 &&
                   selIndex < int(map.vertices.size())) {
          auto &v = map.vertices[size_t(selIndex)];
          float pos[2] = {v.x, v.y};
          beginField(fonts, "Vertex X / Y");
          if (ImGui::DragFloat2("##VertXY", pos, 1.0f)) {
            proj.moveVertex(selIndex, {pos[0], pos[1]});
            previewDirty = true;
          }
          endField();
        } else if (selKind == SelectionKind::Object && selIndex >= 0 &&
                   selIndex < int(sc->objects.size())) {
          auto &o = sc->objects[size_t(selIndex)];
          char idBuf[64];
          std::snprintf(idBuf, sizeof(idBuf), "%s", o.id.c_str());
          beginField(fonts, "Object ID");
          if (ImGui::InputText("##ObjId", idBuf, sizeof(idBuf))) {
            o.id = idBuf;
            proj.dirty = true;
          }
          endField();

          int kIdx = 0;
          for (int k = 0; k < 7; ++k) {
            if (o.kind == placeKinds[k]) {
              kIdx = k;
              break;
            }
          }
          beginField(fonts, "Kind");
          if (ImGui::Combo("##InspObjKind", &kIdx, placeKinds, 7)) {
            o.kind = placeKinds[kIdx];
            proj.dirty = true;
          }
          endField();

          if (!proj.spriteIds.empty()) {
            beginField(fonts, "Sprite");
            if (ImGui::BeginCombo("##InspObjSpr", o.sprite.c_str())) {
              for (const auto &sid : proj.spriteIds) {
                if (ImGui::Selectable(sid.c_str(), o.sprite == sid)) {
                  o.sprite = sid;
                  proj.dirty = true;
                  previewDirty = true;
                }
              }
              ImGui::EndCombo();
            }
            endField();
          }

          float pos[2] = {o.x, o.y};
          beginField(fonts, "Position (X, Y)");
          if (ImGui::DragFloat2("##ObjXY", pos, 1.0f)) {
            o.x = pos[0];
            o.y = pos[1];
            proj.dirty = true;
            previewDirty = true;
          }
          endField();

          if (o.kind == "npc") {
            char spkBuf[64];
            std::snprintf(spkBuf, sizeof(spkBuf), "%s", o.speaker.c_str());
            beginField(fonts, "Speaker name");
            if (ImGui::InputText("##ObjSpk", spkBuf, sizeof(spkBuf))) {
              o.speaker = spkBuf;
              proj.dirty = true;
            }
            endField();
            std::string firstPage = o.pages.empty() ? "" : o.pages[0];
            char pageBuf[181];
            std::snprintf(pageBuf, sizeof(pageBuf), "%s", firstPage.c_str());
            beginField(fonts, "Dialogue line");
            if (ImGui::InputText("##ObjPage", pageBuf, sizeof(pageBuf))) {
              if (o.pages.empty())
                o.pages.push_back(pageBuf);
              else
                o.pages[0] = pageBuf;
              proj.dirty = true;
            }
            endField();
          } else {
            char txtBuf[181];
            std::snprintf(txtBuf, sizeof(txtBuf), "%s", o.text.c_str());
            beginField(fonts, "Text");
            if (ImGui::InputText("##ObjTxt", txtBuf, sizeof(txtBuf))) {
              o.text = txtBuf;
              proj.dirty = true;
            }
            endField();
          }
          if (ImGui::Button("Delete object", ImVec2(-1, 0))) {
            proj.pushUndo();
            sc->objects.erase(sc->objects.begin() + selIndex);
            selKind = SelectionKind::None;
            previewDirty = true;
          }
        } else {
          ImGui::PushFont(fonts.small);
          ImGui::TextColored(kMuted, "Click a sector, wall, vertex or object in the 2D view.");
          ImGui::PopFont();
        }
      }

      // PROJECT HEALTH box (matching .health in style.css).
      ImGui::Dummy(ImVec2(0.0f, 12.0f));
      drawSectionHeader(fonts, "PROJECT HEALTH");
      ImGui::Dummy(ImVec2(0.0f, 2.0f));
      ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
      ImGui::PushStyleColor(ImGuiCol_Border, kEdge);
      ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 3.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
      ImGui::BeginChild("##HealthBox", ImVec2(-1, 64.0f), true,
                        ImGuiWindowFlags_AlwaysUseWindowPadding);
      ImGui::PushFont(fonts.small);
      ImGui::PushStyleColor(ImGuiCol_Text, healthOk ? kAccent : kDanger);
      ImGui::TextWrapped("%s", healthText.c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
      ImGui::EndChild();
      ImGui::PopStyleVar(3);
      ImGui::PopStyleColor(2);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    // 1px left border on right sidebar.
    ImGui::GetWindowDrawList()->AddLine(ImVec2(leftW + centerW, mainTop),
                                        ImVec2(leftW + centerW, mainTop + mainH), kEdgeU32);

    // -------------------- 4. BOTTOM STATUS FOOTER (28px) --------------------
    ImGui::SetCursorPos(ImVec2(0.0f, mainTop + mainH));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelBg);
    ImGui::BeginChild("##Footer", ImVec2(totalW, footerH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
      ImDrawList *dl = ImGui::GetWindowDrawList();
      ImVec2 fp = ImGui::GetWindowPos();
      dl->AddLine(fp, ImVec2(fp.x + totalW, fp.y), kEdgeU32);
      dl->AddCircleFilled(ImVec2(fp.x + 17.0f, fp.y + footerH * 0.5f), 2.5f, kAccentU32);
      dl->AddText(fonts.small, fonts.small->FontSize,
                  ImVec2(fp.x + 27.0f, fp.y + (footerH - fonts.small->FontSize) * 0.5f), kMutedU32,
                  "EveNGINE SDK · Studio 3D (Development Build)");
      std::string pathLabel = proj.path.empty() ? "Unsaved project" : proj.path;
      ImVec2 pSz =
          fonts.small->CalcTextSizeA(fonts.small->FontSize, FLT_MAX, 0.0f, pathLabel.c_str());
      dl->AddText(
          fonts.small, fonts.small->FontSize,
          ImVec2(fp.x + totalW - 16.0f - pSz.x, fp.y + (footerH - fonts.small->FontSize) * 0.5f),
          kMutedU32, pathLabel.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::End();

    ImGui::Render();
    if (hiDpiTarget)
      SDL_SetRenderTarget(renderer, hiDpiTarget);
    const float fbScaleX =
        io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
    const float fbScaleY =
        io.DisplayFramebufferScale.y > 0.0f ? io.DisplayFramebufferScale.y : 1.0f;
    SDL_SetRenderScale(renderer, fbScaleX, fbScaleY);
    SDL_SetRenderDrawColor(renderer, 0x11, 0x19, 0x22, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);

    bool finishingSmoke = smokeMode && (smokeFrames + 1 >= 3);
    if (finishingSmoke && !captureUiPath.empty()) {
      if (!saveRendererPpm(renderer, captureUiPath)) {
        std::cerr << "Failed to capture UI to " << captureUiPath << "\n";
        exitCode = 1;
      }
    }
    if (hiDpiTarget)
      SDL_SetRenderTarget(renderer, nullptr);
    SDL_RenderPresent(renderer);

    if (smokeMode && ++smokeFrames >= 3)
      running = false;
  }

#if !defined(_WIN32)
  for (pid_t pid : playtestPids) {
    kill(pid, SIGTERM);
    waitpid(pid, nullptr, 0);
  }
#endif

  if (premadeAtlasTex)
    SDL_DestroyTexture(premadeAtlasTex);
  if (atlasTex)
    SDL_DestroyTexture(atlasTex);
  if (previewTex)
    SDL_DestroyTexture(previewTex);
  if (hiDpiTarget)
    SDL_DestroyTexture(hiDpiTarget);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return exitCode;
}
