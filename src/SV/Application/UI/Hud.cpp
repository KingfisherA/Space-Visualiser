// The heads-up display over the viewport: the top bar (menu, search, where the
// camera is), the time bar, the layer toolbar, the status of the camera, the
// help, and the actions behind their buttons and keys
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "Dahlia/Events/KeyEvents.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SmallBodies.hpp"
#include "SV/Universe/Star.hpp"

namespace SV {
namespace {
// The display's distance from the window's edges, and between its windows
// (points)
constexpr float HUD_MARGIN = 12.0f;
// The search field's width (font sizes), and the results it lists
constexpr float SEARCH_WIDTH = 19.0f;
constexpr size_t SEARCH_RESULTS_SHOWN = 12;
constexpr size_t MAX_RECENT_SEARCHES = 6;
// Fading the display while the mouse is still (when chosen): after this long
// (s), to this opacity
constexpr double IDLE_SECONDS = 3.0;
constexpr float IDLE_ALPHA = 0.12f;
// How long the hint to show the display again shows after hiding it (s)
constexpr double HIDDEN_HINT_SECONDS = 2.5;
// How long the window has to go to or from fullscreen when asked (s): macOS
// animates it
constexpr double DISPLAY_MODE_SECONDS = 3.0;

// The time scale's presets (days per second)
struct RatePreset {
  const char *name;
  float daysPerSecond;
};
constexpr RatePreset RATE_PRESETS[] = {
    {"Real time", 1.0f / 86400.0f}, {"1 minute a second", 1.0f / 1440.0f},
    {"1 hour a second", 1.0f / 24.0f}, {"1 day a second", 1.0f},
    {"1 week a second", 7.0f},        {"1 month a second", 30.44f},
    {"1 year a second", 365.25f},     {"10 years a second", 3652.5f}};

// The time scale as it reads best ("3 hours/s")
std::string FormatRate(const float daysPerSecond) {
  const double seconds = (double)daysPerSecond * 86400.0;
  char text[48];
  if (std::abs(seconds - 1.0) < 0.05)
    return "Real time";
  if (seconds < 90.0)
    std::snprintf(text, sizeof(text), "%.3g s/s", seconds);
  else if (seconds < 5400.0)
    std::snprintf(text, sizeof(text), "%.3g min/s", seconds / 60.0);
  else if (seconds < 0.999 * 86400.0)
    std::snprintf(text, sizeof(text), "%.3g hours/s", seconds / 3600.0);
  else if (std::abs(daysPerSecond - 1.0f) < 0.005f)
    return "1 day/s";
  else if (daysPerSecond < 14.0f)
    std::snprintf(text, sizeof(text), "%.3g days/s", daysPerSecond);
  else if (daysPerSecond < 60.0f)
    std::snprintf(text, sizeof(text), "%.3g weeks/s", daysPerSecond / 7.0);
  else if (daysPerSecond < 547.0f)
    std::snprintf(text, sizeof(text), "%.3g months/s", daysPerSecond / 30.44);
  else
    std::snprintf(text, sizeof(text), "%.3g years/s", daysPerSecond / 365.25);
  return text;
}

#ifdef __APPLE__
constexpr int COMMAND_MOD = DH::MOD_BIT_SUPER;
constexpr const char *COMMAND_NAME = "Cmd";
#else
constexpr int COMMAND_MOD = DH::MOD_BIT_CONTROL;
constexpr const char *COMMAND_NAME = "Ctrl";
#endif

// Moves the search's selection with the up and down keys
int SearchCallback(ImGuiInputTextCallbackData *data) {
  if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
    int &selection = *static_cast<int *>(data->UserData);
    selection += data->EventKey == ImGuiKey_UpArrow ? -1 : 1;
  }
  return 0;
}
} // namespace

// ---- Actions ----------------------------------------------------------------

