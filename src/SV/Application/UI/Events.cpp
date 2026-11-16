// The events tab: what happens in the sky around the simulation's date, each a button to go to
// where (and when) it is best seen
#include "SV/Application/Application.hpp"

#include <chrono>
#include <cmath>
#include <string>

#include <imgui.h>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/PlanetarySystem.hpp"

namespace SV {
namespace {
// Events are searched this many days either side of the date, and again once the date has moved
// this far from where they were searched around
constexpr double EVENT_SEARCH_DAYS = 3.0 * 365.25;
constexpr double EVENT_RESEARCH_DAYS = 365.25;
// How many are listed each way
constexpr size_t EVENTS_LISTED = 40;

const char *GetEventIcon(const Universe::EventKind kind) {
  switch (kind) {
  case Universe::EventKind::SolarEclipse:
    return ICON_CONTRAST;
  case Universe::EventKind::LunarEclipse:
    return ICON_MOON;
  case Universe::EventKind::Transit:
    return ICON_SUN;
  case Universe::EventKind::Opposition:
    return ICON_GLOBE;
  case Universe::EventKind::Conjunction:
    return ICON_SPARKLE;
  default:
    return ICON_COMET;
  }
}
} // namespace

void Application::GoToView(const std::string &body, const glm::dvec3 &toCamera,
                           const float zoomRadii, const double days) {
  if (sceneMode != SceneMode::SolarSystem)
    SetSceneMode(SceneMode::SolarSystem);
  if (!std::isnan(days))
    SetDate(days);
  for (size_t i = 0; i < namedBodies.size(); i++) {
    if (namedBodies[i].name != body)
      continue;
    const sRef<CelestrialBody> &target = namedBodies[i].body;
    infoBody = i;
    infoLandmark.reset();
    MoveTo(target, zoomRadii * target->GetScale().x);
    const glm::vec2 pitchYaw = GetPitchYaw(toCamera);
    TurnCamera(camera, pitchYaw.x - camera.GetPitch(),
               std::remainder(pitchYaw.y - camera.GetYaw(), 360.0f));
    return;
  }
}

void Application::GoToEvent(const Universe::SkyEvent &event) {
  GoToView(event.body, event.viewDirection, event.zoom, event.days);
  paused = true;
  ShowToast(event.title + ", " + FormatDate(event.days) +
            ": paused at its greatest (Space to run time)");
}

void Application::RenderEvents() {
  const double now = solarSystem->GetTime();

  // (Re)search around the date once it has moved far from the last search
  if (pendingEvents.valid() &&
      pendingEvents.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    events = pendingEvents.get();
  if (!pendingEvents.valid() &&
      (std::isnan(eventsCentre) || std::abs(now - eventsCentre) > EVENT_RESEARCH_DAYS)) {
    eventsCentre = now;
    const double from = std::max(now - EVENT_SEARCH_DAYS, Universe::FIRST_VALID_DAY);
    const double to = std::min(now + EVENT_SEARCH_DAYS, Universe::LAST_VALID_DAY);
    pendingEvents = std::async(std::launch::async,
                               [from, to] { return Universe::FindEvents(from, to); });
  }

  // Which kinds are listed
  for (size_t k = 0; k < eventKindsShown.size(); k++) {
    if (k > 0)
      ImGui::SameLine();
    ImGui::PushID((int)k);
    const Universe::EventKind kind = (Universe::EventKind)k;
    bool shown = eventKindsShown[k];
    if (UI::IconToggle(GetEventIcon(kind), Universe::GetEventKindName(kind), &shown))
      eventKindsShown[k] = shown;
    ImGui::PopID();
  }
  ImGui::Spacing();

  if (events.empty()) {
    ImGui::TextDisabled(pendingEvents.valid() ? ICON_LOADING "  Searching the sky..."
                                              : "Nothing found");
    return;
  }

  auto Row = [this](const Universe::SkyEvent &event, const size_t id) {
    ImGui::PushID((int)id);
    const std::string label =
        std::string(GetEventIcon(event.kind)) + "  " + event.title;
    if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowOverlap))
      GoToEvent(event);
    if (ImGui::BeginItemTooltip()) {
      ImGui::TextUnformatted(FormatDate(event.days).c_str());
      ImGui::TextUnformatted(event.detail.c_str());
      ImGui::TextDisabled("Click to go there, paused at its greatest");
      ImGui::EndTooltip();
    }
    const std::string date = FormatDate(event.days).substr(0, 10);
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(date.c_str()).x);
    ImGui::TextDisabled("%s", date.c_str());
    ImGui::PopID();
  };
  auto Shown = [this](const Universe::SkyEvent &event) {
    return eventKindsShown[(size_t)event.kind];
  };

  // The next, soonest first, then the last, latest first
  UI::SectionLabel("COMING UP");
  size_t listed = 0;
  for (size_t i = 0; i < events.size() && listed < EVENTS_LISTED; i++) {
    if (events[i].days >= now && Shown(events[i])) {
      Row(events[i], i);
      listed++;
    }
  }
  if (listed == 0)
    ImGui::TextDisabled("None in the next three years");
  UI::SectionLabel("BEFORE");
  listed = 0;
  for (size_t i = events.size(); i-- > 0 && listed < EVENTS_LISTED;) {
    if (events[i].days < now && Shown(events[i])) {
      Row(events[i], i);
      listed++;
    }
  }
  if (listed == 0)
    ImGui::TextDisabled("None in the last three years");
  ImGui::Spacing();
  UI::Hint("Eclipses and transits are timed to within an hour or so: the "
           "planets' orbits are approximate, more so far from the present.");
}
} // namespace SV
