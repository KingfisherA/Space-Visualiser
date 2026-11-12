#include "Application.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <limits>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/transform.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include "Dahlia/Events/KeyEvents.h"
#include "Dahlia/Events/MouseEvents.h"
#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Maths/Geometry.h"
#include "Dahlia/Maths/Maths.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Platform/Trackpad.hpp"
#include "SV/Universe/CompactObject.hpp"
#include "SV/Universe/Galaxy.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/Nebula.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "SV/Universe/StarSystem.hpp"

namespace SV {
namespace {
// Mirrors the push constants in Shaders/Grid.vert and Grid.frag
struct GridPushConstants {
  glm::mat4 transform;
  glm::vec4 params; // x = fade distance, y = opacity
};

// Where ImGui keeps the window layout (imgui.ini): a per-user settings
// directory, so it is the same however Space Visualiser is launched (an app
// bundle is started in "/")
std::filesystem::path GetSettingsDirectory() {
  auto FromEnvironment = [](const char *name) -> std::filesystem::path {
#ifdef _MSC_VER
#pragma warning(suppress                                                       \
                : 4996) // getenv is fine: the value is copied straight away
#endif
    const char *value = std::getenv(name);
    return value != nullptr ? std::filesystem::path(value)
                            : std::filesystem::path();
  };
#if defined(__APPLE__)
  const std::filesystem::path base =
      FromEnvironment("HOME") / "Library" / "Application Support";
  const char *name = "Space Visualiser";
#elif defined(_WIN32)
  const std::filesystem::path base = FromEnvironment("APPDATA");
  const char *name = "Space Visualiser";
#else
  std::filesystem::path base = FromEnvironment("XDG_CONFIG_HOME");
  if (base.empty() && !FromEnvironment("HOME").empty())
    base = FromEnvironment("HOME") / ".config";
  const char *name = "space-visualiser";
#endif
  return base.empty() || !base.is_absolute() ? std::filesystem::current_path()
                                             : base / name;
}

// A line list grid on the XZ plane, from (0, 0, 0) to (scale, 0, scale)
DH::Mesh_F32 CreateGridLines(float scale, unsigned int lines) {
  const uint32_t rowSize = lines + 1;
  DH::Mesh_F32 mesh(3, (size_t)rowSize * rowSize * 3, 0, 0,
                    (size_t)lines * lines * 8);
  std::vector<float> &vertices = mesh.GetVertexArray();
  std::vector<uint32_t> &indices = mesh.GetIndicesArray();

  size_t v = 0;
  for (uint32_t j = 0; j <= lines; ++j) {
    for (uint32_t i = 0; i <= lines; ++i) {
      vertices[v++] = ((float)i / (float)lines) * scale;
      vertices[v++] = 0.0f;
      vertices[v++] = ((float)j / (float)lines) * scale;
    }
  }

  size_t k = 0;
  for (uint32_t j = 0; j < lines; ++j) {
    for (uint32_t i = 0; i < lines; ++i) {
      const uint32_t row1 = j * rowSize;
      const uint32_t row2 = (j + 1) * rowSize;
      for (uint32_t index : {row1 + i, row1 + i + 1, row1 + i + 1, row2 + i + 1,
                             row2 + i + 1, row2 + i, row2 + i, row1 + i})
        indices[k++] = index;
    }
  }
  return mesh;
}
} // namespace

Application::Application()
    : DH::GraphicsApp("Space Visualiser", 1280, 800,
                      DH::FramebufferSpecification{
                          800,
                          600,
                          1,
                          {DH::FramebufferAttachment(DH::Format::RGBA8),
                           DH::FramebufferAttachment(DH::Format::D24S8)}}) {}

Application::~Application() = default;

bool Application::OnInit() {
  GRAPHICS_APP_INIT_IMGUI_CTX

  // The viewport fills the window, under the heads-up display (see
  // RenderViewportWindow), rather than being docked beside the controls
  mRenderViewport = false;
  mViewportName = "###Viewport";
  m_ImGuiLayer->SetDockspaceEnabled(false);
  // The interface stays inside the main window
  ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;

  // The interface's fonts and look. ImGui works in points on macOS (where the
  // display's scale is the framebuffer's) and in pixels elsewhere.
#ifdef __APPLE__
  const float interfaceScale = 1.0f;
#else
  const float interfaceScale = std::max(mWindow->GetContentScaling().x, 1.0f);
#endif
  UI::LoadFonts(interfaceScale);
  UI::ApplyTheme(interfaceScale);

  std::cout << "Space Visualiser running on " << mVersionStr << " ("
            << mVendorStr << ")\n";
  std::cout << "Textures are loaded from \"" << GetTextureDirectory().string()
            << "\"\n";

  // Keep the window layout (the developer window's) in the settings directory
  const std::filesystem::path settingsDirectory = GetSettingsDirectory();
  std::error_code error;
  std::filesystem::create_directories(settingsDirectory, error);
  imguiIniPath = (settingsDirectory / "imgui.ini").string();
  settingsPath = settingsDirectory / "settings.ini";
  firstRun = !std::filesystem::exists(settingsPath, error);
  savedSettings = ReadSettings(settingsPath);
  ImGui::GetIO().IniFilename = imguiIniPath.c_str();

  camera.SetCentrePosition(glm::vec3(0.0f));
  Trackpad::Install();

  // The scene is created and loaded over the next few frames, behind the splash
  // screen
  splashScreen = umake<SplashScreen>();

  // Shared scene resources
  sceneContext.targetLayout = mViewportFramebuffer->GetLayout();

  const FrameUniforms frameUniforms{};
  frameUniformBuffer =
      DH::Buffer::Create({sizeof(FrameUniforms), DH::BufferUsage::Uniform,
                          DH::BufferMemory::Dynamic},
                         &frameUniforms);
  sceneContext.frameLayout =
      DH::BindGroupLayout::Create({{0, DH::ShaderResourceType::UniformBuffer,
                                    DH::ShaderStage::AllGraphics}});
  sceneContext.frameGroup = DH::BindGroup::Create(
      sceneContext.frameLayout,
      {DH::BindGroupEntry::UniformBuffer(0, frameUniformBuffer)});

  DH::SamplerDesc mapSampler;
  mapSampler.mipmapMode = DH::MipmapMode::Linear;
  mapSampler.addressU = DH::AddressMode::Repeat;
  mapSampler.addressV = DH::AddressMode::Repeat;
  sceneContext.mapSampler = DH::Sampler::Create(mapSampler);

  DH::SamplerDesc ringSampler;
  ringSampler.mipmapMode = DH::MipmapMode::Linear;
  ringSampler.addressU = DH::AddressMode::ClampToBorder;
  ringSampler.addressV = DH::AddressMode::ClampToBorder;
  ringSampler.borderColour = DH::BorderColour::TransparentBlack;
  sceneContext.ringSampler = DH::Sampler::Create(ringSampler);

  sceneContext.clampSampler = DH::Sampler::Create(DH::SamplerDesc{});

  const unsigned char black[4] = {0, 0, 0, 255};
  sceneContext.blackTexture =
      DH::Texture2D::Create({1, 1}, black, DH::Format::RGBA8);

  CreateActions();
  return true;
}

void Application::CreateScene() {
  // Grid
  gridMesh = DH::GPUMesh::Create(CreateGridLines(1.0f, GRID_LINES));
  DH::GraphicsPipelineDesc gridDesc;
  gridDesc.vertexShader = Shaders::Create("Grid.vert");
  gridDesc.fragmentShader = Shaders::Create("Grid.frag");
  gridDesc.vertexBindings = gridMesh->GetVertexBindings();
  gridDesc.vertexAttributes = gridMesh->GetVertexAttributes();
  gridDesc.topology = DH::PrimitiveTopology::Lines;
  // Faded transparent lines that never hide what is behind them
  gridDesc.depth = {true, false, DH::CompareOp::Less};
  gridDesc.blend = DH::BlendPreset::Alpha;
  gridDesc.targetLayout = sceneContext.targetLayout;
  gridDesc.bindGroupLayouts = {sceneContext.frameLayout};
  gridDesc.pushConstantSize = sizeof(GridPushConstants);
  gridPipeline = DH::GraphicsPipeline::Create(gridDesc);
  orbitRenderer = umake<OrbitRenderer>(sceneContext);
  skyLines = umake<SkyLinesRenderer>(sceneContext);
  cometRenderer = umake<CometRenderer>(sceneContext);

  // The solar system
  starRenderer = make<StarRenderer>(sceneContext);
  planetRenderer = make<PlanetRenderer>(sceneContext);
  solarSystem = umake<Universe::PlanetarySystem>(starRenderer, planetRenderer);

  // The Sun, planets and moons where they are today, to scale
  for (const Universe::SolarSystemBody &body :
       Universe::CreateSolarSystem(*solarSystem, Universe::DaysSinceJ2000Now()))
    namedBodies.push_back({body.name, body.body, body.parent});
  lightSource = namedBodies.front().body;

  RecordDefaultSettings();
  ApplySettings();
  BuildSearchIndex();

  // Start at a date (YYYY-MM-DD or YYYY-MM-DD HH:MM), paused if SV_PAUSE is set
  if (const char *date = std::getenv("SV_DATE")) // DEBUGHOOK
  {
    if (const std::optional<double> days = ParseDate(date))
      SetDate(*days);
  }
  if (std::getenv("SV_PAUSE")) // DEBUGHOOK
    paused = true;
  // Show the stars' surfaces this way (by index)
  if (const char *view = std::getenv("SV_STAR_VIEW")) // DEBUGHOOK
    starRenderer->surfaceView =
        (StarSurfaceView)std::clamp(std::atoi(view), 0, 3);
  // Show the constellations and a sky grid (by index)
  if (const char *grid = std::getenv("SV_SKY_GRID")) // DEBUGHOOK
  {
    showConstellations = true;
    skyGrid = (SkyGrid)std::clamp(std::atoi(grid), 0, (int)SkyGrid::Count - 1);
  }

  // Start at Earth
  for (const NamedBody &namedBody : namedBodies) {
    if (namedBody.name == (std::getenv("SV_START") ? std::getenv("SV_START")
                                                   : "Earth")) // DEBUGHOOK
    {
      followBody = namedBody.body;
      infoBody = (size_t)(&namedBody - namedBodies.data());
      cameraOrigin = followBody->GetPosition();
      camera.SetZoom((std::getenv("SV_ZOOM")
                          ? (float)std::atof(std::getenv("SV_ZOOM"))
                          : GO_TO_ZOOM) *
                     followBody->GetScale().x);
      if (std::getenv("SV_TURN")) {
        float p = 0, y = 0;
        std::sscanf(std::getenv("SV_TURN"), "%f,%f", &p, &y);
        TurnCamera(camera, p, y);
      }
    }
  }
  solarSystem->SetRenderOrigin(cameraOrigin);
  camera.UpdateCamera(0.0f);
  UpdateProjectionMatrix();

  // Open the interface's windows (a comma separated list of settings, help,
  // browse, developer, hidden, or search=<text>)
  if (const char *ui = std::getenv("SV_UI")) // DEBUGHOOK
  {
    const std::string list = ui;
    showSettings = list.find("settings") != std::string::npos;
    showHelp = list.find("help") != std::string::npos;
    showBrowse = list.find("browse") != std::string::npos;
    showDeveloper |= list.find("developer") != std::string::npos;
    hudHidden = list.find("hidden") != std::string::npos;
    if (const size_t search = list.find("search="); search != std::string::npos) {
      const std::string text = list.substr(search + 7, list.find(',', search) - search - 7);
      std::snprintf(landmarkFilter.data(), landmarkFilter.size(), "%s", text.c_str());
      searchOpen = true;
    }
  }

  // Start in the galaxy test with this preset (by index), at SV_ZOOM (pc),
  // turned by SV_TURN
  if (const char *galaxy = std::getenv("SV_GALAXY")) // DEBUGHOOK
  {
    SetSceneMode(SceneMode::Galaxy);
    SetGalaxyType((GalaxyType)std::clamp(std::atoi(galaxy), 0,
                                         (int)GalaxyType::Count - 1));
    if (std::getenv("SV_ZOOM")) {
      camera.SetZoom((float)std::atof(std::getenv("SV_ZOOM")));
      UpdateProjectionMatrix();
    }
    if (std::getenv("SV_TURN")) {
      float p = 0, y = 0;
      std::sscanf(std::getenv("SV_TURN"), "%f,%f", &p, &y);
      TurnCamera(camera, p, y);
    }
  }

  // Start in the black hole or pulsar test with this system (by index), at
  // SV_ZOOM (Schwarzschild radii), turned by SV_TURN
  if (const char *system = std::getenv("SV_COMPACT")) // DEBUGHOOK
  {
    const CompactSystemType type = (CompactSystemType)std::clamp(
        std::atoi(system), 0, (int)CompactSystemType::Count - 1);
    SetSceneMode(IsBlackHoleSystem(type) ? SceneMode::BlackHole
                                         : SceneMode::Pulsar);
    SetCompactSystemType(type);
    if (std::getenv("SV_ZOOM"))
      camera.SetZoom((float)std::atof(std::getenv("SV_ZOOM")));
    if (std::getenv("SV_TURN")) {
      float p = 0, y = 0;
      std::sscanf(std::getenv("SV_TURN"), "%f,%f", &p, &y);
      TurnCamera(camera, p, y);
    }
    UpdateProjectionMatrix();
  }
  // Start in the star test with this system (by index)
  if (const char *stars = std::getenv("SV_STARS")) // DEBUGHOOK
  {
    SetSceneMode(SceneMode::Stars);
    SetStarSystemType((StarSystemType)std::clamp(
        std::atoi(stars), 0, (int)StarSystemType::Count - 1));
  }

  // The catalogues (stars, galaxies, nebulae and pulsars) load in the
  // background
  pendingCatalogue = std::async(std::launch::async, []() {
    return LoadCatalogue(GetCatalogueDirectory());
  });
}