void Application::CreateActions() {
  const auto inSolarSystem = [this] {
    return sceneMode == SceneMode::SolarSystem;
  };
  auto Toggle = [&](const char *id, const char *label, const char *icon,
                    const DH::KeyCode key, bool *value, const char *tooltip,
                    std::function<bool()> available = {}) {
    Action action;
    action.id = id;
    action.label = label;
    action.icon = icon;
    action.key = key;
    action.tooltip = tooltip;
    action.run = [value] { *value = !*value; };
    action.isOn = [value] { return *value; };
    action.available = std::move(available);
    actions.push_back(std::move(action));
  };
  auto Command = [&](const char *id, const char *label, const char *icon,
                     const DH::KeyCode key, const bool command,
                     const char *keyName, std::function<void()> run,
                     std::function<bool()> available = {}) {
    Action action;
    action.id = id;
    action.label = label;
    action.icon = icon;
    action.key = key;
    action.command = command;
    action.keyName = keyName;
    action.run = std::move(run);
    action.available = std::move(available);
    actions.push_back(std::move(action));
  };

  // What is drawn
  Toggle("labels", "Labels", ICON_LABELS, DH::KeyCode::K_L, &showLabels,
         "The names of the bodies, stars, nebulae and galaxies. Click a name "
         "to select it.");
  Toggle("orbits", "Orbits", ICON_ORBIT, DH::KeyCode::K_O, &showOrbits,
         "The planets' and dwarf planets' orbits, and the regular moons' of the "
         "planet you are at. Each is brightest at its body, fading around the "
         "orbit behind it.",
         inSolarSystem);
  Toggle("grid", "Ecliptic grid", ICON_GRID, DH::KeyCode::K_G, &showGrid,
         "A grid in the plane of the Earth's orbit, at the scale of the view",
         inSolarSystem);
  Toggle("constellations", "Constellations", ICON_CONSTELLATIONS,
         DH::KeyCode::K_C, &showConstellations,
         "The constellations' stick figures and names. They fade out as you "
         "leave the Sun's neighbourhood, where the sky's directions stop "
         "matching its stars.",
         inSolarSystem);
  Toggle("asteroids", "Asteroids and Kuiper belt", ICON_ASTEROIDS,
         DH::KeyCode::K_B, &showSmallBodies,
         "Asteroids and trans-Neptunian objects brighter than absolute "
         "magnitude 15 (JPL Small-Body Database), on their orbits. Tinted by "
         "population: the main belt sand, near-Earth objects orange, Jupiter's "
         "Trojans violet, centaurs green and the Kuiper belt blue.",
         [this, inSolarSystem] {
           return inSolarSystem() && smallBodyRenderer != nullptr;
         });
  Toggle("cometTails", "Comet tails", ICON_COMET, DH::KeyCode::K_T,
         &showCometTails,
         "Comets' comae, their blue ion tails (straight away from the Sun) and "
         "their yellowish dust tails (curving back along their orbits). They "
         "grow as a comet nears the Sun, from about 5 AU in: select a comet and "
         "go to its next perihelion, or try Halley in February 1986, Hale-Bopp "
         "in April 1997 or NEOWISE in July 2020.",
         inSolarSystem);
  Toggle("spacecraft", "Spacecraft", ICON_ROCKET, DH::KeyCode::K_P,
         &showSpacecraft,
         "Spacecraft on their real paths (from JPL Horizons), with where they "
         "have been: the Voyagers, the Pioneers, New Horizons, Cassini, Juno, "
         "Parker Solar Probe and the James Webb Space Telescope. Go back to "
         "1977 to follow the Voyagers' grand tour.",
         inSolarSystem);
  Toggle("universe", "The universe", ICON_TELESCOPE, DH::KeyCode::K_U,
         &showUniverse,
         "The stars, the Milky Way, other galaxies, nebulae, pulsars and black "
         "holes of the catalogues, seen as you zoom out of the solar system",
         inSolarSystem);

  // Time
  Command(
      "pause", "Pause", ICON_PAUSE, DH::KeyCode::K_SPACE, false, "Space",
      [this] { paused = !paused; }, inSolarSystem);
  actions.back().isOn = [this] { return paused; };
  Command(
      "reverse", "Run time backwards", ICON_REWIND, DH::KeyCode::K_R, false,
      nullptr, [this] { timeDirection = -timeDirection; }, inSolarSystem);
  actions.back().isOn = [this] { return timeDirection < 0; };
  Command(
      "slower", "Slow time down", nullptr, DH::KeyCode::K_COMMA, false, ",",
      [this] {
        daysPerSecond = std::max(daysPerSecond * 0.5f, MIN_DAYS_PER_SECOND);
      },
      inSolarSystem);
  Command(
      "faster", "Speed time up", nullptr, DH::KeyCode::K_PERIOD, false, ".",
      [this] {
        daysPerSecond = std::min(daysPerSecond * 2.0f, MAX_DAYS_PER_SECOND);
      },
      inSolarSystem);
  Command(
      "now", "Go to now", ICON_CLOCK, DH::KeyCode::K_N, false, nullptr,
      [this] {
        SetDate(Universe::DaysSinceJ2000Now());
        dateInput[0] = '\0';
      },
      inSolarSystem);

  // The view
  Command("exposureDown", "Darker", nullptr, DH::KeyCode::K_MINUS, false, "-",
          [this] { exposure = std::max(exposure - 0.5f, 0.0f); });
  Command("exposureUp", "Brighter", nullptr, DH::KeyCode::K_EQUAL, false, "=",
          [this] { exposure += 0.5f; });
  Command("screenshot", "Screenshot", ICON_CAMERA, DH::KeyCode::K_F12, false,
          "F12", [this] { screenshotRequested = true; });
  actions.back().tooltip =
      "Saves the view (without the interface) as a PNG in Pictures/Space "
      "Visualiser";
  Command("fullscreen", "Fullscreen", nullptr, DH::KeyCode::K_F11, false,
          "F11", [] {
            DisplaySettings &display = GetDisplaySettings();
            display.windowMode = display.windowMode == WindowMode::Fullscreen
                                     ? WindowMode::Windowed
                                     : WindowMode::Fullscreen;
          });
  actions.back().isOn = [] {
    return GetDisplaySettings().windowMode == WindowMode::Fullscreen;
  };
#ifdef __APPLE__
  actions.back().tooltip = "Covers the screen, as the window's green button "
                           "(also Cmd+Ctrl+F)";
#endif
  Command("hideInterface", "Hide the interface", ICON_EYE_OFF,
          DH::KeyCode::K_H, false, nullptr, [this] {
            hudHidden = !hudHidden;
            hudHiddenTime = ImGui::GetTime();
          });
  actions.back().isOn = [this] { return hudHidden; };

  // Windows
  Command("search", "Find", ICON_SEARCH, DH::KeyCode::K_K, true, nullptr,
          [this] {
            hudHidden = false;
            focusSearch = true;
          });
  Command("browse", "Browse", ICON_BROWSE, DH::KeyCode::K_E, true, nullptr,
          [this] { showBrowse = !showBrowse; });
  actions.back().isOn = [this] { return showBrowse; };
  actions.back().tooltip =
      "The solar system's bodies, places in the universe, and your bookmarks";
  Command("settings", "Settings", ICON_SETTINGS, DH::KeyCode::K_COMMA, true,
          ",", [this] { showSettings = !showSettings; });
  actions.back().isOn = [this] { return showSettings; };
  Command("help", "Controls", ICON_HELP, DH::KeyCode::K_F1, false, "F1",
          [this] { showHelp = !showHelp; });
  actions.back().isOn = [this] { return showHelp; };
  Command("developer", "Developer tools", ICON_DEVELOPER,
          DH::KeyCode::K_GRAVE_ACCENT, false, "`",
          [this] { showDeveloper = !showDeveloper; });
  actions.back().isOn = [this] { return showDeveloper; };
  actions.back().tooltip =
      "The test scenes (a galaxy, black hole, pulsar, nebula or star system "
      "alone), their parameters, the camera and the renderer";

  // Developer: how the solar system's meshes are drawn
  Command("solid", "Solid", nullptr, DH::KeyCode::K_1, false, nullptr,
          [this] { polygonMode = DH::PolygonMode::Solid; });
  Command("wireframe", "Wireframe", nullptr, DH::KeyCode::K_2, false, nullptr,
          [this] { polygonMode = DH::PolygonMode::Lines; });
  Command("points", "Points", nullptr, DH::KeyCode::K_3, false, nullptr,
          [this] { polygonMode = DH::PolygonMode::Points; });
}

const Application::Action *Application::FindAction(const char *id) const {
  for (const Action &action : actions) {
    if (std::string_view(action.id) == id)
      return &action;
  }
  return nullptr;
}

std::string Application::GetShortcutText(const Action &action) {
  if (action.key == DH::KeyCode::UNKNOWN)
    return {};
  std::string key;
  if (action.keyName != nullptr)
    key = action.keyName;
  else if ((int)action.key >= 32 && (int)action.key < 127)
    key = std::string(1, (char)action.key);
  return action.command ? std::string(COMMAND_NAME) + "+" + key : key;
}

void Application::ActionButton(const char *id) {
  const Action *action = FindAction(id);
  if (action == nullptr || (action->available && !action->available()))
    return;
  const bool on = action->isOn && action->isOn();
  const std::string shortcut = GetShortcutText(*action);
  std::string tooltip = action->label;
  if (!shortcut.empty())
    tooltip += "  (" + shortcut + ")";
  if (action->tooltip != nullptr)
    tooltip += std::string("\n") + action->tooltip;
  ImGui::PushID(id);
  if (UI::IconButton(action->icon, tooltip.c_str(), on))
    action->run();
  ImGui::PopID();
}

void Application::ActionMenuItem(const char *id) {
  const Action *action = FindAction(id);
  if (action == nullptr)
    return;
  const bool available = !action->available || action->available();
  const std::string shortcut = GetShortcutText(*action);
  std::string label = action->icon != nullptr
                          ? std::string(action->icon) + "  " + action->label
                          : std::string("      ") + action->label;
  label += std::string("##") + id;
  if (ImGui::MenuItem(label.c_str(), shortcut.empty() ? nullptr : shortcut.c_str(),
                      action->isOn && action->isOn(), available))
    action->run();
  if (action->tooltip != nullptr)
    ImGui::SetItemTooltip("%s", action->tooltip);
}

bool Application::OnKeyPressed(DH::KeyPressedEvent &e) {
  GraphicsApp::OnKeyPressed(e);
  lastActivityTime = ImGui::GetTime();
  // Not while typing (WantCaptureKeyboard would also block them whenever any
  // window, the viewport included, is focused, as ImGui's keyboard navigation
  // is enabled)
  if (ImGui::GetIO().WantTextInput)
    return false;

  const DH::KeyCode key = e.GetKeyCode();
  const int mods = e.GetModifiers();
  const bool command = (mods & COMMAND_MOD) != 0;

  // Esc closes the window on top, then the info card
  if (key == DH::KeyCode::K_ESCAPE) {
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
      return false;
    if (showHelp)
      showHelp = false;
    else if (searchOpen)
      searchOpen = false;
    else if (showSettings)
      showSettings = false;
    else if (showBrowse)
      showBrowse = false;
    else if (hudHidden)
      hudHidden = false;
    else {
      infoBody.reset();
      infoLandmark.reset();
    }
    return false;
  }
  // ? (Shift + /) shows the help too
  if (key == DH::KeyCode::K_SLASH && (mods & DH::MOD_BIT_SHIFT) != 0) {
    showHelp = !showHelp;
    return false;
  }
  // Cmd/Ctrl + F finds, as Cmd/Ctrl + K
  if (key == DH::KeyCode::K_F && command) {
    hudHidden = false;
    focusSearch = true;
    return false;
  }

  for (const Action &action : actions) {
    if (action.key != key || action.command != command)
      continue;
    if (action.available && !action.available())
      continue;
    action.run();
    break;
  }
  return false;
}

