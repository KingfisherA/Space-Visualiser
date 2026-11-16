// The test scenes: a galaxy, a black hole or pulsar, a nebula or a star system alone, each with
// its own camera
#include "SV/Application/Application.hpp"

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
  const float pixelAngle = GetPointAngle(fieldOfView);
  galaxyRenderer->Render(cmd, *mViewportFramebuffer,
                         GalaxyView{glm::vec3(-cameraOrigin), pixelAngle});
}

void Application::DrawGalaxyLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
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
} // namespace SV