void Application::OnDestroy() {
  Trackpad::Uninstall();
  if (loadStage >= LoadStage::LoadTextures)
    SaveSettings();

  // GPU resources must be released before Dahlia destroys the device
  DH::GPUContext::Get()->WaitIdle();
  splashScreen.reset();
  if (pendingCatalogue.valid())
    pendingCatalogue.wait();
  universeRenderer.reset();
  catalogue.reset();
  galaxyRenderer.reset();
  blackHoleRenderer.reset();
  pulsarRenderer.reset();
  nebulaRenderer.reset();
  starSystemRenderer.reset();
  namedBodies.clear();
  lightSource.reset();
  solarSystem.reset();
  planetRenderer.reset();
  starRenderer.reset();
  orbitRenderer.reset();
  smallBodyRenderer.reset();
  cometRenderer.reset();
  skyLines.reset();
  gridPipeline.reset();
  gridMesh.reset();
  sceneContext = SceneContext{};
  frameUniformBuffer.reset();

  DH::GraphicsApp::OnDestroy();
}

void Application::UpdateProjectionMatrix() {
  const float width = (float)mViewportFramebuffer->GetWidth();
  const float height = (float)mViewportFramebuffer->GetHeight();
  if (width <= 0.0f || height <= 0.0f)
    return;

  // Fit the near and far planes to the bodies (in render coordinates, around
  // the camera), so the depth buffer's precision is spent where the nearest
  // body is
  const glm::vec3 &eye = camera.GetActualPosition();
  if (sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar ||
      sceneMode == SceneMode::Nebula || sceneMode == SceneMode::Stars) {
    // Only the frame's camera is used (each pixel's ray is traced or marched),
    // so the planes are nominal
    const float fieldOfView =
        sceneMode == SceneMode::Nebula ? GetNebulaPreset(nebulaType).fieldOfView
        : sceneMode == SceneMode::Stars ? STAR_FOV
                                        : COMPACT_OBJECT_FOV;
    projectionMatrix =
        glm::perspective(glm::radians(fieldOfView), width / height,
                         MIN_NEAR_PLANE, 10.0f * GetMaxZoom());
    return;
  }
  if (sceneMode == SceneMode::Galaxy) {
    // Nothing is depth tested, so the planes need only take in the whole galaxy
    const float nearPlane =
        std::max(GALAXY_NEAR_PLANE_FRACTION * camera.GetZoom(), MIN_NEAR_PLANE);
    const float farPlane =
        glm::length(eye + glm::vec3(cameraOrigin)) + GALAXY_EXTENT;
    projectionMatrix =
        glm::perspective(glm::radians(GetGalaxyPreset(galaxyType).fieldOfView),
                         width / height, nearPlane, farPlane);
    return;
  }
  float nearest = camera.GetZoom(), farthest = camera.GetZoom();
  if (solarSystem != nullptr) {
    for (const sRef<CelestrialBody> &body : solarSystem->GetBodies()) {
      const float distance = glm::distance(body->GetTranslation(), eye);
      const float radius = body->GetScale().x;
      nearest = std::min(nearest, distance - GetOuterRadius(*body) *
                                                 BODY_SURFACE_EXTENT);
      farthest = std::max(farthest, distance + radius * BODY_BOUNDING_EXTENT);
    }
    // And all of each orbit drawn
    if (showOrbits && sceneMode == SceneMode::SolarSystem) {
      for (const OrbitRenderer::Line &line : orbitLines) {
        if (line.opacity <= 0.0f)
          continue;
        const glm::vec3 centre(line.body + line.ellipse.CentreFromBody() -
                               cameraOrigin);
        farthest = std::max(farthest, glm::distance(centre, eye) +
                                          (float)line.ellipse.semiMajorAxis);
      }
    }
  }
  const float nearPlane =
      std::max(NEAR_PLANE_FRACTION * nearest, MIN_NEAR_PLANE);
  const float farPlane = std::max(1.5f * farthest, 10.0f * nearPlane);
  projectionMatrix =
      glm::perspective(glm::radians(FOV), width / height, nearPlane, farPlane);
}

void Application::OnViewportResize() {
  GraphicsApp::OnViewportResize();
  UpdateProjectionMatrix();
}

void Application::MoveTo(const sRef<CelestrialBody> &body, const float zoom) {
  camera.StopKeyMovement();
  travelBody = body;
  travelBodyPosition = body->GetPosition();
  travelZoom = zoom;
  isTravelling = true;
  followBody = nullptr;
}

void Application::MoveTo(const glm::dvec3 &point, const float zoom) {
  camera.StopKeyMovement();
  travelBody = nullptr;
  travelPoint = point;
  travelBodyPosition = point;
  travelZoom = zoom;
  isTravelling = true;
  followBody = nullptr;
}

void Application::StopFollowing() {
  isTravelling = false;
  followBody = nullptr;
  starFocus.reset();
}

float Application::GetMinZoom() const {
  if (sceneMode == SceneMode::Galaxy)
    return GALAXY_MIN_ZOOM;
  if (sceneMode == SceneMode::BlackHole)
    return BLACK_HOLE_MIN_ZOOM;
  if (sceneMode == SceneMode::Pulsar)
    return PULSAR_MIN_ZOOM;
  if (sceneMode == SceneMode::Nebula)
    return NEBULA_MIN_ZOOM;
  if (sceneMode == SceneMode::Stars) {
    const float radius = starFocus.has_value()
                             ? starSystemRenderer->GetNodeRadius(*starFocus)
                             : 0.0f;
    return std::max(STAR_MIN_ZOOM, STAR_MIN_ZOOM_PER_RADIUS * radius);
  }
  const sRef<CelestrialBody> &body = isTravelling ? travelBody : followBody;
  float minZoom =
      body != nullptr
          ? std::max(MIN_ZOOM, MIN_ZOOM_PER_RADIUS * GetOuterRadius(*body))
          : MIN_ZOOM;
  // Outside a black hole's horizon (or a neutron star) the camera is centred on
  if (showUniverse && universeRenderer != nullptr) {
    const glm::dvec3 centre = GetUniverseCentre();
    minZoom = std::max(minZoom, (float)(universeRenderer->GetMinZoom(centre) *
                                        PARSEC_IN_UNITS));
  }
  return minZoom;
}

float Application::GetMaxZoom() const {
  switch (sceneMode) {
  case SceneMode::Galaxy:
    return GALAXY_MAX_ZOOM;
  case SceneMode::BlackHole:
  case SceneMode::Pulsar:
    return COMPACT_OBJECT_MAX_ZOOM;
  case SceneMode::Nebula:
    return NEBULA_MAX_ZOOM;
  case SceneMode::Stars:
    return STAR_MAX_ZOOM;
  default:
    return MAX_ZOOM;
  }
}

void Application::UpdateCamera(const float deltaTime) {
  // W/A/S/D move the camera's centre relative to where it is looking
  // (Camera3D::GetKeyDirection: forwards and backwards along its view, and to
  // its left and right), any number held together (GraphicsApp::IsKeyHeld), at
  // a speed in proportion to the zoom so they work at any scale. The camera
  // eases up to speed and back to rest (Camera3D::UpdateKeyMovement, called
  // every frame so it can slow down after the keys are released). They work
  // while the viewport is focused or under the cursor, and no text is being
  // typed (ImGui's WantCaptureKeyboard is set whenever any of its windows is
  // focused, the viewport included, as keyboard navigation is enabled).
  const ImGuiIO &io = ImGui::GetIO();
  glm::vec3 keyDirection(0.0f);
  if ((mIsViewportFocused || isViewportHovered) && !io.WantTextInput)
    keyDirection = camera.GetKeyDirection(
        IsKeyHeld(DH::KeyCode::K_W), IsKeyHeld(DH::KeyCode::K_S),
        IsKeyHeld(DH::KeyCode::K_A), IsKeyHeld(DH::KeyCode::K_D));
  float keySpeed = 0.0f;
  if (glm::length(keyDirection) > 1e-6f) {
    StopFollowing();
    // No faster than the distance to the nearest body's surface allows, so the
    // camera slows as it nears one (to see its surface close up) rather than
    // flying through it
    float distance = camera.GetZoom();
    if (sceneMode == SceneMode::SolarSystem && solarSystem != nullptr) {
      for (const sRef<CelestrialBody> &body : solarSystem->GetBodies()) {
        const float surface =
            glm::distance(body->GetTranslation(), camera.GetActualPosition()) -
            body->GetScale().x;
        if (surface > 0.0f)
          distance = std::min(distance, surface);
      }
    }
    keySpeed = KEY_MOVE_SPEED * std::max(distance, MIN_ZOOM);
  }
  camera.UpdateKeyMovement(keyDirection, keySpeed, deltaTime);

  // Pinch to zoom (consumed even when not over the viewport so it doesn't build
  // up)
  const float magnification = Trackpad::ConsumeMagnification();
  if (magnification != 0.0f && isViewportHovered)
    ZoomBy(magnification * PINCH_ZOOM_SCALE);

  camera.SetPosAcc(PAN_ACCELERATION_PER_ZOOM *
                   std::max(camera.GetZoom(), MIN_ZOOM));

  // Move the render origin to the camera's centre, so the camera's own (float)
  // coordinates stay small wherever it is in the solar system
  cameraOrigin += glm::dvec3(camera.GetCentrePosition());
  camera.SetCentrePosition(glm::vec3(0.0f));

  if (isTravelling) {
    // Carried along with the body, then towards it, zooming in proportion.
    // Easing towards a moving body alone would trail it by a distance
    // proportional to its speed (tens of its radii at higher time scales),
    // never arriving.
    const glm::dvec3 target =
        travelBody != nullptr ? travelBody->GetPosition() : travelPoint;
    const bool far = glm::distance(cameraOrigin, target) >
                     FAR_TRAVEL * Universe::AU_IN_UNITS;
    const double t = 1.0 - std::pow(1.0 - (far ? FAR_TRAVEL_RATE : TRAVEL_RATE),
                                    deltaTime * 60.0);
    cameraOrigin += target - travelBodyPosition;
    travelBodyPosition = target;
    // Far journeys zoom out to keep the destination in view, moving only as
    // fast as the zoom allows, then zoom in to it
    const double remaining = glm::distance(cameraOrigin, target);
    double goalZoom = travelZoom, move = t;
    if (far) {
      goalZoom = std::max(goalZoom, FAR_TRAVEL_ZOOM * remaining);
      move = t * std::clamp((double)camera.GetZoom() /
                                (FAR_TRAVEL_ZOOM * remaining),
                            0.0, 1.0);
    }
    cameraOrigin = glm::mix(cameraOrigin, target, move);
    const float zoom = (float)std::exp(
        glm::mix(std::log((double)camera.GetZoom()), std::log(goalZoom), t));

    // (Or within a few of the doubles' steps there: far from the Sun they are
    // coarser than the zoom of a black hole or neutron star close up, so easing
    // would stall short of it)
    constexpr double THRESHOLD = 1e-3;
    const double precision = 8.0 * std::numeric_limits<double>::epsilon() *
                             glm::length(target);
    if (glm::distance(cameraOrigin, target) <
            std::max(THRESHOLD * travelZoom, precision) &&
        std::abs(std::log(zoom / travelZoom)) < THRESHOLD) {
      isTravelling = false;
      followBody = travelBody;
      cameraOrigin = target;
      camera.SetZoom(travelZoom);
    } else {
      camera.SetZoom(zoom);
    }
  } else {
    if (followBody != nullptr)
      cameraOrigin = followBody->GetPosition();
    if (sceneMode == SceneMode::Stars && starFocus.has_value())
      cameraOrigin = starSystemRenderer->GetNodePosition(*starFocus);
    // Never inside the body being followed or past the solar system (travel
    // eases into its own zoom, so is left alone)
    camera.SetZoom(std::clamp(camera.GetZoom(), GetMinZoom(), GetMaxZoom()));
  }

  camera.UpdateCamera(deltaTime);

  // Back in the solar system, its own coordinates are precise enough (and the
  // Sun's wobble about its barycentre shows). Not while setting out from it.
  if (sceneMode == SceneMode::SolarSystem && universeAnchor.has_value() &&
      !isTravelling &&
      GetSunDistance() < SOLAR_SYSTEM_EXTENT * Universe::AU_IN_UNITS)
    universeAnchor.reset();
}

void Application::ClearViewport(DH::CommandList &cmd) {
  DH::RenderPassDesc pass;
  pass.target = mViewportFramebuffer.get();
  pass.clearColour = {0.0f, 0.0f, 0.0f, 1.0f};
  cmd.BeginRenderPass(pass);
  cmd.EndRenderPass();
}