// ---- The viewport -------------------------------------------------------------

void Application::RenderViewportWindow() {
  // The whole window, behind everything else
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  ImGui::SetNextWindowViewport(viewport->ID);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
  constexpr ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
      ImGuiWindowFlags_NoScrollWithMouse;
  const bool open = ImGui::Begin(mViewportName.c_str(), nullptr, flags);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
  if (!open) {
    isViewportHovered = false;
    ImGui::End();
    return;
  }

  mIsViewportFocused = ImGui::IsWindowFocused();
  // The framebuffer: the window's size in points, at the display's pixels per
  // point if rendering at full resolution (it is resized to this before the
  // next frame, when OnViewportResize takes up the new scale)
  const ImVec2 available = ImGui::GetContentRegionAvail();
  // The display's resolution, or fullscreen, the one chosen (the image is
  // scaled up to fill the screen)
  DisplaySettings &display = GetDisplaySettings();
  const float displayScale =
      std::max(ImGui::GetIO().DisplayFramebufferScale.y, 1.0f);
  display.displayScale = displayScale;
  pendingPixelScale = displayScale;
  if (mWindow->GetDisplayMode() == DH::DisplayMode::Fullscreen &&
      display.fullscreenHeight > 0 && available.y > 0.0f)
    pendingPixelScale =
        std::min((float)display.fullscreenHeight / available.y, displayScale);
  // (A little over, so the chosen height isn't floored to a pixel less)
  mViewPortPanelSize =
      ImVec2(std::floor(available.x * pendingPixelScale + 0.01f),
             std::floor(available.y * pendingPixelScale + 0.01f));
  // (Not over the popups opened from it, such as a body's menu)
  isViewportHovered = ImGui::IsWindowHovered(
      ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy);

  // Render target textures are stored bottom-up on OpenGL, so flip V there
  const bool flipV = DH::GPUContext::Get()->GetLimits().textureOriginBottomLeft;
  ImGui::Image(
      (ImTextureID)mViewportFramebuffer->GetAttachmentTexture(0)->GetImGuiID(),
      ImVec2(GetViewportSize().x, GetViewportSize().y),
      ImVec2(0.0f, flipV ? 1.0f : 0.0f), ImVec2(1.0f, flipV ? 0.0f : 1.0f));
  // (The labels are placed from the image's top left)
  ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));

  labelRects.clear();
  if (sceneMode != SceneMode::SolarSystem) {
    selectedBody.reset();
    if (sceneMode == SceneMode::Galaxy && showLabels)
      DrawGalaxyLabels();
    if (sceneMode == SceneMode::Nebula && showLabels)
      DrawNebulaLabels();
    if (sceneMode == SceneMode::Stars && showLabels)
      DrawStarLabels();
    if ((sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar) &&
        showLabels)
      DrawCompactObjectLabels();
  } else {
    if (showLabels && IsSolarSystemShown())
      DrawLabels();
    landmarkLabelRects.clear();
    if (showLabels)
      DrawConstellationLabels();
    if (showLabels && showUniverse && universeRenderer != nullptr) {
      DrawUniverseLabels();
      DrawExoplanetLabels();
    }
    if (!hudHidden)
      DrawCrosshair();
    // (A click on a landmark's label doesn't select a body behind it)
    if (!UpdateLandmarkSelection() && IsSolarSystemShown())
      UpdateBodySelection();
  }
  ImGui::End();
}

void Application::UpdateWindowMode() {
  // Once the settings have been read (in CreateScene)
  if (loadStage < LoadStage::Precompute)
    return;
  DisplaySettings &display = GetDisplaySettings();
  const DH::DisplayMode actual = mWindow->GetDisplayMode();
  if (!windowModeStarted) {
    windowModeStarted = true;
    windowResizeRequested = display.windowedHeight > 0;
    requestedDisplayMode = actual;
  }

  // The setting changed: ask the window
  const DH::DisplayMode mode = display.windowMode == WindowMode::Fullscreen
                                   ? DH::DisplayMode::Fullscreen
                                   : DH::DisplayMode::Windowed;
  if (mode != requestedDisplayMode) {
    mWindow->SetDisplayMode(mode);
    requestedDisplayMode = mode;
    displayModeRequestTime = ImGui::GetTime();
    lastWindowSize = {0, 0};
    return;
  }
  // The window changed by itself (macOS's green button or Cmd+Ctrl+F), or
  // didn't change as asked (in the middle of another change): the setting
  // follows it
  if (actual != requestedDisplayMode) {
    if (ImGui::GetTime() - displayModeRequestTime < DISPLAY_MODE_SECONDS)
      return;
    requestedDisplayMode = actual;
    display.windowMode = actual == DH::DisplayMode::Fullscreen
                             ? WindowMode::Fullscreen
                             : WindowMode::Windowed;
    lastWindowSize = {0, 0};
    return;
  }
  if (mode != DH::DisplayMode::Windowed)
    return;

  const DH::Dimension2D size = mWindow->GetFramebufferSize();
  if (windowResizeRequested) {
    windowResizeRequested = false;
    for (const Resolution &resolution : GetResolutions(true)) {
      if ((int)resolution.height != display.windowedHeight)
        continue;
      requestedWindowSize = {resolution.width, resolution.height};
      mWindow->SetFramebufferSize(requestedWindowSize);
      lastWindowSize = size;
      return;
    }
    // (It no longer fits, as on a smaller display)
    display.windowedHeight = 0;
  }

  // Resized by hand (or by the system), to none of the resolutions
  auto Near = [](const DH::Dimension2D a, const DH::Dimension2D b) {
    return std::abs((long)a.x - (long)b.x) <= 2 &&
           std::abs((long)a.y - (long)b.y) <= 2;
  };
  if (display.windowedHeight > 0 && lastWindowSize != DH::Dimension2D{0, 0} &&
      size != lastWindowSize && !Near(size, requestedWindowSize))
    display.windowedHeight = 0;
  lastWindowSize = size;
}

std::vector<Resolution> Application::GetResolutions(const bool windowed) const {
  // Fullscreen, the window's own size (on macOS, the screen less its notch)
  const DH::Dimension2D native =
      !windowed && mWindow->GetDisplayMode() == DH::DisplayMode::Fullscreen
          ? mWindow->GetFramebufferSize()
          : mWindow->GetMonitorPixelSize();
  const DH::Dimension2D largest =
      windowed ? mWindow->GetMaxWindowedFramebufferSize() : native;
  return ResolutionsFor((uint32_t)native.x, (uint32_t)native.y,
                        mWindow->GetContentScaling().y, (uint32_t)largest.x,
                        (uint32_t)largest.y);
}

void Application::OnImGuiRender() {
  UpdateWindowMode();

  // The scene's interface, once the scene has been rendered
  if (loadStage >= LoadStage::LoadTextures) {
    RenderViewportWindow();
    RenderHud();
  }

  if (splashScreen != nullptr)
    DrawSplashScreen();
}

float Application::GetHudMargin() const { return HUD_MARGIN * UI::GetScale(); }

void Application::ShowToast(std::string text, const UI::Toasts::Kind kind) {
  toasts.Push(std::move(text), kind);
}

