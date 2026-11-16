// Selecting things by clicking in the viewport: the solar system's bodies and the catalogues'
// landmarks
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
                                   (double)GetViewportSize().y);

  // The first sphere the ray enters, each grown to at least PICK_RADIUS_PIXELS
  // on screen, so a small moon in front of its planet is picked by clicking
  // near it, but not one behind it
  std::optional<size_t> picked;
  double nearest = std::numeric_limits<double>::max();
  for (size_t i = 0; i < namedBodies.size(); i++) {
    const CelestrialBody &body = *namedBodies[i].body;
    if (!IsBodyShown(body) ||
        (body.GetType() == CelestrialBodyType::Spacecraft && !showSpacecraft))
      continue;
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
  const glm::vec2 size = GetViewportSize();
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

bool Application::UpdateLandmarkSelection() {
  const ImGuiIO &io = ImGui::GetIO();
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
  const glm::vec2 ndc(projectionMatrix[0][0] * relative.x / -relative.z,
                      projectionMatrix[1][1] * relative.y / -relative.z);
  return origin + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * size;
}

std::vector<glm::vec3> Application::GetBodyDiscs() const {
  const glm::vec2 origin = GetViewportImageOrigin();
  const glm::vec2 size = GetViewportSize();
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
  const glm::vec2 size = GetViewportSize();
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
} // namespace SV