void Application::OnRender(DH::CommandList &cmd) {
  if (splashScreen != nullptr) {
    splashScreen->Update(mDeltaTime);
    if (splashScreen->IsFinished()) {
      // Its icon may still be in use by the frame in flight
      DH::GPUContext::Get()->WaitIdle();
      splashScreen.reset();
    }
  }

  // Each slow loading step runs in its own frame, while the last frame (showing
  // the splash screen and what it is waiting for) is on screen
  switch (loadStage) {
  case LoadStage::Start:
    loadStage = LoadStage::CreateScene;
    ClearViewport(cmd);
    return;
  case LoadStage::CreateScene:
    CreateScene();
    loadStage = LoadStage::Precompute;
    ClearViewport(cmd);
    return;
  case LoadStage::Precompute:
    // PlanetRenderer::Prepare precomputes the atmospheres in this frame
    loadStage = LoadStage::LoadTextures;
    break;
  default:
    break;
  }

  // Take a screenshot this many seconds after loading
  if (const char *after = std::getenv("SV_SCREENSHOT")) // DEBUGHOOK
  {
    static bool taken = false;
    if (!taken && loadStage == LoadStage::Loaded &&
        ImGui::GetTime() > std::atof(after)) {
      taken = true;
      screenshotRequested = true;
    }
  }
  if (screenshotRequested) {
    screenshotRequested = false;
    SaveScreenshot();
  }

  // The first frame's delta covers start up, and the atmosphere precompute
  // makes a long frame; clamp so the camera and simulation don't jump
  const double frameTime = std::min(mDeltaTime, MAX_FRAME_TIME);
  const float deltaTime = (float)frameTime;
  animationTime += ANIMATION_SPEED * frameTime;

  // The simulation first, so the camera follows a body to where it is this
  // frame
  if (!paused)
    solarSystem->Update(frameTime * timeDirection * daysPerSecond *
                        SECONDS_PER_DAY);
  if (sceneMode == SceneMode::Stars)
    starSystemRenderer->Update(frameTime);
  UpdateCamera(deltaTime);
  UpdateExposureAdaptation(deltaTime);
  if (sceneMode == SceneMode::SolarSystem) {
    solarSystem->SetRenderOrigin(cameraOrigin);
    UpdateOrbitLines();
  }
  UpdateProjectionMatrix();

  const glm::mat4 &view = camera.GetViewMatrix();
  viewProjection = projectionMatrix * view;
  FrameUniforms frame;
  frame.viewProjection = viewProjection;
  frame.view = view;
  frame.projection = projectionMatrix;
  frame.cameraPosition = glm::vec4(camera.GetActualPosition(), 1.0f);
  frame.cameraCentre = glm::vec4(camera.GetCentrePosition(), 1.0f);
  frame.sun =
      glm::vec4(lightSource->GetTranslation(), lightSource->GetScale().x);
  frame.times =
      glm::vec4((float)animationTime, (float)animationTime * 0.05f, 0.0f, 0.0f);
  frame.display = glm::vec4(GetSolarSystemExposure(), 0.0f, auroraBrightness,
                            (float)GetDisplaySettings().toneMap);
  if (sceneMode == SceneMode::Galaxy) {
    RenderGalaxyTest(cmd, frame);
    return;
  }
  if (sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar) {
    RenderCompactObjectTest(cmd, frame, frameTime);
    return;
  }
  if (sceneMode == SceneMode::Nebula) {
    RenderNebulaTest(cmd, frame, frameTime);
    return;
  }
  if (sceneMode == SceneMode::Stars) {
    RenderStarTest(cmd, frame);
    return;
  }
  SetOccluders(frame);
  frameUniformBuffer->Update(&frame, sizeof(frame));

  // Atmosphere precomputation and texture uploads happen outside the scene pass
  planetRenderer->Prepare(cmd);

  // The universe behind the solar system (once its catalogues have loaded)
  if (catalogue == nullptr && pendingCatalogue.valid() &&
      pendingCatalogue.wait_for(std::chrono::seconds(0)) ==
          std::future_status::ready) {
    catalogue = umake<Catalogue>(pendingCatalogue.get());
    for (const std::string &line : catalogue->report)
      std::cout << "Catalogue: " << line << '\n';
    universeRenderer = umake<UniverseRenderer>(sceneContext, *catalogue);
    universeRenderer->starRenderer = starRenderer;
    smallBodyRenderer =
        umake<SmallBodyRenderer>(sceneContext, catalogue->smallBodies);
    catalogue->smallBodies = {};
    skyLines->SetConstellations(catalogue->constellations);
    for (const Constellation &constellation : catalogue->constellations)
      constellationLabels.push_back(
          {constellation.name, constellation.labelDirection});
    catalogue->constellations = {};
    catalogue->clusters = {};
    catalogue->planetarySystems = {};
    catalogue->starsByHip = {};
    catalogue->starsByHd = {};
    // (The settings of the renderers just made)
    RecordDefaultSettings();
    ApplySettings();
    // Only the landmarks are kept: the rest is on the GPU
    catalogue->stars = {};
    catalogue->compactSources = {};
    catalogue->nebulae = {};
    catalogue->galaxies = {};
    BuildSearchIndex();
    // Go to the first landmark whose name has this in it
    if (const char *name = std::getenv("SV_LANDMARK")) // DEBUGHOOK
    {
      for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
        const CatalogueLandmark &landmark = catalogue->landmarks[i];
        if (landmark.name.find(name) != std::string::npos) {
          std::cout << "Going to " << landmark.name << std::endl;
          if (const char *zoom = std::getenv("SV_ZOOM")) // pc
            MoveTo(lightSource->GetPosition() +
                       landmark.position * PARSEC_IN_UNITS,
                   (float)(std::atof(zoom) * PARSEC_IN_UNITS));
          else
            GoToLandmark(i);
          break;
        }
      }
    }
  }
  const bool drawUniverse = showUniverse && universeRenderer != nullptr;
  if (drawUniverse)
    RenderUniverse(cmd, frameTime);
  if (!IsSolarSystemShown()) {
    if (!drawUniverse)
      ClearViewport(cmd);
    if (GetSkyLinesPresence() > 0.0f) {
      DH::RenderPassDesc linesPass;
      linesPass.target = mViewportFramebuffer.get();
      linesPass.colourLoadOp = DH::LoadOp::Load;
      cmd.BeginRenderPass(linesPass);
      RenderSkyLines(cmd);
      cmd.EndRenderPass();
    }
    return;
  }

  const glm::vec3 &cameraPosition = camera.GetActualPosition();
  planetRenderer->PopulateDistanceCache(cameraPosition);
  starRenderer->PopulateDistanceCache(cameraPosition);

  DH::RenderPassDesc pass;
  pass.target = mViewportFramebuffer.get();
  pass.clearColour = {0.0f, 0.0f, 0.0f, 1.0f};
  // Over the universe
  pass.colourLoadOp = drawUniverse ? DH::LoadOp::Load : DH::LoadOp::Clear;
  cmd.BeginRenderPass(pass);

  // (Before the frame uniforms are bound: the sky's lines need none)
  RenderSkyLines(cmd);
  cmd.BindGroup(0, *sceneContext.frameGroup);

  if (showGrid)
    RenderGrid(cmd);

  // Draw the furthest kind of body first so blending (coronas, atmospheres)
  // composites correctly
  const float pixelAngle =
      2.0f * std::tan(glm::radians(FOV) * 0.5f) /
      (float)std::max<size_t>(mViewportFramebuffer->GetHeight(), 1);
  auto RenderPlanets = [&]() {
    planetRenderer->Render(cmd, polygonMode, cameraPosition, pixelAngle);
  };
  auto RenderStars = [&]() { starRenderer->Render(cmd, polygonMode); };
  if (planetRenderer->GetClosestDistance() <=
      starRenderer->GetClosestDistance()) {
    RenderStars();
    RenderPlanets();
  } else {
    RenderPlanets();
    RenderStars();
  }

  // Over the bodies, so those in front of them hide them
  if (showOrbits)
    orbitRenderer->Render(cmd, orbitLines, cameraOrigin);
  if (showSmallBodies && smallBodyRenderer != nullptr) {
    SmallBodyRenderer::View view;
    view.sun = lightSource->GetTranslation();
    view.days = solarSystem->GetTime();
    view.auInUnits = (float)Universe::AU_IN_UNITS;
    view.zoom = (float)(camera.GetZoom() / Universe::AU_IN_UNITS);
    view.viewport = glm::vec2((float)mViewportFramebuffer->GetWidth(),
                              (float)mViewportFramebuffer->GetHeight());
    view.opacity = GetSolarSystemPresence();
    smallBodyRenderer->Render(cmd, view);
  }
  {
    // The comets' nuclei, and (if shown) their comae and tails
    std::vector<const Comet *> comets;
    for (const NamedBody &namedBody : namedBodies) {
      if (namedBody.body->GetType() == CelestrialBodyType::Comet)
        comets.push_back(static_cast<const Comet *>(namedBody.body.get()));
    }
    CometRenderer::View view;
    view.sun = lightSource->GetTranslation();
    view.camera = cameraPosition;
    view.pixelAngle = pixelAngle;
    view.opacity = GetSolarSystemPresence();
    view.showTails = showCometTails;
    cometRenderer->Render(cmd, comets, view);
  }

  // The Sun's glare when it is far away, over everything (fading out as the
  // universe draws the Sun as one of its stars)
  const glm::vec2 viewportSize((float)mViewportFramebuffer->GetWidth(),
                               (float)mViewportFramebuffer->GetHeight());
  const float flareIntensity = starRenderer->flareIntensity;
  if (drawUniverse)
    starRenderer->flareIntensity *= 1.0f - universeView.sunVisibility;
  starRenderer->RenderFlares(cmd,
                             FlareView{viewProjection, cameraPosition,
                                       projectionMatrix[1][1], viewportSize},
                             solarSystem->GetBodies());
  starRenderer->flareIntensity = flareIntensity;

  cmd.EndRenderPass();
}

void Application::UpdateExposureAdaptation(const float deltaTime) {
  // Auto exposure eases over about this long (s), within these limits
  constexpr float ADAPTATION_TIME = 0.6f;
  constexpr float MIN_ADAPTATION = 0.4f, MAX_ADAPTATION = 20.0f;
  float target = 1.0f;
  const sRef<CelestrialBody> &focus = isTravelling ? travelBody : followBody;
  if (GetDisplaySettings().autoExposure && focus != nullptr &&
      focus != lightSource) {
    const double distance =
        glm::distance(focus->GetPosition(), lightSource->GetPosition()) /
        Universe::AU_IN_UNITS;
    target = std::clamp((float)std::pow(distance, 0.7), MIN_ADAPTATION,
                        MAX_ADAPTATION);
  }
  // In log space, so brightening and darkening take as long
  const float t = 1.0f - std::exp(-deltaTime / ADAPTATION_TIME);
  exposureAdaptation = std::exp(
      glm::mix(std::log(exposureAdaptation), std::log(target), t));
}

float Application::GetSkyLinesPresence() const {
  if (!showConstellations && skyGrid == SkyGrid::None)
    return 0.0f;
  const double parsecs = GetSunDistance() / PARSEC_IN_UNITS;
  const double t = std::clamp((parsecs - SKY_LINES_FADE_START) /
                                  (SKY_LINES_FADE_END - SKY_LINES_FADE_START),
                              0.0, 1.0);
  return (float)(1.0 - t * t * (3.0 - 2.0 * t));
}

void Application::RenderSkyLines(DH::CommandList &cmd) {
  const float presence = GetSkyLinesPresence();
  if (presence <= 0.0f)
    return;
  const glm::mat4 rotation(glm::mat3(camera.GetViewMatrix()));
  skyLines->Render(cmd, projectionMatrix * rotation, skyGrid, presence,
                   showConstellations ? presence : 0.0f);
}

void Application::DrawConstellationLabels() {
  const float presence = GetSkyLinesPresence();
  if (!showConstellations || presence <= 0.0f)
    return;
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const ImU32 colour =
      IM_COL32(150, 185, 245, (int)std::lround(170.0f * presence));
  const glm::mat3 rotation(camera.GetViewMatrix());
  // Not over the solar system's bodies
  const std::vector<glm::vec3> discs =
      IsSolarSystemShown() ? GetBodyDiscs() : std::vector<glm::vec3>();
  for (const auto &[name, direction] : constellationLabels) {
    const glm::vec3 view = rotation * glm::vec3(direction);
    if (view.z >= 0.0f)
      continue; // Behind the camera
    const glm::vec4 clip = projectionMatrix * glm::vec4(view, 0.0f);
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    const ImVec2 textSize = ImGui::CalcTextSize(name.c_str());
    if (point.x < origin.x || point.y < origin.y ||
        point.x > origin.x + size.x || point.y > origin.y + size.y)
      continue;
    bool hidden = false;
    for (const glm::vec3 &disc : discs)
      hidden |= glm::distance(glm::vec2(disc), point) < disc.z;
    if (hidden)
      continue;
    UI::ShadowedText(drawList, 
        ImVec2(point.x - textSize.x * 0.5f, point.y - textSize.y * 0.5f),
        colour, name.c_str());
  }
}

void Application::DrawExoplanetLabels() {
  const ExoplanetRenderer *exoplanets = universeRenderer->GetExoplanets();
  if (exoplanets == nullptr || !universeRenderer->showExoplanets)
    return;
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();
  for (const ExoplanetRenderer::Label &label : exoplanets->GetLabels()) {
    const std::optional<glm::vec2> point = ProjectLandmark(label.position);
    if (!point || point->x < origin.x || point->y < origin.y ||
        point->x > origin.x + size.x || point->y > origin.y + size.y)
      continue;
    UI::ShadowedText(drawList, ImVec2(point->x + 6.0f, point->y - fontSize * 0.5f),
                      IM_COL32(170, 230, 210, 220), label.name.c_str());
  }
}

float Application::GetSolarSystemPresence() const {
  const double sunDistance = GetSunDistance() / Universe::AU_IN_UNITS;
  const double away = std::clamp((sunDistance - SUN_POINT_START) /
                                     (SOLAR_SYSTEM_EXTENT - SUN_POINT_START),
                                 0.0, 1.0);
  return (float)(1.0 - away * away * (3.0 - 2.0 * away));
}