void Application::RenderHud() {
  const ImGuiIO &io = ImGui::GetIO();
  const double now = ImGui::GetTime();
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();

  // Messages for the first run, and once the catalogues load
  if (loadStage == LoadStage::Loaded && !welcomeShown) {
    welcomeShown = true;
    if (firstRun)
      ShowToast("Welcome! Press F1 for the controls, or " +
                std::string(COMMAND_NAME) + "+K to find anything.");
  }
  if (universeRenderer != nullptr && !catalogueToastShown) {
    catalogueToastShown = true;
    ShowToast("The universe has loaded: zoom out past the planets, or find a "
              "star, nebula or galaxy",
              UI::Toasts::Kind::Success);
  }

  // Fading while the mouse is still (if chosen), but not while it is over the
  // display, a menu is open or text is being typed
  if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f ||
      ImGui::IsAnyMouseDown() || io.MouseWheel != 0.0f)
    lastActivityTime = now;
  const bool busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) ||
                    io.WantTextInput || searchOpen ||
                    (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) &&
                     !isViewportHovered);
  const bool idle = idleFade && !busy && now - lastActivityTime > IDLE_SECONDS;
  hudAlpha = UI::Approach(hudAlpha, idle ? IDLE_ALPHA : 1.0f, idle ? 2.0f : 14.0f);

  UpdateTour();

  if (hudHidden) {
    if (now - hudHiddenTime < HIDDEN_HINT_SECONDS) {
      const float alpha = (float)std::min(
          1.0, (HIDDEN_HINT_SECONDS - (now - hudHiddenTime)) / 0.4);
      if (UI::BeginHud("##HiddenHint", ImVec2(viewport->WorkSize.x * 0.5f, margin),
                       ImVec2(0.5f, 0.0f), alpha, ImGuiWindowFlags_NoInputs))
        ImGui::Text(ICON_EYE_OFF "  Interface hidden: press H to show it");
      UI::EndHud();
    }
    toasts.Draw(ImVec2(viewport->WorkSize.x - margin,
                       viewport->WorkSize.y - margin));
    return;
  }

  RenderTopBar();
  if (sceneMode == SceneMode::SolarSystem) {
    RenderTimeBar();
    RenderLayerBar();
  } else {
    timeBarHeight = 0.0f;
    timeBarWidth = 0.0f;
  }
  // The tour's caption takes the status' place
  if (tour)
    RenderTourCaption();
  else
    RenderStatus();
  RenderInfoCard();
  RenderBrowseWindow();
  RenderSettingsDrawer();
  RenderDeveloperWindow();
  RenderHelpWindow();
  if (showImGuiMetrics)
    ImGui::ShowMetricsWindow(&showImGuiMetrics);

  toasts.Draw(ImVec2(viewport->WorkSize.x - margin -
                         settingsSlide * (SETTINGS_DRAWER_WIDTH *
                                              ImGui::GetFontSize() +
                                          margin),
                     viewport->WorkSize.y - margin));
}

// ---- The top bar ----------------------------------------------------------------

void Application::RenderTopBar() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();

  // On the right: browse, screenshot, settings and help
  if (UI::BeginHud("##TopBarRight", ImVec2(viewport->WorkSize.x - margin, margin),
                   ImVec2(1.0f, 0.0f), hudAlpha)) {
    ActionButton("browse");
    ImGui::SameLine();
    ActionButton("screenshot");
    ImGui::SameLine();
    ActionButton("settings");
    ImGui::SameLine();
    ActionButton("help");
    topBarRightWidth = ImGui::GetWindowWidth();
  }
  UI::EndHud();

  // On the left: the menu, the search and where the camera is
  if (UI::BeginHud("##TopBar", ImVec2(margin, margin), ImVec2(0.0f, 0.0f),
                   hudAlpha)) {
    if (UI::IconButton(ICON_MENU, "Menu"))
      ImGui::OpenPopup("MainMenu");
    // (Under its button)
    ImGui::SetNextWindowPos(
        ImVec2(ImGui::GetItemRectMin().x,
               ImGui::GetItemRectMax().y + ImGui::GetStyle().WindowPadding.y +
                   0.5f * margin),
        ImGuiCond_Appearing);
    if (ImGui::BeginPopup("MainMenu")) {
      RenderMainMenu();
      ImGui::EndPopup();
    }
    ImGui::SameLine();
    const float available = viewport->WorkSize.x - 3.0f * margin -
                            topBarRightWidth - ImGui::GetFrameHeight() -
                            4.0f * ImGui::GetStyle().ItemSpacing.x;
    RenderSearch(std::clamp(available * 0.5f, ImGui::GetFontSize() * 8.0f,
                            ImGui::GetFontSize() * SEARCH_WIDTH));
    ImGui::SameLine();
    RenderBreadcrumb();
  }
  UI::EndHud();
}

