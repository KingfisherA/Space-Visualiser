// Guided tours: a sequence of views, each with a caption, played one after another
#include "SV/Application/Application.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <imgui.h>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/PlanetarySystem.hpp"

namespace SV {
namespace {
// How a stop is seen
enum class StopKind {
  Body,     // Following a body of the solar system, lit from the side (`zoom` in its radii)
  Above,    // A body from high above the ecliptic (`zoom` in its radii)
  Sun,      // Around the Sun, from above the ecliptic (`zoom` in AU)
  Space,    // Around the Sun, far out (`zoom` in parsecs)
  Landmark, // A landmark of the catalogues (its own zoom)
  Event     // The first event of this kind, with `name` in its title, after `date`
};

struct TourStop {
  StopKind kind;
  const char *name;
  float zoom;
  const char *caption;
  const char *date = nullptr; // YYYY-MM-DD: go to this date (for an event, search from it)
  Universe::EventKind event = Universe::EventKind::SolarEclipse;
};

struct Tour {
  const char *name;
  const char *description;
  std::vector<TourStop> stops;
};

// Seconds each stop is shown for, once the camera has arrived
constexpr double TOUR_DWELL = 10.0;

const std::vector<Tour> &GetTours() {
  static const std::vector<Tour> tours = {
      {"The planets",
       "From the Sun out to Pluto, each world as it is today",
       {
           {StopKind::Body, "Sun", 6.0f,
            "The Sun: a middling star, 1.4 million km across, holding 99.86% "
            "of the solar system's mass"},
           {StopKind::Body, "Mercury", 4.0f,
            "Mercury: the smallest planet, cratered and airless, baked to 430 C "
            "by day and frozen to -180 C by night"},
           {StopKind::Body, "Venus", 4.0f,
            "Venus: wrapped in sulphuric acid clouds over a crushing carbon "
            "dioxide atmosphere, the hottest surface of any planet"},
           {StopKind::Body, "Earth", 4.0f,
            "Earth: the only world known to have life, turned as it is today "
            "(the day side faces the Sun)"},
           {StopKind::Body, "Moon", 4.0f,
            "The Moon: always the same face to Earth, slowly drifting away at "
            "3.8 cm a year"},
           {StopKind::Body, "Mars", 4.0f,
            "Mars: a cold desert with the solar system's tallest volcano and "
            "deepest canyon, and a thin carbon dioxide atmosphere"},
           {StopKind::Body, "Jupiter", 4.0f,
            "Jupiter: more than twice as massive as all the other planets "
            "together, its Great Red Spot a storm wider than Earth"},
           {StopKind::Above, "Saturn", 6.0f,
            "Saturn: its rings are mostly water ice, 280,000 km across but in "
            "places only ten metres thick"},
           {StopKind::Body, "Uranus", 4.0f,
            "Uranus: tipped on its side, each pole has 42 years of daylight "
            "then 42 of night"},
           {StopKind::Body, "Neptune", 4.0f,
            "Neptune: the windiest planet, with gusts of 2,000 km/h, found by "
            "mathematics before it was seen"},
           {StopKind::Body, "Pluto", 5.0f,
            "Pluto: a dwarf planet of nitrogen ice glaciers, locked face to "
            "face with its moon Charon"},
       }},
      {"Powers of ten",
       "From Earth to the edge of the catalogues, each step much larger",
       {
           {StopKind::Body, "Earth", 4.0f, "Earth, 12,742 km across"},
           {StopKind::Above, "Earth", 160.0f,
            "Earth and the Moon's orbit: the Moon is 384,400 km away, about 30 "
            "Earths"},
           {StopKind::Sun, "Sun", 4.0f,
            "The inner solar system: Mercury, Venus, Earth and Mars, within "
            "1.5 AU of the Sun (an AU is Earth's distance from it)"},
           {StopKind::Sun, "Sun", 80.0f,
            "The outer planets, out to Neptune at 30 AU, and the Kuiper belt "
            "beyond"},
           {StopKind::Landmark, "Alpha Centauri", 0.0f,
            "Alpha Centauri, the nearest stars: 1.3 parsecs (4.4 light years), "
            "270,000 times as far as the Sun"},
           {StopKind::Space, "Sun", 60.0f,
            "The Sun's neighbourhood: the stars within a few hundred light "
            "years, most too faint to see without a telescope"},
           {StopKind::Landmark, "Orion Nebula", 0.0f,
            "The Orion Nebula, 410 parsecs away: a cloud of gas where stars are "
            "being born"},
           {StopKind::Space, "Sun", 40000.0f,
            "The Milky Way: a barred spiral of a few hundred billion stars, "
            "30,000 parsecs across. The Sun is 8,300 parsecs from its centre"},
           {StopKind::Landmark, "Andromeda Galaxy", 0.0f,
            "The Andromeda Galaxy, 780,000 parsecs away: our nearest large "
            "neighbour, and the furthest thing you can see with your own eyes"},
           {StopKind::Space, "Sun", 3.0e6f,
            "The Local Group: the Milky Way, Andromeda, Triangulum and about "
            "eighty dwarf galaxies"},
           {StopKind::Space, "Sun", 2.5e8f,
            "The nearby universe: tens of thousands of galaxies out to 300 "
            "million parsecs, in walls and filaments around empty voids"},
       }},
      {"Eclipses and alignments",
       "Moments when the Sun, Moon and planets line up",
       {
           {StopKind::Event, "Total solar eclipse", 3.0f,
            "The total solar eclipse of 8 April 2024: the Moon's shadow crosses "
            "Mexico, the United States and Canada",
            "2024-04-01", Universe::EventKind::SolarEclipse},
           {StopKind::Event, "Total lunar eclipse", 4.0f,
            "The total lunar eclipse of 14 March 2025: the Moon in Earth's "
            "shadow, lit red by every sunrise and sunset on Earth",
            "2025-03-10", Universe::EventKind::LunarEclipse},
           {StopKind::Event, "Transit of Venus", 8.0f,
            "The transit of Venus of 6 June 2012: the last until 2117, used in "
            "earlier centuries to measure the solar system",
            "2012-06-01", Universe::EventKind::Transit},
           {StopKind::Event, "Jupiter and Saturn", 4.0f,
            "The great conjunction of December 2020: Jupiter and Saturn a tenth "
            "of a degree apart, the closest since 1623",
            "2020-12-01", Universe::EventKind::Conjunction},
           {StopKind::Event, "Total solar eclipse", 3.0f,
            "The total solar eclipse of 12 August 2026, over Greenland, Iceland "
            "and Spain",
            "2026-08-01", Universe::EventKind::SolarEclipse},
           {StopKind::Event, "Halley", 30.0f,
            "Halley's Comet at perihelion in February 1986, when the Giotto "
            "probe flew through its coma",
            "1986-01-01", Universe::EventKind::Perihelion},
       }},
  };
  return tours;
}
} // namespace

void Application::StartTour(const size_t index) {
  if (index >= GetTours().size())
    return;
  tour = index;
  tourStop = std::numeric_limits<size_t>::max(); // UpdateTour goes to the first
  tourPaused = false;
  showBrowse = false;
  ShowToast(std::string("Tour: ") + GetTours()[index].name);
}

void Application::StopTour() { tour.reset(); }

void Application::UpdateTour() {
  if (!tour)
    return;
  const Tour &current = GetTours()[*tour];
  const double now = ImGui::GetTime();
  // The camera arriving starts the stop's time; then, unless paused, on to the next (at once if
  // skipped to, which sets the time negative)
  if (tourStop < current.stops.size() && tourStopTime >= 0.0) {
    if (isTravelling || tourPaused)
      tourStopTime = now;
    if (now - tourStopTime < TOUR_DWELL)
      return;
  }
  const size_t next = tourStop == std::numeric_limits<size_t>::max() ? 0 : tourStop + 1;
  if (next >= current.stops.size()) {
    StopTour();
    ShowToast("The tour has ended", UI::Toasts::Kind::Success);
    return;
  }
  tourStop = next;
  tourStopTime = now;

  // Going to the stop
  const TourStop &stop = current.stops[next];
  if (sceneMode != SceneMode::SolarSystem)
    SetSceneMode(SceneMode::SolarSystem);
  double days = std::numeric_limits<double>::quiet_NaN();
  if (stop.date != nullptr) {
    if (const std::optional<double> parsed = ParseDate(stop.date))
      days = *parsed;
  }
  auto Position = [this](const char *name) -> std::optional<glm::dvec3> {
    for (const NamedBody &namedBody : namedBodies) {
      if (namedBody.name == name)
        return namedBody.body->GetPosition();
    }
    return std::nullopt;
  };
  const glm::dvec3 up(0.0, 1.0, 0.0);
  switch (stop.kind) {
  case StopKind::Body:
  case StopKind::Above: {
    if (!std::isnan(days))
      SetDate(days);
    const std::optional<glm::dvec3> position = Position(stop.name);
    if (!position)
      break;
    // Lit from the side: 50 degrees round from the Sun's direction, a little above (for the Sun,
    // from an arbitrary side)
    glm::dvec3 toSun = lightSource->GetPosition() - *position;
    if (glm::dot(toSun, toSun) < 1e-12)
      toSun = glm::dvec3(1.0, 0.0, 0.0);
    toSun = glm::normalize(glm::dvec3(toSun.x, 0.0, toSun.z));
    const glm::dvec3 side = glm::normalize(glm::cross(up, toSun));
    const double turn = glm::radians(50.0);
    const glm::dvec3 direction =
        stop.kind == StopKind::Above
            ? glm::normalize(toSun * 0.5 + side * 0.4 + up * 0.75)
            : glm::normalize(toSun * std::cos(turn) + side * std::sin(turn) + up * 0.2);
    GoToView(stop.name, direction, stop.zoom, std::numeric_limits<double>::quiet_NaN());
    break;
  }
  case StopKind::Sun:
  case StopKind::Space: {
    if (!std::isnan(days))
      SetDate(days);
    const double zoom = stop.kind == StopKind::Sun ? stop.zoom * Universe::AU_IN_UNITS
                                                   : stop.zoom * PARSEC_IN_UNITS;
    MoveTo(lightSource->GetPosition(), (float)zoom);
    const glm::vec2 pitchYaw = GetPitchYaw(glm::normalize(glm::dvec3(0.3, 0.8, 1.0)));
    TurnCamera(camera, pitchYaw.x - camera.GetPitch(),
               std::remainder(pitchYaw.y - camera.GetYaw(), 360.0f));
    break;
  }
  case StopKind::Landmark: {
    if (catalogue == nullptr)
      break; // (Skipped until the catalogues load)
    for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
      if (catalogue->landmarks[i].name == stop.name) {
        GoToLandmark(i);
        break;
      }
    }
    break;
  }
  case StopKind::Event: {
    const double from = std::isnan(days) ? solarSystem->GetTime() : days;
    for (const Universe::SkyEvent &event : Universe::FindEvents(from, from + 400.0)) {
      if (event.kind == stop.event && event.title.find(stop.name) != std::string::npos) {
        GoToView(event.body, event.viewDirection, stop.zoom, event.days);
        paused = true;
        break;
      }
    }
    break;
  }
  }
}