void Application::UpdateOrbitLines() {
  using SV::Maths::Gravity::G;
  orbitLines.clear();
  if (!showOrbits)
    return;

  const glm::dvec3 eye =
      cameraOrigin + glm::dvec3(camera.GetActualPosition());
  const float pixelAngle = GetPixelAngle(FOV);
  const float presence = GetSolarSystemPresence();
  auto Opacity = [&](const OrbitRenderer::Line &line, const float radius) {
    const glm::dvec3 centre = line.body + line.ellipse.CentreFromBody();
    const double pixels =
        line.ellipse.semiMajorAxis /
        std::max(glm::distance(eye, centre), 1e-9) / pixelAngle;
    const float size = glm::smoothstep(ORBIT_MIN_PIXELS, ORBIT_FULL_PIXELS,
                                       (float)std::min(pixels, 1e6));
    const float near =
        glm::smoothstep(ORBIT_NEAR_RADII * radius, ORBIT_FAR_RADII * radius,
                        (float)glm::distance(eye, line.body));
    return presence * size * near;
  };

  // The planet the camera is at or going to (a moon's planet), whose moons'
  // orbits are drawn
  const sRef<CelestrialBody> &focus = isTravelling ? travelBody : followBody;
  std::string focusPlanet;
  for (const NamedBody &namedBody : namedBodies) {
    if (focus != nullptr && namedBody.body == focus)
      focusPlanet = namedBody.parent.empty() ? namedBody.name : namedBody.parent;
  }

  const CelestrialBody &sun = *lightSource;
  const double days = solarSystem->GetTime();
  const CelestrialBody *focusBody = nullptr;
  for (const NamedBody &namedBody : namedBodies) {
    const CelestrialBody &body = *namedBody.body;
    if (namedBody.body == lightSource || !namedBody.parent.empty())
      continue;
    if (namedBody.name == focusPlanet)
      focusBody = &body;
    // The planet's system about the Sun, drawn through the planet itself (off
    // its barycentre by its moons' pull)
    const std::optional<OrbitEllipse> ellipse = OsculatingEllipse(
        body.GetBarycentre() - sun.GetBarycentre(),
        body.GetVelocity() - sun.GetVelocity(),
        G * (sun.GetMass() + body.GetSystemMass()));
    if (!ellipse)
      continue;
    OrbitRenderer::Line line;
    line.body = body.GetPosition();
    line.ellipse = *ellipse;
    const bool dwarf = IsDwarfPlanet(namedBody.name);
    const bool comet = body.GetType() == CelestrialBodyType::Comet;
    line.colour = comet   ? COMET_ORBIT_COLOUR
                  : dwarf ? DWARF_PLANET_ORBIT_COLOUR
                          : PLANET_ORBIT_COLOUR;
    line.opacity = ORBIT_OPACITY * (dwarf || comet ? 0.8f : 1.0f) *
                   Opacity(line, body.GetScale().x);
    orbitLines.push_back(line);
  }

  if (focusBody == nullptr)
    return;
  for (const NamedBody &namedBody : namedBodies) {
    if (namedBody.parent != focusPlanet ||
        namedBody.body->GetType() != CelestrialBodyType::Moon)
      continue;
    const auto &moon = static_cast<const Moon &>(*namedBody.body);
    const Universe::MoonData &data = moon.GetData();
    if (!data.regular && namedBody.body != focus)
      continue;
    // Its velocity from its orbit's offsets a little either side of now
    const double period =
        360.0 / std::max(std::abs(data.meanLongitudeRate), 1e-9);
    const double step = period / 2000.0;
    const glm::dvec3 offset = moon.GetOrbitOffset(days);
    const glm::dvec3 velocity =
        (moon.GetOrbitOffset(days + step) - moon.GetOrbitOffset(days - step)) /
        (2.0 * step) * Universe::METRES_PER_UNIT / SECONDS_PER_DAY;
    const std::optional<OrbitEllipse> ellipse = OsculatingEllipse(
        offset, velocity, G * (focusBody->GetMass() + moon.GetMass()));
    if (!ellipse)
      continue;
    OrbitRenderer::Line line;
    line.body = moon.GetPosition();
    line.ellipse = *ellipse;
    line.colour = MOON_ORBIT_COLOUR;
    line.opacity = MOON_ORBIT_OPACITY * Opacity(line, moon.GetScale().x);
    orbitLines.push_back(line);
  }
}

void Application::RenderGrid(DH::CommandList &cmd) {
  const double level =
      std::log10(std::max(camera.GetZoom(), MIN_ZOOM) / GRID_SPACINGS_PER_ZOOM);
  const double fineSpacing = std::pow(10.0, std::floor(level));
  // Fading out as the camera leaves the solar system (where the universe takes
  // over)
  const float gridOpacity = GRID_OPACITY * GetSolarSystemPresence();
  const float fineOpacity =
      gridOpacity * (1.0f - (float)(level - std::floor(level)));

  // Lines on multiples of the spacing in the solar system's coordinates (so
  // they stay put as the camera moves), in the ecliptic (y = 0), around the
  // camera's centre
  const glm::dvec3 centre =
      cameraOrigin + glm::dvec3(camera.GetCentrePosition());
  cmd.BindPipeline(*gridPipeline);
  for (const auto &[spacing, opacity] :
       {std::pair{fineSpacing, fineOpacity},
        std::pair{10.0 * fineSpacing, gridOpacity}}) {
    const double halfSize = 0.5 * GRID_LINES * spacing;
    const glm::dvec3 corner(
        std::floor(centre.x / spacing) * spacing - halfSize, 0.0,
        std::floor(centre.z / spacing) * spacing - halfSize);
    const glm::mat4 transform =
        glm::translate(glm::vec3(corner - cameraOrigin)) *
        glm::scale(glm::vec3((float)(GRID_LINES * spacing)));
    cmd.PushConstants(GridPushConstants{
        transform,
        glm::vec4((float)(GRID_FADE_SPACINGS * spacing), opacity, 0.0f, 0.0f)});
    gridMesh->Draw(cmd);
  }
}

std::vector<Application::Setting> Application::GetSettings() {
  std::vector<Setting> settings;
  auto Bool = [&settings](const char *key, bool *value) {
    settings.push_back({key, [value] { return std::string(*value ? "1" : "0"); },
                        [value](const std::string &text) { *value = text == "1"; }});
  };
  auto Float = [&settings](const char *key, float *value, const float min,
                           const float max) {
    settings.push_back({key, [value] { return std::to_string(*value); },
                        [value, min, max](const std::string &text) {
                          const float number = std::strtof(text.c_str(), nullptr);
                          if (std::isfinite(number))
                            *value = std::clamp(number, min, max);
                        }});
  };
  auto Enum = [&settings](const char *key, auto *value, const int count) {
    settings.push_back(
        {key, [value] { return std::to_string((int)*value); },
         [value, count](const std::string &text) {
           *value = (std::remove_reference_t<decltype(*value)>)std::clamp(
               std::atoi(text.c_str()), 0, count - 1);
         }});
  };

  DisplaySettings &display = GetDisplaySettings();
  Enum("toneMap", &display.toneMap, (int)ToneMapOperator::Count);
  Bool("autoExposure", &display.autoExposure);
  Float("exposure", &exposure, 0.0f, 100.0f);
  Float("auroraBrightness", &auroraBrightness, 0.0f, 5.0f);
  Bool("showGrid", &showGrid);
  Bool("showLabels", &showLabels);
  Bool("showOrbits", &showOrbits);
  Bool("showSmallBodies", &showSmallBodies);
  Bool("showCometTails", &showCometTails);
  Bool("showConstellations", &showConstellations);
  Enum("skyGrid", &skyGrid, (int)SkyGrid::Count);
  Float("daysPerSecond", &daysPerSecond, MIN_DAYS_PER_SECOND,
        MAX_DAYS_PER_SECOND);
  Bool("showUniverse", &showUniverse);
  Bool("ui.idleFade", &idleFade);
  Bool("ui.developer", &showDeveloper);
  if (starRenderer != nullptr) {
    StarRenderer &stars = *starRenderer;
    Enum("stars.surfaceView", &stars.surfaceView, 4);
    Float("stars.sunspots", &stars.sunspots, 0.0f, 1.5f);
    Float("stars.hydrogenEmission", &stars.hydrogenEmission, 0.0f, 4.0f);
    Float("stars.solarFlares", &stars.solarFlares, 0.0f, 2.0f);
    Float("stars.flareIntensity", &stars.flareIntensity, 0.0f, 2.0f);
  }
  if (planetRenderer != nullptr)
    Float("faintRingGain", &planetRenderer->diffuseRingGain, 0.0f, 3000.0f);
  if (cometRenderer != nullptr)
    Float("cometGlow", &cometRenderer->brightness, 0.05f, 20.0f);
  if (smallBodyRenderer != nullptr)
    Float("asteroidBrightness", &smallBodyRenderer->brightness, 0.05f, 20.0f);
  if (universeRenderer != nullptr) {
    UniverseRenderer &universe = *universeRenderer;
    Bool("universe.stars", &universe.showStars);
    Bool("universe.milkyWay", &universe.showMilkyWay);
    Bool("universe.galaxies", &universe.showGalaxies);
    Bool("universe.nebulae", &universe.showNebulae);
    Bool("universe.neutronStars", &universe.showNeutronStars);
    Bool("universe.blackHoles", &universe.showBlackHoles);
    Bool("universe.clusters", &universe.showClusters);
    Bool("universe.exoplanets", &universe.showExoplanets);
    Bool("universe.zoomGain", &universe.zoomGain);
    Float("universe.exposure", &universe.exposure, 0.5f, 200.0f);
    Float("universe.starBrightness", &universe.starBrightness, 0.05f, 20.0f);
    Float("universe.milkyWayBrightness", &universe.milkyWayBrightness, 0.0f,
          20.0f);
    Float("universe.solarSystemMilkyWay", &universe.solarSystemMilkyWay,
          0.005f, 1.0f);
    Float("universe.galaxyBrightness", &universe.galaxyBrightness, 0.05f,
          20.0f);
    Float("universe.nebulaBrightness", &universe.nebulaBrightness, 0.05f,
          20.0f);
    Float("universe.clusterBrightness", &universe.clusterBrightness, 0.05f,
          20.0f);
    Float("universe.markers", &universe.markerBrightness, 0.0f, 5.0f);
    Float("universe.bloom", &universe.bloom, 0.0f, 2.0f);
  }
  return settings;
}

void Application::ApplySettings() {
  const std::vector<Setting> settings = GetSettings();
  for (const auto &[key, value] : savedSettings) {
    for (const Setting &setting : settings) {
      if (setting.key == key)
        setting.set(value);
    }
  }
  // The names last gone to from the search, latest first
  if (recentSearches.empty()) {
    for (const auto &[key, value] : savedSettings) {
      if (key == "recent" && !value.empty())
        recentSearches.push_back(value);
    }
  }
  // Bookmarks: name|body|x|y|z|zoom|pitch|yaw|days
  if (bookmarks.empty()) {
    for (const auto &[key, value] : savedSettings) {
      if (key != "bookmark")
        continue;
      std::vector<std::string> fields;
      size_t start = 0;
      while (true) {
        const size_t bar = value.find('|', start);
        fields.push_back(value.substr(start, bar - start));
        if (bar == std::string::npos)
          break;
        start = bar + 1;
      }
      if (fields.size() != 9)
        continue;
      Bookmark bookmark;
      bookmark.name = fields[0];
      bookmark.body = fields[1];
      bookmark.origin = glm::dvec3(std::strtod(fields[2].c_str(), nullptr),
                                   std::strtod(fields[3].c_str(), nullptr),
                                   std::strtod(fields[4].c_str(), nullptr));
      bookmark.zoom = std::strtof(fields[5].c_str(), nullptr);
      bookmark.pitch = std::strtof(fields[6].c_str(), nullptr);
      bookmark.yaw = std::strtof(fields[7].c_str(), nullptr);
      bookmark.days = std::strtod(fields[8].c_str(), nullptr);
      if (std::isfinite(bookmark.zoom) && bookmark.zoom > 0.0f)
        bookmarks.push_back(bookmark);
    }
  }
}

void Application::SaveSettings() {
  SettingsEntries entries;
  const std::vector<Setting> settings = GetSettings();
  for (const Setting &setting : settings)
    entries.emplace_back(setting.key, setting.get());
  // Those whose renderers never loaded (such as without the catalogues) are
  // kept as they were
  for (const auto &[key, value] : savedSettings) {
    if (key == "bookmark" || key == "recent")
      continue;
    bool listed = false;
    for (const Setting &setting : settings)
      listed |= setting.key == key;
    if (!listed)
      entries.emplace_back(key, value);
  }
  for (const Bookmark &bookmark : bookmarks) {
    char text[512];
    std::snprintf(text, sizeof(text), "%s|%s|%.17g|%.17g|%.17g|%.9g|%.9g|%.9g|%.17g",
                  bookmark.name.c_str(), bookmark.body.c_str(),
                  bookmark.origin.x, bookmark.origin.y, bookmark.origin.z,
                  bookmark.zoom, bookmark.pitch, bookmark.yaw, bookmark.days);
    entries.emplace_back("bookmark", text);
  }
  for (const std::string &name : recentSearches)
    entries.emplace_back("recent", name);
  if (!WriteSettings(settingsPath, entries))
    std::cerr << "Couldn't save the settings to \"" << settingsPath.string()
              << "\"\n";
}