void Application::RenderMainMenu() {
  if (ImGui::BeginMenu(ICON_GO_TO "  Go to")) {
    if (ImGui::MenuItem(ICON_SUN "  The solar system, from above"))
      GoToOverview();
    ImGui::Separator();
    // The Sun and planets, each planet's regular moons in a menu of its own
    for (size_t i = 0; i < namedBodies.size(); i++) {
      const NamedBody &namedBody = namedBodies[i];
      if (!namedBody.parent.empty() || IsDwarfPlanet(namedBody.name) ||
          namedBody.body->GetType() == CelestrialBodyType::Comet ||
          namedBody.body->GetType() == CelestrialBodyType::Spacecraft)
        continue;
      std::vector<size_t> moons;
      for (size_t j = i + 1;
           j < namedBodies.size() && namedBodies[j].parent == namedBody.name;
           j++) {
        if (static_cast<const Moon &>(*namedBodies[j].body).GetData().regular)
          moons.push_back(j);
      }
      const std::string label =
          std::string(GetBodyIcon(namedBody.body->GetType())) + "  " +
          namedBody.name;
      if (moons.empty()) {
        if (ImGui::MenuItem(label.c_str()))
          GoToBody(i);
        continue;
      }
      if (ImGui::BeginMenu(label.c_str())) {
        if (ImGui::MenuItem(namedBody.name.c_str()))
          GoToBody(i);
        ImGui::Separator();
        for (const size_t j : moons) {
          if (ImGui::MenuItem(namedBodies[j].name.c_str()))
            GoToBody(j);
        }
        ImGui::EndMenu();
      }
    }
    if (ImGui::BeginMenu(ICON_EARTH "  Dwarf planets")) {
      for (size_t i = 0; i < namedBodies.size(); i++) {
        if (namedBodies[i].parent.empty() && IsDwarfPlanet(namedBodies[i].name) &&
            ImGui::MenuItem(namedBodies[i].name.c_str()))
          GoToBody(i);
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_COMET "  Comets")) {
      for (size_t i = 0; i < namedBodies.size(); i++) {
        if (namedBodies[i].body->GetType() == CelestrialBodyType::Comet &&
            ImGui::MenuItem(namedBodies[i].name.c_str()))
          GoToBody(i);
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_ROCKET "  Spacecraft")) {
      for (size_t i = 0; i < namedBodies.size(); i++) {
        if (namedBodies[i].body->GetType() == CelestrialBodyType::Spacecraft &&
            ImGui::MenuItem(namedBodies[i].name.c_str(), nullptr, false,
                            IsBodyShown(*namedBodies[i].body)))
          GoToBody(i);
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::BeginMenu(ICON_PLACE "  Places in the universe")) {
      RenderPlaces();
      ImGui::EndMenu();
    }
    ImGui::Separator();
    ActionMenuItem("browse");
    ActionMenuItem("search");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(ICON_BOOKMARK "  Bookmarks")) {
    if (ImGui::MenuItem(ICON_BOOKMARK_PLUS "  Bookmark this view", nullptr,
                        false, sceneMode == SceneMode::SolarSystem))
      AddBookmark("");
    if (!bookmarks.empty())
      ImGui::Separator();
    for (size_t i = 0; i < bookmarks.size(); i++) {
      ImGui::PushID((int)i);
      if (ImGui::MenuItem(bookmarks[i].name.c_str()))
        GoToBookmark(bookmarks[i]);
      ImGui::SetItemTooltip("%s%s%s", bookmarks[i].body.c_str(),
                            bookmarks[i].body.empty() ? "" : ", ",
                            FormatDate(bookmarks[i].days).c_str());
      ImGui::PopID();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("      Manage bookmarks...")) {
      showBrowse = true;
      browseTabRequest = BROWSE_TAB_BOOKMARKS;
    }
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(ICON_LAYERS "  View")) {
    for (const char *id : {"labels", "orbits", "grid", "constellations",
                           "asteroids", "cometTails", "spacecraft", "universe"})
      ActionMenuItem(id);
    if (ImGui::BeginMenu(ICON_GLOBE "  Sky grid")) {
      const char *names[] = {"None", "Equatorial", "Ecliptic", "Galactic"};
      for (int i = 0; i < (int)SkyGrid::Count; i++) {
        if (ImGui::MenuItem(names[i], nullptr, (int)skyGrid == i))
          skyGrid = (SkyGrid)i;
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    ActionMenuItem("fullscreen");
    ActionMenuItem("hideInterface");
    ImGui::MenuItem("      Fade the interface when idle", nullptr, &idleFade);
    ImGui::Separator();
    ActionMenuItem("exposureUp");
    ActionMenuItem("exposureDown");
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(ICON_CLOCK "  Time", sceneMode == SceneMode::SolarSystem)) {
    for (const char *id : {"pause", "reverse", "slower", "faster", "now"})
      ActionMenuItem(id);
    ImGui::EndMenu();
  }
  ImGui::Separator();
  ActionMenuItem("screenshot");
  ActionMenuItem("settings");
  ActionMenuItem("help");
  ImGui::Separator();
  if (ImGui::BeginMenu(ICON_DEVELOPER "  Developer")) {
    ActionMenuItem("developer");
    ImGui::Separator();
    for (int i = 0; i < (int)SceneMode::Count; i++) {
      if (ImGui::MenuItem(GetSceneName((SceneMode)i), nullptr,
                          (int)sceneMode == i) &&
          (int)sceneMode != i) {
        SetSceneMode((SceneMode)i);
        if ((SceneMode)i != SceneMode::SolarSystem)
          showDeveloper = true;
      }
    }
    ImGui::EndMenu();
  }
}

// ---- Search -------------------------------------------------------------------------

void Application::BuildSearchIndex() {
  searchIndex.Clear();
  for (size_t i = 0; i < namedBodies.size(); i++) {
    const NamedBody &namedBody = namedBodies[i];
    UI::SearchEntry entry;
    entry.source = UI::SearchEntry::Source::Body;
    entry.index = i;
    entry.name = namedBody.name;
    entry.kind = GetBodyKind(namedBody);
    // The Sun, then the planets, the dwarf planets and comets, and the moons
    // by size
    const CelestrialBodyType type = namedBody.body->GetType();
    entry.priority =
        type == CelestrialBodyType::Star    ? 1000.0f
        : type == CelestrialBodyType::Moon
            ? (float)static_cast<const Moon &>(*namedBody.body).GetData().radiusKm /
                  10.0f
        : IsDwarfPlanet(namedBody.name) || type == CelestrialBodyType::Comet ||
                type == CelestrialBodyType::Spacecraft
            ? 400.0f
            : 900.0f;
    searchIndex.Add(std::move(entry));
  }
  searchIndexHasCatalogue = catalogue != nullptr;
  if (catalogue == nullptr)
    return;
  for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
    const CatalogueLandmark &landmark = catalogue->landmarks[i];
    UI::SearchEntry entry;
    entry.source = UI::SearchEntry::Source::Landmark;
    entry.index = i;
    entry.name = landmark.name;
    entry.kind = GetCatalogueKindName(landmark.kind);
    entry.description = landmark.description;
    entry.priority = landmark.priority;
    searchIndex.Add(std::move(entry));
  }
}

void Application::ActivateSearchEntry(const UI::SearchEntry &entry) {
  if (entry.source == UI::SearchEntry::Source::Body)
    GoToBody(entry.index);
  else
    GoToLandmark(entry.index);
  // Remembered, latest first
  recentSearches.erase(
      std::remove(recentSearches.begin(), recentSearches.end(), entry.name),
      recentSearches.end());
  recentSearches.insert(recentSearches.begin(), entry.name);
  if (recentSearches.size() > MAX_RECENT_SEARCHES)
    recentSearches.resize(MAX_RECENT_SEARCHES);
  landmarkFilter[0] = '\0';
  searchOpen = false;
  ImGui::ClearActiveID();
}

void Application::RenderSearch(const float width) {
  if (focusSearch) {
    ImGui::SetKeyboardFocusHere();
    focusSearch = false;
    searchOpen = true;
  }
  const std::string hint =
      std::string(ICON_SEARCH "  Find anything") +
      (width > ImGui::GetFontSize() * 14.0f
           ? "     " + std::string(COMMAND_NAME) + "+K"
           : "");
  ImGui::SetNextItemWidth(width);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
  const bool entered = ImGui::InputTextWithHint(
      "##Search", hint.c_str(), landmarkFilter.data(), landmarkFilter.size(),
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
          ImGuiInputTextFlags_CallbackHistory,
      SearchCallback, &searchSelection);
  ImGui::PopStyleVar();
  ImGui::SetItemTooltip("Find a planet, moon, comet, star, nebula, galaxy, "
                        "cluster, pulsar or black hole by name");
  const bool active = ImGui::IsItemActive();
  if (ImGui::IsItemActivated() || ImGui::IsItemEdited())
    searchSelection = 0;
  if (active)
    searchOpen = true;
  const ImVec2 below(ImGui::GetItemRectMin().x,
                     ImGui::GetItemRectMax().y + GetHudMargin());

  // Closed by a click elsewhere, or Esc
  if (searchOpen && !active && !searchResultsHovered &&
      (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
       ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
    searchOpen = false;
  if (searchOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    searchOpen = false;

  if (entered) {
    const std::vector<const UI::SearchEntry *> &results =
        searchIndex.Find(landmarkFilter.data(), SEARCH_RESULTS_SHOWN);
    if (!results.empty())
      ActivateSearchEntry(*results[(size_t)std::clamp(
          searchSelection, 0, (int)results.size() - 1)]);
    return;
  }
  if (searchOpen) {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    RenderSearchResults(ImVec2(below.x - viewport->WorkPos.x,
                               below.y - viewport->WorkPos.y),
                        std::max(width, ImGui::GetFontSize() * SEARCH_WIDTH));
  } else {
    searchResultsHovered = false;
  }
}

void Application::RenderSearchResults(const ImVec2 position, const float width) {
  ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colours::PANEL_SOLID);
  const bool open = UI::BeginHud("##SearchResults", position, ImVec2(0.0f, 0.0f),
                                 1.0f, 0, ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::PopStyleColor();
  if (!open) {
    UI::EndHud();
    return;
  }
  searchResultsHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
  ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

  // A row: its icon, name and kind
  auto Row = [this](const UI::SearchEntry &entry, const bool selected) {
    const char *icon =
        entry.source == UI::SearchEntry::Source::Body
            ? GetBodyIcon(namedBodies[entry.index].body->GetType())
            : ICON_STAR;
    if (entry.source == UI::SearchEntry::Source::Landmark) {
      const CatalogueKind kind = catalogue->landmarks[entry.index].kind;
      icon = kind == CatalogueKind::Galaxy ? ICON_SPARKLE
             : kind == CatalogueKind::OpenCluster ||
                     kind == CatalogueKind::GlobularCluster
                 ? ICON_CONSTELLATIONS
             : kind == CatalogueKind::PlanetaryNebula ||
                     kind == CatalogueKind::HIIRegion ||
                     kind == CatalogueKind::SupernovaRemnant
                 ? ICON_FLAME
             : kind == CatalogueKind::PlanetarySystem ? ICON_ORBIT
             : kind == CatalogueKind::Star            ? ICON_STAR
                                                      : ICON_ATOM;
    }
    ImGui::PushID(entry.name.c_str());
    ImGui::PushID((int)entry.index);
    const std::string label = std::string(icon) + "  " + entry.name;
    const bool clicked = ImGui::Selectable(label.c_str(), selected,
                                           ImGuiSelectableFlags_None);
    if (selected)
      ImGui::SetScrollHereY();
    if (!entry.description.empty())
      ImGui::SetItemTooltip("%s", entry.description.c_str());
    // Its kind on the right, shortened (or left out) where the name leaves too
    // little room
    const float room = ImGui::GetContentRegionMax().x -
                       ImGui::CalcTextSize(label.c_str()).x -
                       3.0f * ImGui::GetStyle().ItemSpacing.x;
    std::string kind = entry.kind;
    if (ImGui::CalcTextSize(kind.c_str()).x > room)
      kind = kind.substr(0, kind.find(" ("));
    const float kindWidth = ImGui::CalcTextSize(kind.c_str()).x;
    if (kindWidth <= room) {
      ImGui::SameLine(ImGui::GetContentRegionMax().x - kindWidth);
      ImGui::TextDisabled("%s", kind.c_str());
    }
    ImGui::PopID();
    ImGui::PopID();
    return clicked;
  };

  const std::string query = landmarkFilter.data();
  if (query.empty()) {
    // The places last gone to, then some to start with
    const UI::SearchEntry *chosen = nullptr;
    if (!recentSearches.empty()) {
      UI::SectionLabel("RECENT");
      for (const std::string &name : recentSearches) {
        const std::vector<const UI::SearchEntry *> &found =
            searchIndex.Find(name, 1);
        if (!found.empty() && found.front()->name == name &&
            Row(*found.front(), false))
          chosen = found.front();
      }
    }
    UI::SectionLabel("SUGGESTIONS");
    for (const char *name :
         {"Jupiter", "Saturn", "Halley", "Sagittarius A*", "Andromeda Galaxy",
          "Orion Nebula", "Betelgeuse", "TRAPPIST-1"}) {
      const std::vector<const UI::SearchEntry *> &found =
          searchIndex.Find(name, 1);
      if (!found.empty() && UI::ToLower(found.front()->name).find(UI::ToLower(name)) == 0) {
        if (Row(*found.front(), false))
          chosen = found.front();
      }
    }
    if (!searchIndexHasCatalogue)
      ImGui::TextDisabled(ICON_LOADING "  The catalogues are still loading...");
    // (Found again: the index's results change with each search above)
    if (chosen != nullptr) {
      const UI::SearchEntry entry = *chosen;
      ActivateSearchEntry(entry);
    }
    UI::EndHud();
    return;
  }

  const std::vector<const UI::SearchEntry *> &results =
      searchIndex.Find(query, SEARCH_RESULTS_SHOWN);
  searchSelection =
      results.empty() ? 0 : std::clamp(searchSelection, 0, (int)results.size() - 1);
  const UI::SearchEntry *chosen = nullptr;
  ImGui::BeginChild("##Results", ImVec2(0.0f, 0.0f),
                    ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened,
                    ImGuiWindowFlags_NoBackground);
  for (size_t i = 0; i < results.size(); i++) {
    if (Row(*results[i], (int)i == searchSelection))
      chosen = results[i];
  }
  ImGui::EndChild();
  if (results.empty())
    ImGui::TextDisabled(searchIndexHasCatalogue
                            ? "Nothing found"
                            : ICON_LOADING "  Nothing found yet: the "
                                           "catalogues are still loading");
  else
    ImGui::TextDisabled("Up and down to choose, Enter to go");
  if (chosen != nullptr) {
    const UI::SearchEntry entry = *chosen;
    ActivateSearchEntry(entry);
  }
  UI::EndHud();
}

// ---- Where the camera is -----------------------------------------------------------

void Application::RenderBreadcrumb() {
  // A part of the trail: a button that goes there (if it does anything)
  bool first = true;
  auto Part = [&](const char *icon, const std::string &label,
                  const std::function<void()> &go) {
    if (!first) {
      ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 0.5f);
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled(ICON_CHEVRON_RIGHT);
      ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 0.5f);
    }
    first = false;
    const std::string text =
        (icon != nullptr ? std::string(icon) + " " : std::string()) + label;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushID(label.c_str());
    if (ImGui::Button(text.c_str()) && go)
      go();
    ImGui::PopID();
    ImGui::PopStyleColor();
  };

  if (sceneMode != SceneMode::SolarSystem) {
    Part(ICON_TEST, "Test scenes", [this] { showDeveloper = true; });
    Part(nullptr, GetSceneName(sceneMode), {});
    return;
  }

  const double sunDistance = GetSunDistance();
  const double parsecs = sunDistance / PARSEC_IN_UNITS;
  if (IsSolarSystemShown()) {
    Part(ICON_SUN, "Solar system", [this] { GoToOverview(); });
    const sRef<CelestrialBody> &focus = isTravelling ? travelBody : followBody;
    for (size_t i = 0; i < namedBodies.size() && focus != nullptr; i++) {
      const NamedBody &namedBody = namedBodies[i];
      if (namedBody.body != focus || focus == lightSource)
        continue;
      if (!namedBody.parent.empty()) {
        for (size_t j = 0; j < namedBodies.size(); j++) {
          if (namedBodies[j].parent.empty() &&
              namedBodies[j].name == namedBody.parent)
            Part(nullptr, namedBody.parent, [this, j] { GoToBody(j); });
        }
      }
      Part(nullptr, namedBody.name, [this, i] { SelectBody(i); });
    }
  } else {
    // Out in the universe: the scale of the view, then where the camera went
    Part(ICON_SUN, "Solar system", [this] { GoToOverview(); });
    if (parsecs > 30.0)
      Part(ICON_SPARKLE, "Milky Way", [this] {
        MoveTo(lightSource->GetPosition() + GetGalacticCentre() * PARSEC_IN_UNITS,
               (float)(60000.0 * PARSEC_IN_UNITS));
      });
    if (parsecs > 60000.0)
      Part(nullptr, "Local Group", [this] {
        MoveTo(lightSource->GetPosition(), (float)(3.0e6 * PARSEC_IN_UNITS));
      });
    if (parsecs > 3.0e6)
      Part(nullptr, "Nearby universe", [this] {
        MoveTo(lightSource->GetPosition(), (float)(2.5e8 * PARSEC_IN_UNITS));
      });
    if (lastLandmark && catalogue != nullptr &&
        *lastLandmark < catalogue->landmarks.size() && universeAnchor) {
      const CatalogueLandmark &landmark = catalogue->landmarks[*lastLandmark];
      const size_t index = *lastLandmark;
      Part(nullptr, landmark.name, [this, index] { SelectLandmark(index); });
    }
  }

  // How far from the Sun, if there is room for it before the buttons on the
  // right
  const std::string distance = FormatLength(sunDistance) + " from the Sun";
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::SameLine();
  const float limit = viewport->WorkPos.x + viewport->WorkSize.x -
                      2.0f * GetHudMargin() - topBarRightWidth -
                      ImGui::GetStyle().WindowPadding.x;
  if (ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(distance.c_str()).x <
      limit) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", distance.c_str());
  } else {
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
  }
}

// ---- Time -----------------------------------------------------------------------------

void Application::RenderTimeBar() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();
  if (!UI::BeginHud("##TimeBar",
                    ImVec2(viewport->WorkSize.x * 0.5f,
                           viewport->WorkSize.y - margin),
                    ImVec2(0.5f, 1.0f), hudAlpha)) {
    UI::EndHud();
    return;
  }

  // Backwards, pause and forwards
  if (UI::IconButton(ICON_REWIND, "Run time backwards (R)",
                     !paused && timeDirection < 0)) {
    timeDirection = -1;
    paused = false;
  }
  ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
  if (UI::IconButton(paused ? ICON_PLAY : ICON_PAUSE,
                     paused ? "Run (Space)" : "Pause (Space)", paused))
    paused = !paused;
  ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
  if (UI::IconButton(ICON_FAST_FORWARD, "Run time forwards (R)",
                     !paused && timeDirection > 0)) {
    timeDirection = 1;
    paused = false;
  }

  // The date: click to go to another
  ImGui::SameLine();
  const std::string date = FormatDate(solarSystem->GetTime());
  UI::PushSemiBold();
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  const std::string dateLabel = std::string(ICON_CALENDAR "  ") + date;
  if (ImGui::Button(dateLabel.c_str())) {
    ImGui::OpenPopup("Date");
    // (Without its " UTC")
    std::snprintf(dateInput.data(), dateInput.size(), "%s",
                  date.substr(0, date.rfind(' ')).c_str());
    dateInputInvalid = false;
  }
  ImGui::PopStyleColor();
  UI::PopFont();
  const bool preciseDate =
      solarSystem->GetTime() >= Universe::FIRST_PRECISE_DAY &&
      solarSystem->GetTime() <= Universe::LAST_PRECISE_DAY;
  ImGui::SetItemTooltip(preciseDate
                            ? "Go to another date"
                            : "Go to another date\nThis far from the present "
                              "the planets are placed less precisely, and "
                              "where the moons are along their orbits is "
                              "extrapolated");
  if (ImGui::BeginPopup("Date")) {
    UI::SectionLabel("GO TO A DATE (UTC)");
    if (ImGui::IsWindowAppearing())
      ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000-00-00 00:00").x +
                            ImGui::GetStyle().FramePadding.x * 4.0f);
    bool go = ImGui::InputTextWithHint("##Date", "YYYY-MM-DD HH:MM",
                                       dateInput.data(), dateInput.size(),
                                       ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    go |= UI::PillButton(nullptr, "Go", true);
    if (go) {
      const std::optional<double> days = ParseDate(dateInput.data());
      dateInputInvalid = !days.has_value();
      if (days) {
        SetDate(*days);
        ImGui::CloseCurrentPopup();
      }
    }
    if (dateInputInvalid)
      ImGui::TextColored(UI::Colours::WARNING,
                         ICON_ALERT "  Not a date: YYYY-MM-DD or YYYY-MM-DD HH:MM");
    UI::Hint("From 3000 BC to 3000 AD (most precise from 1800 to 2050). "
             "Years before 1 AD are counted from a year 0: 1 BC is 0000, "
             "44 BC is -0043.");
    if (UI::PillButton(ICON_CLOCK, "Now")) {
      SetDate(Universe::DaysSinceJ2000Now());
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // How fast time runs, and presets for it
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
  const std::string rate =
      (timeDirection < 0 ? "-" : "") + FormatRate(daysPerSecond);
  ImGui::SliderFloat("##Rate", &daysPerSecond, MIN_DAYS_PER_SECOND,
                     MAX_DAYS_PER_SECOND, rate.c_str(),
                     ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);
  ImGui::SetItemTooltip("How fast time runs (, halves it and . doubles it). "
                        "The planets move under their gravity in steps of an "
                        "hour at most.");
  ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
  if (UI::IconButton(ICON_CHEVRON_UP, "Time scale presets"))
    ImGui::OpenPopup("RatePresets");
  if (ImGui::BeginPopup("RatePresets")) {
    for (const RatePreset &preset : RATE_PRESETS) {
      if (ImGui::MenuItem(preset.name, nullptr,
                          std::abs(daysPerSecond / preset.daysPerSecond - 1.0f) <
                              0.01f)) {
        daysPerSecond = preset.daysPerSecond;
        paused = false;
      }
    }
    ImGui::EndPopup();
  }
  timeBarHeight = ImGui::GetWindowHeight();
  timeBarWidth = ImGui::GetWindowWidth();
  UI::EndHud();
}

// ---- The layer toolbar ----------------------------------------------------------

void Application::RenderLayerBar() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(6.0f * UI::GetScale(), 6.0f * UI::GetScale()));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                      ImVec2(4.0f * UI::GetScale(), 4.0f * UI::GetScale()));
  const bool open =
      UI::BeginHud("##LayerBar", ImVec2(margin, viewport->WorkSize.y * 0.5f),
                   ImVec2(0.0f, 0.5f), hudAlpha);
  ImGui::PopStyleVar(2);
  if (!open) {
    UI::EndHud();
    return;
  }
  const float size = ImGui::GetFrameHeight() * 1.2f;
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                      ImVec2(4.0f * UI::GetScale(), 4.0f * UI::GetScale()));
  for (const char *id :
       {"labels", "orbits", "grid", "asteroids", "cometTails", "spacecraft",
        "constellations"}) {
    const Action *action = FindAction(id);
    if (action == nullptr || (action->available && !action->available()))
      continue;
    const std::string shortcut = GetShortcutText(*action);
    const std::string tooltip = std::string(action->label) + "  (" + shortcut +
                                ")\n" + (action->tooltip ? action->tooltip : "");
    ImGui::PushID(id);
    if (UI::IconButton(action->icon, tooltip.c_str(), action->isOn(), size))
      action->run();
    ImGui::PopID();
  }
  if (UI::IconButton(ICON_GLOBE,
                     "Sky grid\nLines of right ascension and declination, of "
                     "ecliptic or of galactic longitude and latitude",
                     skyGrid != SkyGrid::None, size))
    ImGui::OpenPopup("SkyGrid");
  if (ImGui::BeginPopup("SkyGrid")) {
    UI::SectionLabel("SKY GRID");
    const char *names[] = {"None", "Equatorial", "Ecliptic", "Galactic"};
    for (int i = 0; i < (int)SkyGrid::Count; i++) {
      if (ImGui::MenuItem(names[i], nullptr, (int)skyGrid == i))
        skyGrid = (SkyGrid)i;
    }
    ImGui::EndPopup();
  }
  ImGui::Separator();
  if (UI::IconButton(ICON_LAYERS, "The universe's layers", false, size))
    ImGui::OpenPopup("SkyLayers");
  if (ImGui::BeginPopup("SkyLayers")) {
    RenderSkyLayers();
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar();
  UI::EndHud();
}

