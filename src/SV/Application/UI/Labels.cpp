// The names drawn over the viewport: of the solar system's bodies, the constellations, the
// exoplanets and the catalogues' landmarks, and the crosshair at the camera's centre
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
void Application::DrawConstellationLabels() {
  const float presence = GetSkyLinesPresence();
  if (!showConstellations || presence <= 0.0f)
    return;
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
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

void Application::DrawLabels() {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const ImU32 colour = IM_COL32(220, 220, 220, 210);
  const ImU32 moonColour = IM_COL32(180, 190, 205, 190);
  const ImU32 spacecraftColour = IM_COL32(150, 240, 190, 230);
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
    // Spacecraft only in flight, and only with their layer
    const CelestrialBody &labelled = *namedBodies[i].body;
    if (!IsBodyShown(labelled) ||
        (labelled.GetType() == CelestrialBodyType::Spacecraft && !showSpacecraft))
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

    const ImU32 labelColour =
        labelled.GetType() == CelestrialBodyType::Spacecraft ? spacecraftColour
        : namedBody.parent.empty()                           ? colour
                                                             : moonColour;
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

void Application::DrawCrosshair() {
  // The camera looks at its orbit centre, so it is always at the middle of the
  // viewport
  const glm::vec2 size = GetViewportSize();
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

void Application::DrawUniverseLabels() {
  if (catalogue == nullptr)
    return;
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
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
} // namespace SV