void Application::RecordDefaultSettings() {
  for (const Setting &setting : GetSettings()) {
    bool recorded = false;
    for (const auto &[key, value] : defaultSettings)
      recorded |= key == setting.key;
    if (!recorded)
      defaultSettings.emplace_back(setting.key, setting.get());
  }
}

void Application::ResetSettings(const std::initializer_list<const char *> keys) {
  const std::vector<Setting> settings = GetSettings();
  for (const char *key : keys) {
    for (const auto &[defaultKey, value] : defaultSettings) {
      if (defaultKey != key)
        continue;
      for (const Setting &setting : settings) {
        if (setting.key == key)
          setting.set(value);
      }
    }
  }
}

void Application::AddBookmark(std::string name) {
  std::replace(name.begin(), name.end(), '|', '/');
  if (name.empty())
    name = FormatDate(solarSystem->GetTime());
  bookmarks.push_back(MakeBookmark(name));
  ShowToast("Saved the view as \"" + name + "\"", UI::Toasts::Kind::Success);
}

Application::Bookmark Application::MakeBookmark(const std::string &name) const {
  Bookmark bookmark;
  bookmark.name = name;
  const sRef<CelestrialBody> &body = isTravelling ? travelBody : followBody;
  for (const NamedBody &namedBody : namedBodies) {
    if (body != nullptr && namedBody.body == body)
      bookmark.body = namedBody.name;
  }
  bookmark.origin = isTravelling && travelBody == nullptr
                        ? travelPoint
                        : cameraOrigin + glm::dvec3(camera.GetCentrePosition());
  bookmark.zoom = isTravelling ? travelZoom : camera.GetZoom();
  bookmark.pitch = camera.GetPitch();
  bookmark.yaw = camera.GetYaw();
  bookmark.days = solarSystem->GetTime();
  return bookmark;
}

void Application::GoToBookmark(const Bookmark &bookmark) {
  if (sceneMode != SceneMode::SolarSystem)
    SetSceneMode(SceneMode::SolarSystem);
  SetDate(bookmark.days);
  sRef<CelestrialBody> body;
  for (const NamedBody &namedBody : namedBodies) {
    if (!bookmark.body.empty() && namedBody.name == bookmark.body)
      body = namedBody.body;
  }
  if (body != nullptr)
    MoveTo(body, bookmark.zoom);
  else
    MoveTo(bookmark.origin, bookmark.zoom);
  TurnCamera(camera, bookmark.pitch - camera.GetPitch(),
             bookmark.yaw - camera.GetYaw());
}


void Application::SaveScreenshot() {
  // In the user's Pictures folder
#ifdef _WIN32
  const char *home = std::getenv("USERPROFILE");
#else
  const char *home = std::getenv("HOME");
#endif
  const std::filesystem::path directory =
      std::filesystem::path(home != nullptr ? home : ".") / "Pictures" /
      "Space Visualiser";
  std::error_code error;
  std::filesystem::create_directories(directory, error);

  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char name[96];
  std::strftime(name, sizeof(name), "Space Visualiser %Y-%m-%d at %H.%M.%S.png",
                &local);
  const std::filesystem::path path = directory / name;

  // The viewport's colour, as RGB (its alpha isn't meaningful)
  const sRef<DH::Texture2D> texture =
      mViewportFramebuffer->GetAttachmentTexture(0);
  const DH::Format format = texture->GetFormat();
  if (format != DH::Format::RGBA8 && format != DH::Format::BGRA8) {
    ShowToast("Screenshots need an 8 bit viewport", UI::Toasts::Kind::Warning);
  } else {
    std::vector<uint8_t> pixels(texture->GetReadSize());
    texture->ReadData(pixels.data());
    const size_t count = pixels.size() / 4;
    std::vector<uint8_t> rgb(count * 3);
    const bool bgra = format == DH::Format::BGRA8;
    for (size_t i = 0; i < count; i++) {
      rgb[3 * i] = pixels[4 * i + (bgra ? 2 : 0)];
      rgb[3 * i + 1] = pixels[4 * i + 1];
      rgb[3 * i + 2] = pixels[4 * i + (bgra ? 0 : 2)];
    }
    const bool saved =
        DH::WritePNG(path.string(), (uint32_t)texture->GetWidth(),
                     (uint32_t)texture->GetHeight(), 3, rgb.data());
    const std::string message = saved ? "Saved " + path.filename().string() +
                                            " in Pictures/Space Visualiser"
                                      : "Couldn't save " + path.string();
    std::cout << message << std::endl;
    ShowToast(message, saved ? UI::Toasts::Kind::Success
                             : UI::Toasts::Kind::Warning);
  }
}


void Application::SetDate(const double daysSinceJ2000) {
  const double days = std::clamp(daysSinceJ2000, Universe::FIRST_VALID_DAY,
                                 Universe::LAST_VALID_DAY);
  std::vector<Universe::SolarSystemBody> bodies;
  bodies.reserve(namedBodies.size());
  for (const NamedBody &namedBody : namedBodies)
    bodies.push_back({namedBody.name, namedBody.body, namedBody.parent});
  Universe::SetSolarSystemDate(*solarSystem, bodies, days);
}


void Application::DrawSplashScreen() {
  // Progress through the loading steps, the textures taking the most time
  float progress = 0.0f;
  std::string status;
  switch (loadStage) {
  case LoadStage::Start:
  case LoadStage::CreateScene:
    status = "Creating the solar system";
    break;
  case LoadStage::Precompute:
    progress = 0.15f;
    status = "Precomputing atmospheres";
    break;
  case LoadStage::LoadTextures: {
    const PlanetRenderer::MapLoadProgress maps =
        planetRenderer->GetMapLoadProgress();
    const float fraction =
        maps.total > 0 ? (float)maps.loaded / (float)maps.total : 1.0f;
    progress = 0.4f + 0.6f * fraction;
    status = "Loading textures (" + std::to_string(maps.loaded) + " of " +
             std::to_string(maps.total) + ")";
    if ((maps.loaded == maps.total &&
         splashScreen->GetAge() >= MIN_SPLASH_SECONDS) ||
        splashScreen->GetAge() >= MAX_SPLASH_SECONDS) {
      splashScreen->Dismiss();
      loadStage = LoadStage::Loaded;
    }
    break;
  }
  case LoadStage::Loaded:
    progress = 1.0f;
    status = "Ready";
    break;
  }
  splashScreen->Draw(progress, status);
}

void Application::DrawLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const ImU32 colour = IM_COL32(220, 220, 220, 210);
  const ImU32 moonColour = IM_COL32(180, 190, 205, 190);
  const float fontSize = ImGui::GetFontSize();

  // Each body's disc on screen
  struct Disc {
    glm::vec2 centre;
    float radius;
    float depth; // Clip w: the distance in front of the camera
  };
  std::vector<Disc> discs;
  discs.reserve(namedBodies.size());
  for (const NamedBody &namedBody : namedBodies) {
    const glm::vec4 clip =
        viewProjection * glm::vec4(namedBody.body->GetTranslation(), 1.0f);
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    discs.push_back(
        {origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size,
         GetOuterRadius(*namedBody.body) / clip.w * projectionMatrix[1][1] *
             size.y * 0.5f,
         clip.w});
  }
  // Discs big enough to hide a label behind them
  std::vector<size_t> occluding;
  for (size_t i = 0; i < discs.size(); i++) {
    if (discs[i].depth > 0.0f && discs[i].radius >= 1.0f)
      occluding.push_back(i);
  }

  // The Sun and planets first, then the moons from the largest down, so where
  // labels would overlap the more notable body keeps its label
  std::vector<size_t> order(namedBodies.size());
  for (size_t i = 0; i < order.size(); i++)
    order[i] = i;
  std::stable_sort(order.begin(), order.end(),
                   [this](const size_t a, const size_t b) {
                     const bool aMoon = !namedBodies[a].parent.empty(),
                                bMoon = !namedBodies[b].parent.empty();
                     if (aMoon != bMoon)
                       return !aMoon;
                     return aMoon && namedBodies[a].body->GetScale().x >
                                         namedBodies[b].body->GetScale().x;
                   });

  std::vector<ImVec4>
      placed; // Label rectangles drawn (min x, min y, max x, max y)
  for (const size_t i : order) {
    const Disc &disc = discs[i];
    const glm::vec2 &point = disc.centre;
    const float discRadius = disc.radius;
    if (disc.depth <= 0.0f || discRadius > LABEL_MAX_DISC_FRACTION * size.y)
      continue;
    if (point.x < origin.x - size.x * 0.25f ||
        point.x > origin.x + size.x * 1.25f ||
        point.y < origin.y - size.y * 0.25f ||
        point.y > origin.y + size.y * 1.25f)
      continue;

    // Hidden behind a nearer body's disc
    bool hidden = false;
    for (const size_t other : occluding) {
      if (other != i && discs[other].depth < disc.depth &&
          glm::distance(discs[other].centre, point) < discs[other].radius) {
        hidden = true;
        break;
      }
    }
    if (hidden)
      continue;

    // Left out where it would overlap a label already drawn
    const NamedBody &namedBody = namedBodies[i];
    const float offset = std::max(discRadius, LABEL_DOT_RADIUS) + 4.0f;
    const ImVec2 textSize = ImGui::CalcTextSize(namedBody.name.c_str());
    const ImVec4 rect(point.x - LABEL_DOT_RADIUS - LABEL_PADDING,
                      point.y - fontSize * 0.5f - LABEL_PADDING,
                      point.x + offset + textSize.x + LABEL_PADDING,
                      point.y + fontSize * 0.5f + LABEL_PADDING);
    bool overlaps = false;
    for (const ImVec4 &other : placed) {
      if (rect.x < other.z && rect.z > other.x && rect.y < other.w &&
          rect.w > other.y) {
        overlaps = true;
        break;
      }
    }
    if (overlaps)
      continue;
    placed.push_back(rect);
    labelRects.push_back({glm::vec4(rect.x, rect.y, rect.z, rect.w), i});

    const ImU32 labelColour = namedBody.parent.empty() ? colour : moonColour;
    if (discRadius < LABEL_DOT_RADIUS)
      drawList->AddCircleFilled(
          ImVec2(point.x, point.y),
          namedBody.parent.empty() ? LABEL_DOT_RADIUS : LABEL_DOT_RADIUS * 0.7f,
          labelColour);
    UI::ShadowedText(drawList, ImVec2(point.x + offset, point.y - fontSize * 0.5f),
                      labelColour, namedBody.name.c_str());
  }

  // The brightest asteroids and trans-Neptunian objects, where there is room
  if (!showSmallBodies || smallBodyRenderer == nullptr)
    return;
  const ImU32 smallBodyColour = IM_COL32(200, 185, 160, 170);
  const double days = solarSystem->GetTime();
  const glm::dvec3 sun = lightSource->GetPosition();
  for (const SmallBodyRenderer::Named &body : smallBodyRenderer->GetNamed()) {
    const glm::vec3 position(sun +
                             body.orbit.PositionAt(days) * Universe::AU_IN_UNITS -
                             cameraOrigin);
    const glm::vec4 clip = viewProjection * glm::vec4(position, 1.0f);
    if (clip.w <= 0.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    if (point.x < origin.x || point.x > origin.x + size.x ||
        point.y < origin.y || point.y > origin.y + size.y)
      continue;
    bool hidden = false;
    for (const size_t other : occluding) {
      if (discs[other].depth < clip.w &&
          glm::distance(discs[other].centre, point) < discs[other].radius) {
        hidden = true;
        break;
      }
    }
    if (hidden)
      continue;
    const float offset = LABEL_DOT_RADIUS + 3.0f;
    const ImVec2 textSize = ImGui::CalcTextSize(body.name.c_str());
    const ImVec4 rect(point.x - LABEL_PADDING,
                      point.y - fontSize * 0.5f - LABEL_PADDING,
                      point.x + offset + textSize.x + LABEL_PADDING,
                      point.y + fontSize * 0.5f + LABEL_PADDING);
    bool overlaps = false;
    for (const ImVec4 &other : placed) {
      if (rect.x < other.z && rect.z > other.x && rect.y < other.w &&
          rect.w > other.y) {
        overlaps = true;
        break;
      }
    }
    if (overlaps)
      continue;
    placed.push_back(rect);
    UI::ShadowedText(drawList, ImVec2(point.x + offset, point.y - fontSize * 0.5f),
                      smallBodyColour, body.name.c_str());
  }
}

std::optional<size_t> Application::PickBody(const glm::vec2 point) const {
  // The ray through the point, in render coordinates (in doubles: bodies far
  // from the camera are tiny next to their distances)
  const glm::vec2 ndc(point.x * 2.0f - 1.0f, 1.0f - point.y * 2.0f);
  const glm::dvec3 eye(camera.GetActualPosition());
  const glm::dvec3 direction = glm::normalize(
      glm::dvec3(glm::mat3(camera.GetInverseViewMatrix()) *
                 glm::vec3(ndc.x / projectionMatrix[0][0],
                           ndc.y / projectionMatrix[1][1], -1.0f)));
  // The size of a pixel per unit of distance
  const double pixelAngle = 2.0 / (projectionMatrix[1][1] *
                                   (double)mViewportFramebuffer->GetHeight());

  // The first sphere the ray enters, each grown to at least PICK_RADIUS_PIXELS
  // on screen, so a small moon in front of its planet is picked by clicking
  // near it, but not one behind it
  std::optional<size_t> picked;
  double nearest = std::numeric_limits<double>::max();
  for (size_t i = 0; i < namedBodies.size(); i++) {
    const CelestrialBody &body = *namedBodies[i].body;
    const glm::dvec3 toCentre = glm::dvec3(body.GetTranslation()) - eye;
    const double distance = glm::length(toCentre);
    const double radius = std::max((double)GetOuterRadius(body),
                                   PICK_RADIUS_PIXELS * pixelAngle * distance);
    const double along = glm::dot(toCentre, direction);
    const double missSquared = glm::length2(toCentre - along * direction);
    if (missSquared > radius * radius)
      continue;
    const double halfChord = std::sqrt(radius * radius - missSquared);
    if (along + halfChord <= 0.0)
      continue; // Behind the camera
    const double entry = std::max(along - halfChord, 0.0);
    if (entry < nearest) {
      nearest = entry;
      picked = i;
    }
  }
  return picked;
}