void Application::RenderSkyLayers() {
  UI::SectionLabel("THE UNIVERSE");
  UI::ToggleRow("Show it", &showUniverse,
                "The stars, the Milky Way, other galaxies, nebulae, pulsars and "
                "black holes of the catalogues, seen as you zoom out of the "
                "solar system");
  if (universeRenderer == nullptr) {
    ImGui::TextDisabled(pendingCatalogue.valid()
                            ? ICON_LOADING "  Loading the catalogues..."
                            : "No catalogues loaded");
    return;
  }
  ImGui::BeginDisabled(!showUniverse);
  UniverseRenderer &universe = *universeRenderer;
  UI::ToggleRow("Stars", &universe.showStars);
  UI::ToggleRow("Milky Way", &universe.showMilkyWay);
  UI::ToggleRow("Galaxies", &universe.showGalaxies);
  UI::ToggleRow("Nebulae", &universe.showNebulae);
  UI::ToggleRow("Star clusters", &universe.showClusters,
                "Open clusters (Gaia DR3, Hunt & Reffert 2023) and globular "
                "clusters (Harris 2010). Fly close to a globular cluster to see "
                "its stars around you.");
  UI::ToggleRow("Neutron stars", &universe.showNeutronStars);
  UI::ToggleRow("Black holes", &universe.showBlackHoles);
  UI::ToggleRow("Exoplanets", &universe.showExoplanets,
                "The known planets of other stars (NASA Exoplanet Archive), on "
                "their orbits as you near their stars: find a star by name "
                "(such as TRAPPIST-1) and go to it. How they look is an "
                "artist's impression from their sizes and temperatures.");
  ImGui::EndDisabled();
}