void Application::RenderTourCaption() {
  if (!tour)
    return;
  const Tour &current = GetTours()[*tour];
  if (tourStop >= current.stops.size())
    return;
  const TourStop &stop = current.stops[tourStop];
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();
  const float width = std::min(34.0f * ImGui::GetFontSize(), viewport->WorkSize.x - 2.0f * margin);
  const float y = viewport->WorkSize.y - margin -
                  (timeBarHeight > 0.0f ? timeBarHeight + margin : 0.0f);
  ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
  if (UI::BeginHud("##Tour", ImVec2(viewport->WorkSize.x * 0.5f, y), ImVec2(0.5f, 1.0f),
                   std::max(hudAlpha, 0.85f))) {
    ImGui::TextColored(UI::Colours::ACCENT, ICON_PLAY "  %s", current.name);
    ImGui::SameLine();
    ImGui::TextDisabled("%zu of %zu", tourStop + 1, current.stops.size());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(stop.caption);
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // Back, pause, on and stop
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginDisabled(tourStop == 0);
    if (UI::IconButton(ICON_CHEVRON_LEFT, "The last stop")) {
      // (UpdateTour goes on to the stop after tourStop)
      tourStop = tourStop >= 2 ? tourStop - 2 : std::numeric_limits<size_t>::max();
      tourStopTime = -1.0;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (UI::IconButton(tourPaused ? ICON_PLAY : ICON_PAUSE,
                       tourPaused ? "Carry on" : "Stay here"))
      tourPaused = !tourPaused;
    ImGui::SameLine();
    if (UI::IconButton(ICON_CHEVRON_RIGHT, "The next stop"))
      tourStopTime = -1.0;
    ImGui::SameLine();
    if (UI::IconButton(ICON_CLOSE, "End the tour"))
      StopTour();
    ImGui::PopStyleColor();
    // How long until the next stop
    if (!tourPaused && !isTravelling) {
      ImGui::SameLine();
      const float left = (float)std::max(0.0, TOUR_DWELL - (ImGui::GetTime() - tourStopTime));
      ImGui::ProgressBar(1.0f - left / (float)TOUR_DWELL,
                         ImVec2(-FLT_MIN, 3.0f * UI::GetScale()), "");
    }
  }
  UI::EndHud();
}

void Application::RenderTours() {
  UI::Hint("Sit back: each tour flies from view to view, with a caption at "
           "each. You can still look around, pause it or skip ahead.");
  ImGui::Spacing();
  const std::vector<Tour> &tours = GetTours();
  for (size_t i = 0; i < tours.size(); i++) {
    ImGui::PushID((int)i);
    const std::string label = std::string(ICON_PLAY "  ") + tours[i].name;
    if (ImGui::Selectable(label.c_str(), tour == i))
      StartTour(i);
    ImGui::Indent();
    ImGui::TextDisabled("%s (%zu stops)", tours[i].description, tours[i].stops.size());
    ImGui::Unindent();
    ImGui::Spacing();
    ImGui::PopID();
  }
  if (tour && UI::PillButton(ICON_CLOSE, "End the tour"))
    StopTour();
}
} // namespace SV