void Application::UpdateBodySelection() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  const ImGuiIO &io = ImGui::GetIO();
  auto OverImage = [&](const ImVec2 &p) {
    return p.x >= origin.x && p.y >= origin.y && p.x < origin.x + size.x &&
           p.y < origin.y + size.y;
  };

  // A click (not a drag, which turns the camera) that starts and ends over the
  // viewport selects the body under the cursor: by its label if one is there,
  // otherwise along the ray. (Popups opened from the viewport, such as the
  // body's menu, count as over it unless excluded.)
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                             ImGuiHoveredFlags_NoPopupHierarchy) &&
      ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
      !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left) &&
      OverImage(io.MouseClickedPos[ImGuiMouseButton_Left]) &&
      OverImage(io.MousePos) && size.x > 0.0f && size.y > 0.0f) {
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    selectedBody.reset();
    for (const auto &[rect, index] : labelRects) {
      if (mouse.x >= rect.x && mouse.x <= rect.z && mouse.y >= rect.y &&
          mouse.y <= rect.w) {
        selectedBody = index;
        infoBody = index;
        infoLandmark.reset();
        break;
      }
    }
    if (!selectedBody)
      selectedBody = PickBody((mouse - origin) / size);
    if (selectedBody) {
      infoBody = selectedBody;
      infoLandmark.reset();
      ImGui::OpenPopup(BODY_MENU);
    }
  }

  if (!selectedBody || !ImGui::IsPopupOpen(BODY_MENU)) {
    selectedBody.reset();
    return;
  }
  const NamedBody &namedBody = namedBodies[*selectedBody];

  // Ring the selected body while its menu is open (a dark outline under a light
  // line)
  const glm::vec4 clip =
      viewProjection * glm::vec4(namedBody.body->GetTranslation(), 1.0f);
  if (clip.w > 0.0f) {
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    const ImVec2 centre(origin.x + (ndc.x * 0.5f + 0.5f) * size.x,
                        origin.y + (0.5f - ndc.y * 0.5f) * size.y);
    const float discRadius = GetOuterRadius(*namedBody.body) / clip.w *
                             projectionMatrix[1][1] * size.y * 0.5f;
    const float ringRadius =
        std::max(discRadius, LABEL_DOT_RADIUS) + SELECTION_RING_GAP;
    ImDrawList *drawList = ImGui::GetWindowDrawList();
    drawList->AddCircle(centre, ringRadius, IM_COL32(0, 0, 0, 140), 0, 3.5f);
    drawList->AddCircle(centre, ringRadius, IM_COL32(235, 235, 235, 230), 0,
                        1.5f);
  }

  if (ImGui::BeginPopup(BODY_MENU)) {
    UI::PushSemiBold();
    ImGui::TextUnformatted(namedBody.name.c_str());
    UI::PopFont();
    ImGui::TextDisabled("%s", GetBodyKind(namedBody).c_str());
    ImGui::Separator();
    const bool following =
        followBody == namedBody.body ||
        (isTravelling && travelBody == namedBody.body);
    if (ImGui::MenuItem(ICON_GO_TO "  Go to", nullptr, false, !following))
      GoToBody(*selectedBody);
    if (ImGui::MenuItem(ICON_INFO "  Show details"))
      SelectBody(*selectedBody);
    if (ImGui::MenuItem(ICON_BOOKMARK_PLUS "  Bookmark this view"))
      AddBookmark(namedBody.name);
    ImGui::EndPopup();
  }
}

void Application::SetOccluders(FrameUniforms &frame) const {
  // By apparent size from the camera's centre
  const glm::vec3 centre = camera.GetCentrePosition();
  std::vector<std::pair<float, const CelestrialBody *>> candidates;
  for (const sRef<CelestrialBody> &body : solarSystem->GetBodies()) {
    if (body->GetType() == CelestrialBodyType::Star)
      continue;
    const float radius = body->GetScale().x;
    const float distance =
        std::max(glm::distance(body->GetTranslation(), centre), radius);
    candidates.push_back({radius / distance, body.get()});
  }
  const size_t count = std::min<size_t>(candidates.size(), MAX_OCCLUDERS);
  std::partial_sort(
      candidates.begin(), candidates.begin() + count, candidates.end(),
      [](const auto &a, const auto &b) { return a.first > b.first; });

  frame.occluderCount = glm::vec4((float)count, 0.0f, 0.0f, 0.0f);
  for (size_t i = 0; i < count; i++) {
    const CelestrialBody &body = *candidates[i].second;
    // Earth's atmosphere reddens its umbra (the only one thick enough to light
    // a moon in its shadow)
    const bool reddens = body.GetType() == CelestrialBodyType::Planet &&
                         dynamic_cast<const Earth *>(&body) != nullptr;
    frame.occluders[i] =
        glm::vec4(body.GetTranslation(),
                  reddens ? -body.GetScale().x : body.GetScale().x);
  }
}

void Application::DrawCrosshair() {
  // The camera looks at its orbit centre, so it is always at the middle of the
  // viewport
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  const glm::vec2 centre =
      glm::floor(GetViewportImageOrigin() + 0.5f * size) + 0.5f;
  ImDrawList *drawList = ImGui::GetWindowDrawList();

  // A dark outline under light lines, so it shows over bright bodies as well as
  // space
  for (const auto &[colour, thickness] :
       {std::pair{IM_COL32(0, 0, 0, 140), CROSSHAIR_THICKNESS + 2.0f},
        std::pair{IM_COL32(255, 255, 255, 220), CROSSHAIR_THICKNESS}}) {
    for (const glm::vec2 direction :
         {glm::vec2(1.0f, 0.0f), glm::vec2(-1.0f, 0.0f), glm::vec2(0.0f, 1.0f),
          glm::vec2(0.0f, -1.0f)}) {
      const glm::vec2 from = centre + direction * CROSSHAIR_GAP;
      const glm::vec2 to = centre + direction * (CROSSHAIR_GAP + CROSSHAIR_ARM);
      drawList->AddLine(ImVec2(from.x, from.y), ImVec2(to.x, to.y), colour,
                        thickness);
    }
  }
}

Application::CameraState Application::GetGalaxyOverview(const GalaxyType type) {
  const GalaxyPreset &preset = GetGalaxyPreset(type);
  CameraState state;
  state.camera.SetZoom(preset.overviewZoom);
  TurnCamera(state.camera, preset.overviewPitch, preset.overviewYaw);
  return state;
}

void Application::SetGalaxyType(const GalaxyType type) {
  galaxyType = type;
  galaxyRenderer->parameters = GetGalaxyPreset(type).parameters;
  galaxyRenderer->Regenerate();
  const CameraState overview = GetGalaxyOverview(type);
  camera = overview.camera;
  cameraOrigin = overview.origin;
  UpdateProjectionMatrix();
}

void Application::SetSceneMode(const SceneMode mode) {
  if (mode == sceneMode)
    return;
  if (mode == SceneMode::Galaxy && galaxyRenderer == nullptr)
    galaxyRenderer = umake<GalaxyRenderer>(
        sceneContext, GetGalaxyPreset(galaxyType).parameters);
  if (mode == SceneMode::BlackHole && blackHoleRenderer == nullptr) {
    blackHoleSystem = CompactSystemType::BlackHole;
    blackHoleRenderer = umake<CompactObjectRenderer>(
        sceneContext, GetCompactSystemPreset(blackHoleSystem).parameters);
  }
  if (mode == SceneMode::Pulsar && pulsarRenderer == nullptr) {
    pulsarSystem = CompactSystemType::XrayPulsar;
    pulsarRenderer = umake<CompactObjectRenderer>(
        sceneContext, GetCompactSystemPreset(pulsarSystem).parameters);
  }
  if (mode == SceneMode::Nebula && nebulaRenderer == nullptr)
    nebulaRenderer = umake<NebulaRenderer>(
        sceneContext, GetNebulaPreset(nebulaType).parameters);
  if (mode == SceneMode::Stars && starSystemRenderer == nullptr) {
    starSystemRenderer = umake<StarSystemRenderer>(
        sceneContext, GetStarSystemPreset(starSystemType));
    starFocus = (size_t)GetStarSystemPreset(starSystemType).focus;
  }

  // Each scene keeps its own camera, so switching back returns to where it was
  sceneCameras[(size_t)sceneMode] = CameraState{
      camera, cameraOrigin, followBody, isTravelling, travelBody, travelZoom};
  const CameraState &shown = sceneCameras[(size_t)mode];
  camera = shown.camera;
  cameraOrigin = shown.origin;
  followBody = shown.followBody;
  isTravelling = shown.isTravelling;
  travelBody = shown.travelBody;
  travelZoom = shown.travelZoom;

  sceneMode = mode;
  UpdateProjectionMatrix();
}

void Application::RenderGalaxyTest(DH::CommandList &cmd, FrameUniforms &frame) {
  // Nothing casts shadows, and the Sun isn't drawn
  frame.occluderCount = glm::vec4(0.0f);
  frameUniformBuffer->Update(&frame, sizeof(frame));

  // The solar system's textures keep loading while it is hidden
  planetRenderer->Prepare(cmd);

  const float fieldOfView =
      glm::radians(GetGalaxyPreset(galaxyType).fieldOfView);
  const float pixelAngle =
      2.0f * std::tan(fieldOfView * 0.5f) /
      (float)std::max<size_t>(mViewportFramebuffer->GetHeight(), 1);
  galaxyRenderer->Render(cmd, *mViewportFramebuffer,
                         GalaxyView{glm::vec3(-cameraOrigin), pixelAngle});
}

void Application::DrawGalaxyLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();

  std::vector<GalaxyMarker> labels = GetGalaxyPreset(galaxyType).markers;
  for (const GalaxyCompanion &companion :
       galaxyRenderer->parameters.companions) {
    if (!companion.name.empty())
      labels.push_back({companion.name, companion.position});
  }
  for (const auto &[name, position] : labels) {
    const glm::vec4 clip =
        viewProjection * glm::vec4(position - glm::vec3(cameraOrigin), 1.0f);
    if (clip.w <= 0.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    const ImU32 colour = IM_COL32(220, 220, 220, 210);
    drawList->AddCircle(ImVec2(point.x, point.y), LABEL_DOT_RADIUS * 1.6f,
                        colour, 0, 1.5f);
    UI::ShadowedText(drawList, ImVec2(point.x + LABEL_DOT_RADIUS * 1.6f + 4.0f,
                             point.y - fontSize * 0.5f),
                      colour, name.c_str());
  }
}

Application::CameraState
Application::GetCompactObjectOverview(const SceneMode mode) {
  const bool isPulsar = mode == SceneMode::Pulsar;
  CameraState state;
  state.camera.SetZoom(isPulsar ? PULSAR_OVERVIEW_ZOOM
                                : BLACK_HOLE_OVERVIEW_ZOOM);
  TurnCamera(state.camera,
             isPulsar ? PULSAR_OVERVIEW_PITCH : BLACK_HOLE_OVERVIEW_PITCH,
             0.0f);
  return state;
}

Application::CameraState
Application::GetCompactObjectOverview(const CompactSystemType type) {
  const CompactSystemPreset &preset = GetCompactSystemPreset(type);
  CameraState state;
  state.camera.SetZoom(preset.overviewZoom);
  TurnCamera(state.camera, preset.overviewPitch, 0.0f);
  return state;
}

CompactObjectRenderer &Application::GetCompactObjectRenderer() const {
  return sceneMode == SceneMode::Pulsar ? *pulsarRenderer : *blackHoleRenderer;
}

CompactSystemType Application::GetCompactSystemType() const {
  return sceneMode == SceneMode::Pulsar ? pulsarSystem : blackHoleSystem;
}

void Application::SetCompactSystemType(const CompactSystemType type) {
  (sceneMode == SceneMode::Pulsar ? pulsarSystem : blackHoleSystem) = type;
  CompactObjectRenderer &renderer = GetCompactObjectRenderer();
  renderer.parameters = GetCompactSystemPreset(type).parameters;
  renderer.ResetOrbits();
  const CameraState overview = GetCompactObjectOverview(type);
  camera = overview.camera;
  cameraOrigin = overview.origin;
  StopFollowing();
  UpdateProjectionMatrix();
}