// ---- Status -----------------------------------------------------------------------

void Application::RenderStatus() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();

  // What the camera is doing, in the solar system scene
  std::string text;
  const char *icon = nullptr;
  std::function<void()> stop;
  const char *stopTooltip = nullptr;
  if (sceneMode != SceneMode::SolarSystem) {
    icon = ICON_TEST;
    text = GetSceneName(sceneMode);
    stop = [this] { SetSceneMode(SceneMode::SolarSystem); };
    stopTooltip = "Back to the solar system";
  } else if (isTravelling) {
    icon = ICON_GO_TO;
    text = "Travelling";
    if (travelBody != nullptr) {
      for (const NamedBody &namedBody : namedBodies) {
        if (namedBody.body == travelBody)
          text = "Travelling to " + namedBody.name;
      }
    } else if (lastLandmark && catalogue != nullptr &&
               *lastLandmark < catalogue->landmarks.size()) {
      text = "Travelling to " + catalogue->landmarks[*lastLandmark].name;
    }
    stop = [this] { StopFollowing(); };
    stopTooltip = "Stop here";
  } else if (followBody != nullptr) {
    for (const NamedBody &namedBody : namedBodies) {
      if (namedBody.body == followBody)
        text = "Following " + namedBody.name;
    }
    icon = ICON_FOLLOW;
    stop = [this] { StopFollowing(); };
    stopTooltip = "Stop following it (panning or moving with W/A/S/D does too)";
  }
  if (text.empty())
    return;

  const float y = viewport->WorkSize.y - margin -
                  (timeBarHeight > 0.0f ? timeBarHeight + margin : 0.0f);
  // (A pill: rounded by half its height)
  const float padding = 4.0f * UI::GetScale();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,
                      0.5f * ImGui::GetFrameHeight() + padding);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(10.0f * UI::GetScale(), padding));
  const bool open = UI::BeginHud("##Status", ImVec2(viewport->WorkSize.x * 0.5f, y),
                                 ImVec2(0.5f, 1.0f), hudAlpha);
  ImGui::PopStyleVar(2);
  if (open) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(UI::Colours::ACCENT, "%s", icon);
    ImGui::SameLine();
    ImGui::TextUnformatted(text.c_str());
    if (stop) {
      ImGui::SameLine();
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
      if (sceneMode != SceneMode::SolarSystem) {
        if (UI::IconButton(ICON_SLIDERS, "Its parameters (developer tools)",
                           showDeveloper))
          showDeveloper = !showDeveloper;
        ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
        if (UI::IconButton(ICON_EXIT, stopTooltip))
          stop();
      } else if (UI::IconButton(ICON_CLOSE, stopTooltip)) {
        stop();
      }
      ImGui::PopStyleColor();
    }
  }
  UI::EndHud();
}