void Application::DrawCompactObjectLabels() {
  const CompactObjectRenderer &renderer = GetCompactObjectRenderer();
  const std::vector<glm::vec3> positions = renderer.GetCompanionPositions();
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();
  for (size_t i = 0; i < positions.size(); i++) {
    const CompanionStar &star = renderer.parameters.companions[i];
    if (star.name.empty())
      continue;
    // (The object is at the render origin's opposite: see RenderCompactObjectTest)
    const glm::vec4 clip =
        viewProjection *
        glm::vec4(positions[i] - glm::vec3(cameraOrigin), 1.0f);
    if (clip.w <= 0.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    if (std::abs(ndc.x) > 1.0f || std::abs(ndc.y) > 1.0f)
      continue;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    // Beside its disc (a donor's lobe reaches about a separation's third)
    const float radius = star.fillsRocheLobe ? 0.35f * star.separation
                                             : star.radius;
    const float discPixels =
        radius / clip.w * projectionMatrix[1][1] * 0.5f * size.y;
    const float offset = std::max(discPixels, LABEL_DOT_RADIUS * 2.5f) + 4.0f;
    UI::ShadowedText(drawList, ImVec2(point.x + offset, point.y - fontSize * 0.5f),
                      IM_COL32(220, 220, 220, 210), star.name.c_str());
  }
}

float Application::GetPixelAngle(const float fieldOfView) const {
  return 2.0f * std::tan(glm::radians(fieldOfView) * 0.5f) /
         (float)std::max<size_t>(mViewportFramebuffer->GetHeight(), 1);
}

Application::CameraState Application::GetTestOverview() const {
  switch (sceneMode) {
  case SceneMode::Galaxy:
    return GetGalaxyOverview(galaxyType);
  case SceneMode::Nebula:
    return GetNebulaOverview(nebulaType);
  case SceneMode::Stars:
    return GetStarSystemOverview(starSystemType);
  default:
    return GetCompactObjectOverview(GetCompactSystemType());
  }
}

void Application::RenderCompactObjectTest(DH::CommandList &cmd,
                                          FrameUniforms &frame,
                                          const double deltaTime) {
  // Nothing casts shadows, and the Sun isn't drawn
  frame.occluderCount = glm::vec4(0.0f);
  frameUniformBuffer->Update(&frame, sizeof(frame));

  // The solar system's textures keep loading while it is hidden
  planetRenderer->Prepare(cmd);

  CompactObjectRenderer &renderer = GetCompactObjectRenderer();
  renderer.Update(deltaTime);
  renderer.Render(cmd, *mViewportFramebuffer,
                  CompactObjectView{glm::vec3(-cameraOrigin),
                                    GetPixelAngle(COMPACT_OBJECT_FOV)});
}

Application::CameraState Application::GetNebulaOverview(const NebulaType type) {
  const NebulaPreset &preset = GetNebulaPreset(type);
  CameraState state;
  state.camera.SetZoom(preset.overviewZoom);
  TurnCamera(state.camera, preset.overviewPitch, preset.overviewYaw);
  return state;
}

void Application::SetNebulaType(const NebulaType type) {
  nebulaType = type;
  nebulaRenderer->parameters = GetNebulaPreset(type).parameters;
  const CameraState overview = GetNebulaOverview(type);
  camera = overview.camera;
  cameraOrigin = overview.origin;
  UpdateProjectionMatrix();
}

void Application::RenderNebulaTest(DH::CommandList &cmd, FrameUniforms &frame,
                                   const double deltaTime) {
  // Nothing casts shadows, and the Sun isn't drawn
  frame.occluderCount = glm::vec4(0.0f);
  frameUniformBuffer->Update(&frame, sizeof(frame));

  // The solar system's textures keep loading while it is hidden
  planetRenderer->Prepare(cmd);

  nebulaRenderer->Update(deltaTime);
  const float pixelAngle =
      GetPixelAngle(GetNebulaPreset(nebulaType).fieldOfView);
  nebulaRenderer->Render(cmd, *mViewportFramebuffer,
                         NebulaView{glm::vec3(-cameraOrigin), pixelAngle});
}

void Application::DrawNebulaLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();
  for (const NebulaStar &star : nebulaRenderer->parameters.stars) {
    if (star.name.empty())
      continue;
    const glm::vec4 clip =
        viewProjection *
        glm::vec4(star.position - glm::vec3(cameraOrigin), 1.0f);
    if (clip.w <= 0.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    const ImU32 colour = IM_COL32(220, 220, 220, 210);
    const float ringRadius = LABEL_DOT_RADIUS * 2.5f;
    drawList->AddCircle(ImVec2(point.x, point.y), ringRadius, colour, 0, 1.5f);
    UI::ShadowedText(drawList, 
        ImVec2(point.x + ringRadius + 4.0f, point.y - fontSize * 0.5f), colour,
        star.name.c_str());
  }
}

Application::CameraState
Application::GetStarSystemOverview(const StarSystemType type) {
  const StarSystemPreset &preset = GetStarSystemPreset(type);
  CameraState state;
  state.camera.SetZoom(preset.overviewZoom);
  TurnCamera(state.camera, preset.overviewPitch, 0.0f);
  return state;
}

void Application::SetStarSystemType(const StarSystemType type) {
  starSystemType = type;
  const StarSystemPreset &preset = GetStarSystemPreset(type);
  starSystemRenderer->SetSystem(preset);
  starFocus = (size_t)preset.focus;
  const CameraState overview = GetStarSystemOverview(type);
  camera = overview.camera;
  cameraOrigin = starSystemRenderer->GetNodePosition((size_t)preset.focus);
  UpdateProjectionMatrix();
}

void Application::RenderStarTest(DH::CommandList &cmd, FrameUniforms &frame) {
  // Nothing casts shadows, and the Sun isn't drawn
  frame.occluderCount = glm::vec4(0.0f);
  frameUniformBuffer->Update(&frame, sizeof(frame));

  // The solar system's textures keep loading while it is hidden
  planetRenderer->Prepare(cmd);

  // (The system was advanced before the camera, so the camera follows its
  // bodies to where they are)
  starSystemRenderer->Render(
      cmd, *mViewportFramebuffer,
      StarSystemView{cameraOrigin, GetPixelAngle(STAR_FOV)});
}

void Application::DrawStarLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();
  const StarSystemPreset &system = starSystemRenderer->GetSystem();
  for (size_t node = 0; node < system.nodes.size(); node++) {
    const int body = system.nodes[node].body;
    if (body < 0)
      continue;
    const glm::vec4 clip =
        viewProjection *
        glm::vec4(
            glm::vec3(starSystemRenderer->GetNodePosition(node) - cameraOrigin),
            1.0f);
    if (clip.w <= 0.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    // Beside the body's disc (at least a ring's width out)
    const float discPixels = system.bodies[(size_t)body].radius / clip.w *
                             projectionMatrix[1][1] * 0.5f * size.y;
    const glm::vec2 point =
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
    const float offset = std::max(discPixels, LABEL_DOT_RADIUS * 2.5f) + 4.0f;
    UI::ShadowedText(drawList, ImVec2(point.x + offset, point.y - fontSize * 0.5f),
                      IM_COL32(220, 220, 220, 210),
                      system.bodies[(size_t)body].name.c_str());
  }
}

double Application::GetSunDistance() const {
  return glm::distance(cameraOrigin + glm::dvec3(camera.GetActualPosition()),
                       lightSource->GetPosition());
}

bool Application::IsSolarSystemShown() const {
  // (Always, without the universe around it)
  return !(showUniverse && universeRenderer != nullptr) ||
         GetSunDistance() < SOLAR_SYSTEM_EXTENT * Universe::AU_IN_UNITS;
}

void Application::RenderUniverse(DH::CommandList &cmd, const double deltaTime) {
  universeTime += deltaTime;
  // In parsecs from the Sun
  UniverseView &view = universeView;
  view.origin = GetUniverseCentre();
  view.offset = (glm::dvec3(camera.GetActualPosition()) -
                 glm::dvec3(camera.GetCentrePosition())) /
                PARSEC_IN_UNITS;
  view.camera = view.origin + view.offset;
  view.rotation = glm::mat3(camera.GetViewMatrix());
  view.fieldOfView = glm::radians(FOV);
  view.zoom = (float)(camera.GetZoom() / PARSEC_IN_UNITS);
  view.time = universeTime;
  view.days = solarSystem->GetTime();
  view.deltaTime = deltaTime;
  view.times =
      glm::vec4((float)animationTime, (float)animationTime * 0.05f, 0.0f, 0.0f);
  view.starExposure = exposure;
  const double sunDistance = GetSunDistance() / Universe::AU_IN_UNITS;
  const double t = std::clamp((sunDistance - SUN_POINT_START) /
                                  (SOLAR_SYSTEM_EXTENT - SUN_POINT_START),
                              0.0, 1.0);
  view.sunVisibility = (float)(t * t * (3.0 - 2.0 * t));
  universeRenderer->Render(cmd, *mViewportFramebuffer, view);
}

void Application::GoToLandmark(const CatalogueLandmark &landmark) {
  // (Black holes and neutron stars close up)
  const double closeUp = universeRenderer != nullptr
                             ? universeRenderer->GetLandmarkZoom(landmark)
                             : 0.0;
  const double zoom = closeUp > 0.0 ? closeUp
                      : landmark.radius > 0.0f
                          ? LANDMARK_ZOOM_RADII * landmark.radius
                          : LANDMARK_POINT_ZOOM;
  MoveTo(lightSource->GetPosition() + landmark.position * PARSEC_IN_UNITS,
         (float)(zoom * PARSEC_IN_UNITS));
  if (catalogue != nullptr && &landmark >= catalogue->landmarks.data() &&
      &landmark < catalogue->landmarks.data() + catalogue->landmarks.size())
    lastLandmark = (size_t)(&landmark - catalogue->landmarks.data());
  // (Measured from it from now on, so the camera arrives exactly on it)
  universeAnchor = landmark.position;
  universeAnchorOrigin = travelPoint;
}

glm::dvec3 Application::GetUniverseCentre() const {
  const glm::dvec3 centre = cameraOrigin + glm::dvec3(camera.GetCentrePosition());
  if (universeAnchor.has_value())
    return *universeAnchor + (centre - universeAnchorOrigin) / PARSEC_IN_UNITS;
  return (centre - lightSource->GetPosition()) / PARSEC_IN_UNITS;
}

void Application::DrawUniverseLabels() {
  if (catalogue == nullptr)
    return;
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  if (size.x <= 0.0f || size.y <= 0.0f)
    return;
  const float pixelAngle = 2.0f / (projectionMatrix[1][1] * size.y);
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const float fontSize = ImGui::GetFontSize();

  // The prominent landmarks on screen, most prominent first
  struct Candidate {
    float prominence;
    size_t index;
    glm::vec2 point;
  };
  std::vector<Candidate> candidates;
  // Inside the solar system, the sky behind its bodies is hidden
  const bool inSolarSystem = IsSolarSystemShown();
  const std::vector<glm::vec3> discs =
      inSolarSystem ? GetBodyDiscs() : std::vector<glm::vec3>();
  for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
    const CatalogueLandmark &landmark = catalogue->landmarks[i];
    const std::optional<glm::vec2> point = ProjectLandmark(landmark.position);
    if (!point || point->x < origin.x || point->y < origin.y ||
        point->x > origin.x + size.x || point->y > origin.y + size.y)
      continue;
    const float prominence =
        universeRenderer->GetProminence(landmark, universeView, pixelAngle);
    if (prominence < 0.0f)
      continue;
    bool hidden = false;
    for (const glm::vec3 &disc : discs)
      hidden = hidden || glm::distance(glm::vec2(disc), *point) < disc.z;
    if (!hidden)
      candidates.push_back({prominence, i, *point});
  }
  std::sort(candidates.begin(), candidates.end(),
            [](const Candidate &a, const Candidate &b) {
              return a.prominence > b.prominence;
            });

  // (Around the bodies' labels, drawn first)
  std::vector<ImVec4> placed;
  for (const auto &[rect, index] : labelRects)
    placed.emplace_back(rect.x, rect.y, rect.z, rect.w);
  auto Place = [&](const glm::vec2 point, const char *name,
                   const ImU32 colour) -> std::optional<ImVec4> {
    const ImVec2 textSize = ImGui::CalcTextSize(name);
    const float offset = LABEL_DOT_RADIUS + 4.0f;
    const ImVec4 rect(point.x - LABEL_DOT_RADIUS - LABEL_PADDING,
                      point.y - fontSize * 0.5f - LABEL_PADDING,
                      point.x + offset + textSize.x + LABEL_PADDING,
                      point.y + fontSize * 0.5f + LABEL_PADDING);
    for (const ImVec4 &other : placed) {
      if (rect.x < other.z && rect.z > other.x && rect.y < other.w &&
          rect.w > other.y)
        return std::nullopt;
    }
    placed.push_back(rect);
    drawList->AddCircle(ImVec2(point.x, point.y), LABEL_DOT_RADIUS + 1.5f,
                        colour, 0, 1.0f);
    UI::ShadowedText(drawList, ImVec2(point.x + offset, point.y - fontSize * 0.5f),
                      colour, name);
    return rect;
  };
  // The Sun, while the solar system (with its own labels) isn't drawn
  if (!inSolarSystem) {
    const std::optional<glm::vec2> point = ProjectLandmark(glm::dvec3(0.0));
    if (point && point->x >= origin.x && point->y >= origin.y &&
        point->x <= origin.x + size.x && point->y <= origin.y + size.y)
      Place(*point, "Sun", IM_COL32(255, 236, 190, 230));
  }

  auto Colour = [](const CatalogueKind kind) -> ImU32 {
    switch (kind) {
    case CatalogueKind::Star:
      return IM_COL32(225, 225, 235, 210);
    case CatalogueKind::Galaxy:
      return IM_COL32(235, 215, 170, 210);
    case CatalogueKind::PlanetaryNebula:
      return IM_COL32(150, 235, 215, 210);
    case CatalogueKind::HIIRegion:
      return IM_COL32(245, 160, 175, 210);
    case CatalogueKind::SupernovaRemnant:
      return IM_COL32(245, 190, 150, 210);
    case CatalogueKind::BlackHole:
      return IM_COL32(255, 200, 120, 230);
    case CatalogueKind::GlobularCluster:
      return IM_COL32(250, 228, 175, 215);
    case CatalogueKind::OpenCluster:
      return IM_COL32(190, 210, 255, 215);
    default:
      return IM_COL32(150, 200, 255, 210);
    }
  };
  size_t count = 0;
  // (Fewer while the solar system has its own labels, unless the camera is past
  // its planets)
  const size_t maxLabels =
      inSolarSystem &&
              camera.GetZoom() < SUN_POINT_START * Universe::AU_IN_UNITS
          ? MAX_SKY_LABELS
          : MAX_LANDMARK_LABELS;
  for (const Candidate &candidate : candidates) {
    if (count >= maxLabels)
      break;
    const CatalogueLandmark &landmark = catalogue->landmarks[candidate.index];
    if (const std::optional<ImVec4> rect = Place(
            candidate.point, landmark.name.c_str(), Colour(landmark.kind))) {
      landmarkLabelRects.push_back(
          {glm::vec4(rect->x, rect->y, rect->z, rect->w), candidate.index});
      count++;
    }
  }
}

bool Application::UpdateLandmarkSelection() {
  const ImGuiIO &io = ImGui::GetIO();
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  auto OverImage = [&](const ImVec2 &p) {
    return p.x >= origin.x && p.y >= origin.y && p.x < origin.x + size.x &&
           p.y < origin.y + size.y;
  };
  bool clicked = false;
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                             ImGuiHoveredFlags_NoPopupHierarchy) &&
      ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
      !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left) &&
      OverImage(io.MouseClickedPos[ImGuiMouseButton_Left]) &&
      OverImage(io.MousePos)) {
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    for (const auto &[rect, index] : landmarkLabelRects) {
      if (mouse.x >= rect.x && mouse.x <= rect.z && mouse.y >= rect.y &&
          mouse.y <= rect.w) {
        selectedLandmark = index;
        infoLandmark = index;
        infoBody.reset();
        clicked = true;
        break;
      }
    }
    // Otherwise the sky near the cursor, unless a body of the solar system (or
    // its label) is there
    if (!clicked && showUniverse && universeRenderer != nullptr &&
        catalogue != nullptr) {
      bool overBody = false;
      if (IsSolarSystemShown()) {
        for (const auto &[rect, index] : labelRects)
          overBody = overBody || (mouse.x >= rect.x && mouse.x <= rect.z &&
                                  mouse.y >= rect.y && mouse.y <= rect.w);
        overBody = overBody || PickBody((mouse - origin) / size).has_value();
      }
      if (!overBody) {
        if (const std::optional<size_t> picked = PickLandmark(mouse)) {
          selectedLandmark = *picked;
          infoLandmark = *picked;
          infoBody.reset();
          clicked = true;
        }
      }
    }
    if (clicked)
      ImGui::OpenPopup(LANDMARK_MENU);
  }

  // Rings a landmark (a dark outline under a light line, as a selected body),
  // returning the ring's centre and radius
  auto Ring = [&](const CatalogueLandmark &landmark,
                  const ImU32 colour) -> std::optional<glm::vec3> {
    const std::optional<glm::vec2> point = ProjectLandmark(landmark.position);
    if (!point)
      return std::nullopt;
    const float pixelAngle =
        2.0f / (projectionMatrix[1][1] * std::max(size.y, 1.0f));
    const double distance =
        std::max(glm::distance(landmark.position, universeView.camera), 1e-12);
    const float discRadius = (float)(landmark.radius / distance / pixelAngle);
    const float ringRadius =
        std::min(std::max(discRadius, LABEL_DOT_RADIUS), 0.45f * size.y) +
        SELECTION_RING_GAP;
    ImDrawList *drawList = ImGui::GetWindowDrawList();
    drawList->AddCircle(ImVec2(point->x, point->y), ringRadius,
                        IM_COL32(0, 0, 0, 140), 0, 3.5f);
    drawList->AddCircle(ImVec2(point->x, point->y), ringRadius, colour, 0,
                        1.5f);
    return glm::vec3(*point, ringRadius);
  };

  // Hovering over the sky rings the landmark a click there would pick, and
  // names it, so what can be clicked on shows (many are too faint or small to
  // see from the solar system). Not while a button is down (turning the
  // camera), a menu is open, or over a label or a body.
  const bool menuOpen =
      ImGui::IsPopupOpen(LANDMARK_MENU) || ImGui::IsPopupOpen(BODY_MENU);
  if (!clicked && !menuOpen && showUniverse && universeRenderer != nullptr &&
      catalogue != nullptr && OverImage(io.MousePos) &&
      ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                             ImGuiHoveredFlags_NoPopupHierarchy) &&
      !ImGui::IsAnyMouseDown()) {
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    auto Over = [&](const std::vector<std::pair<glm::vec4, size_t>> &rects) {
      for (const auto &[rect, index] : rects) {
        if (mouse.x >= rect.x && mouse.x <= rect.z && mouse.y >= rect.y &&
            mouse.y <= rect.w)
          return true;
      }
      return false;
    };
    const bool overBody =
        IsSolarSystemShown() &&
        (Over(labelRects) || PickBody((mouse - origin) / size).has_value());
    if (!overBody && !Over(landmarkLabelRects)) {
      if (const std::optional<size_t> hovered = PickLandmark(mouse)) {
        const CatalogueLandmark &landmark = catalogue->landmarks[*hovered];
        if (const std::optional<glm::vec3> ring =
                Ring(landmark, IM_COL32(235, 235, 235, 150))) {
          const char *kind = GetCatalogueKindName(landmark.kind);
          const float fontSize = ImGui::GetFontSize();
          const ImVec2 at(ring->x + ring->z + 5.0f, ring->y - fontSize * 0.5f);
          ImDrawList *drawList = ImGui::GetWindowDrawList();
          const std::string text = landmark.name + "  (" + kind + ")";
          drawList->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f),
                            IM_COL32(0, 0, 0, 200), text.c_str());
          drawList->AddText(at, IM_COL32(235, 235, 235, 230), text.c_str());
        }
      }
    }
  }

  if (catalogue == nullptr || !selectedLandmark ||
      !ImGui::IsPopupOpen(LANDMARK_MENU)) {
    selectedLandmark.reset();
    return clicked;
  }
  const CatalogueLandmark &landmark = catalogue->landmarks[*selectedLandmark];

  // Ring the selected landmark while its menu is open
  Ring(landmark, IM_COL32(235, 235, 235, 230));

  if (ImGui::BeginPopup(LANDMARK_MENU)) {
    UI::PushSemiBold();
    ImGui::TextUnformatted(landmark.name.c_str());
    UI::PopFont();
    ImGui::TextDisabled("%s", GetCatalogueKindName(landmark.kind));
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    ImGui::TextDisabled("%s", landmark.description.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    if (ImGui::MenuItem(ICON_GO_TO "  Go to"))
      GoToLandmark(*selectedLandmark);
    if (ImGui::MenuItem(ICON_INFO "  Show details"))
      SelectLandmark(*selectedLandmark);
    ImGui::EndPopup();
  }
  return clicked;
}

std::optional<glm::vec2>
Application::ProjectLandmark(const glm::dvec3 &position) const {
  const glm::vec3 relative =
      universeView.rotation * glm::vec3(position - universeView.camera);
  if (relative.z >= 0.0f)
    return std::nullopt; // Behind the camera
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  const glm::vec2 ndc(projectionMatrix[0][0] * relative.x / -relative.z,
                      projectionMatrix[1][1] * relative.y / -relative.z);
  return origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
}

std::vector<glm::vec3> Application::GetBodyDiscs() const {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  std::vector<glm::vec3> discs;
  for (const NamedBody &namedBody : namedBodies) {
    const glm::vec4 clip =
        viewProjection * glm::vec4(namedBody.body->GetTranslation(), 1.0f);
    if (clip.w <= 0.0f)
      continue;
    const float radius = GetOuterRadius(*namedBody.body) / clip.w *
                         projectionMatrix[1][1] * size.y * 0.5f;
    if (radius < 1.0f)
      continue;
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    discs.emplace_back(
        origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size,
        radius);
  }
  return discs;
}

std::optional<size_t> Application::PickLandmark(const glm::vec2 point) const {
  const glm::vec2 size((float)mViewportFramebuffer->GetWidth(),
                       (float)mViewportFramebuffer->GetHeight());
  const float pixelAngle =
      2.0f / (projectionMatrix[1][1] * std::max(size.y, 1.0f));
  const std::vector<glm::vec3> discs =
      IsSolarSystemShown() ? GetBodyDiscs() : std::vector<glm::vec3>();
  // Objects within a few pixels of the cursor first (the more prominent, then
  // the nearer it), and only then one whose disc the cursor is inside (the
  // smallest), so a star or a small nebula in front of a large galaxy is picked
  // by clicking on it
  std::optional<size_t> picked, pickedDisc;
  float best = -std::numeric_limits<float>::max();
  float smallestDisc = std::numeric_limits<float>::max();
  for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
    const CatalogueLandmark &landmark = catalogue->landmarks[i];
    // Not one the camera is inside (the Milky Way, from the solar system): its
    // "disc" would be the whole sky, and take every click
    const double distance =
        std::max(glm::distance(landmark.position, universeView.camera), 1e-12);
    if (distance < landmark.radius)
      continue;
    const std::optional<glm::vec2> where = ProjectLandmark(landmark.position);
    if (!where)
      continue;
    const float discRadius = (float)(landmark.radius / distance / pixelAngle);
    const float miss = glm::distance(*where, point);
    const bool close = miss <= LANDMARK_PICK_PIXELS;
    if (!close && miss > discRadius)
      continue;
    if (!close && pickedDisc && discRadius >= smallestDisc)
      continue; // (Cheaper than the checks below)
    bool hidden = false;
    for (const glm::vec3 &disc : discs)
      hidden = hidden || glm::distance(glm::vec2(disc), *where) < disc.z;
    if (hidden)
      continue;
    const float prominence = universeRenderer->GetProminence(
        landmark, universeView, pixelAngle, true);
    if (prominence < 0.0f)
      continue;
    if (!close) {
      smallestDisc = discRadius;
      pickedDisc = i;
      continue;
    }
    // (Prominence is capped, so a very prominent object, such as Sagittarius
    // A*, doesn't take clicks on the stars around it)
    const float score = std::min(prominence, LANDMARK_PICK_MAX_PROMINENCE) -
                        2.0f * miss / LANDMARK_PICK_PIXELS;
    if (score > best) {
      best = score;
      picked = i;
    }
  }
  return picked ? picked : pickedDisc;
}


bool Application::OnMouseMove(DH::MouseMoveEvent &e) {
  GraphicsApp::OnMouseMove(e);

  if (mIsViewportFocused && mMouseButtonDown != DH::MouseButton::None) {
    const ImGuiIO &io = ImGui::GetIO();
    const glm::vec2 delta =
        mDeltaMousePos /
        glm::vec2((float)mWindow->GetWidth(), (float)mWindow->GetHeight());

    // Shift + drag zooms (dragging down zooms out). Camera3D's own Shift zoom
    // moves the distance at a fixed speed with momentum, which crawls across
    // the solar system, leaps past bodies up close and can zoom through them,
    // so the zoom is applied here instead: exponentially (like scrolling) and
    // within the zoom limits.
    if (io.KeyShift) {
      ZoomBy(-delta.y * DRAG_ZOOM_SCALE);
      return true;
    }

    // Option + drag pans, for trackpads where a right drag is awkward
    DH::MouseButton button = mMouseButtonDown;
    if (button == DH::MouseButton::Left && io.KeyAlt)
      button = DH::MouseButton::Right;
    // Panning moves the centre away from the body being followed (orbiting
    // doesn't)
    if (button == DH::MouseButton::Right)
      StopFollowing();

    camera.UpdateMovement(delta, button);
  }
  return true;
}

void Application::ZoomBy(const float amount) {
  // Exponential, so each step covers the same fraction of the distance at any
  // zoom
  const float factor = std::exp(-amount);
  if (isTravelling)
    travelZoom = std::clamp(travelZoom * factor, GetMinZoom(), GetMaxZoom());
  camera.SetZoom(
      std::clamp(camera.GetZoom() * factor, GetMinZoom(), GetMaxZoom()));
}

bool Application::OnMouseScroll(DH::MouseScrollEvent &e) {
  // GraphicsApp's scroll speed is derived from the time between events, which
  // explodes with the rapid stream of small events a trackpad sends, so the raw
  // offsets are used instead
  if (!isViewportHovered)
    return false;

  const ImGuiIO &io = ImGui::GetIO();
  const glm::vec2 offset(e.GetXOffset(), e.GetYOffset());

  if (!Trackpad::LastScrollWasPrecise()) {
    // Mouse wheel: zoom a fixed fraction per notch
    ZoomBy(offset.y * WHEEL_ZOOM_STEP);
    return true;
  }

  // Trackpad. GLFW reports precise deltas at a tenth of a point; convert back
  // to points and normalise by the window size like mouse drags
  const glm::vec2 delta =
      offset * 10.0f /
      glm::vec2((float)mWindow->GetWidth(), (float)mWindow->GetHeight());
  if (io.KeySuper || io.KeyCtrl)
    ZoomBy(offset.y * TRACKPAD_ZOOM_STEP);
  else if (io.KeyShift) {
    StopFollowing();
    camera.UpdateMovement(delta, DH::MouseButton::Right);
  } else
    camera.UpdateMovement(delta * TRACKPAD_ORBIT_SCALE, DH::MouseButton::Left);
  return true;
}
} // namespace SV