// ---- Help -------------------------------------------------------------------------

void Application::RenderHelpWindow() {
  if (!showHelp)
    return;
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                 viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                          ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSizeConstraints(
      ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, viewport->WorkSize.y - 4.0f * GetHudMargin()));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colours::PANEL_SOLID);
  const bool open = ImGui::Begin(
      ICON_HELP "  Controls###Help", &showHelp,
      ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse |
          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
  ImGui::PopStyleColor();
  if (!open) {
    ImGui::End();
    return;
  }

  // A row: what it does, and how
  auto Row = [](const char *what, std::initializer_list<const char *> keys) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(what);
    ImGui::TableSetColumnIndex(1);
    bool first = true;
    for (const char *key : keys) {
      if (!first)
        ImGui::SameLine(0.0f, 4.0f * UI::GetScale());
      first = false;
      if (key[0] == '+' || key[0] == '/')
        ImGui::TextDisabled("%s", key);
      else
        UI::KeyCap(key);
    }
  };
  auto Section = [](const char *icon, const char *title) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Dummy(ImVec2(0.0f, 4.0f * UI::GetScale()));
    UI::PushSemiBold();
    ImGui::TextColored(UI::Colours::ACCENT, "%s", icon);
    ImGui::SameLine();
    ImGui::TextUnformatted(title);
    UI::PopFont();
  };
  auto BeginRows = [](const char *id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit))
      return false;
    ImGui::TableSetupColumn("What", ImGuiTableColumnFlags_WidthFixed,
                            ImGui::GetFontSize() * 12.0f);
    return true;
  };
  // An action's row, with its key
  auto ActionRow = [&Row](const Action &action, const char *label) {
    const std::string key = action.keyName != nullptr
                                ? action.keyName
                                : std::string(1, (char)action.key);
    if (action.command)
      Row(label, {COMMAND_NAME, "+", key.c_str()});
    else
      Row(label, {key.c_str()});
  };

  // The mouse and trackpad on the left, the keys on the right
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                      ImVec2(8.0f * UI::GetScale(), 4.0f * UI::GetScale()));
  if (ImGui::BeginTable("Columns", 2, ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn("Pointer", ImGuiTableColumnFlags_WidthFixed,
                            ImGui::GetFontSize() * 25.0f);
    ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthFixed,
                            ImGui::GetFontSize() * 18.0f);
    ImGui::TableNextColumn();
    if (BeginRows("Pointer")) {
      Section(ICON_MOUSE, "Mouse");
      Row("Orbit", {"Drag"});
      Row("Pan", {"Right drag", "/", "Option", "+", "Drag"});
      Row("Zoom", {"Wheel", "/", "Shift", "+", "Drag"});
      Row("Select", {"Click"});
      Section(ICON_HAND, "Trackpad");
      Row("Orbit", {"Two finger scroll"});
      Row("Pan", {"Shift", "+", "Scroll"});
      Row("Zoom", {"Pinch", "/", COMMAND_NAME, "+", "Scroll"});
      Section(ICON_KEYBOARD, "Moving");
      Row("Move", {"W", "A", "S", "D"});
      Row("Find anything", {COMMAND_NAME, "+", "K"});
      Row("Close the top window", {"Esc"});
      Row("These controls", {"F1", "/", "?"});
      Section(ICON_DEVELOPER, "Developer");
      for (const Action &action : actions) {
        const std::string_view id = action.id;
        if (id == "developer")
          ActionRow(action, "Developer tools");
        else if (id == "solid")
          ActionRow(action, "Draw bodies solid");
        else if (id == "wireframe")
          ActionRow(action, "... as wireframes");
        else if (id == "points")
          ActionRow(action, "... as points");
      }
      ImGui::EndTable();
    }
    ImGui::TableNextColumn();
    if (BeginRows("Keys")) {
      Section(ICON_KEYBOARD, "Keys");
      for (const Action &action : actions) {
        const std::string_view id = action.id;
        if (action.key == DH::KeyCode::UNKNOWN || id == "search" ||
            id == "help" || id == "developer" || id == "solid" ||
            id == "wireframe" || id == "points")
          continue;
        ActionRow(action, action.label);
      }
      ImGui::EndTable();
    }
    ImGui::EndTable();
  }
  ImGui::PopStyleVar();
  ImGui::Spacing();
  UI::Hint("Panning or moving stops following a body. Go to a body (from its "
           "menu, the search or Browse) to fly to it and follow it.");
  ImGui::End();
}
} // namespace SV
