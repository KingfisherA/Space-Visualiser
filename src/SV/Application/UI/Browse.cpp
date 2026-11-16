// The browse window: the solar system's bodies (each planet with its moons),
// places in the universe to go to, and the bookmarks
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/PlanetarySystem.hpp"

namespace SV {
namespace {
// The browse window's size (in font sizes), when it first opens
constexpr float BROWSE_WIDTH = 30.0f;
constexpr float BROWSE_HEIGHT = 30.0f;
} // namespace

void Application::RenderBrowseWindow() {
  if (!showBrowse)
    return;
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float margin = GetHudMargin();
  const float fontSize = ImGui::GetFontSize();
  // Under the top bar, right of the layer toolbar
  ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x + 2.0f * margin + 3.0f * fontSize,
             viewport->WorkPos.y + 3.0f * margin + ImGui::GetFrameHeight()),
      ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(BROWSE_WIDTH * fontSize,
                                  std::min(BROWSE_HEIGHT * fontSize,
                                           viewport->WorkSize.y * 0.7f)),
                           ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.94f);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, hudAlpha);
  // (Five tabs: wide enough for their names)
  ImGui::SetNextWindowSizeConstraints(ImVec2(BROWSE_WIDTH * fontSize, 0.0f),
                                      ImVec2(FLT_MAX, FLT_MAX));
  const bool open = ImGui::Begin(ICON_BROWSE "  Browse###Browse", &showBrowse,
                                 ImGuiWindowFlags_NoCollapse |
                                     ImGuiWindowFlags_NoDocking);
  ImGui::PopStyleVar();
  if (!open) {
    ImGui::End();
    return;
  }
  if (ImGui::BeginTabBar("##BrowseTabs")) {
    const char *names[BROWSE_TAB_COUNT] = {
        ICON_SUN " Bodies", ICON_PLACE " Places", ICON_BOOKMARK " Saved",
        ICON_CALENDAR " Events", ICON_PLAY " Tours"};
    for (int i = 0; i < BROWSE_TAB_COUNT; i++) {
      const ImGuiTabItemFlags flags =
          browseTabRequest == i ? ImGuiTabItemFlags_SetSelected : 0;
      if (!ImGui::BeginTabItem(names[i], nullptr, flags))
        continue;
      ImGui::BeginChild("##Content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoBackground);
      switch (i) {
      case BROWSE_TAB_BODIES:
        RenderBodyTree();
        break;
      case BROWSE_TAB_PLACES:
        RenderPlaces();
        break;
      case BROWSE_TAB_BOOKMARKS:
        RenderBookmarks();
        break;
      case BROWSE_TAB_EVENTS:
        RenderEvents();
        break;
      default:
        RenderTours();
        break;
      }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    browseTabRequest = -1;
    ImGui::EndTabBar();
  }
  ImGui::End();
}

void Application::RenderBodyTree() {
  // A body's row: a button to go to it, and what it is
  auto BodyRow = [this](const size_t index, const std::string &detail,
                        const std::string &about = {}) {
    const NamedBody &namedBody = namedBodies[index];
    ImGui::PushID((int)index);
    const bool following = followBody == namedBody.body ||
                           (isTravelling && travelBody == namedBody.body);
    const bool selected = infoBody == index;
    const std::string label =
        std::string(GetBodyIcon(namedBody.body->GetType())) + "  " +
        namedBody.name;
    if (ImGui::Selectable(label.c_str(), selected || following,
                          ImGuiSelectableFlags_AllowDoubleClick |
                              ImGuiSelectableFlags_AllowOverlap)) {
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        GoToBody(index);
      else
        SelectBody(index);
    }
    ImGui::SetItemTooltip("%s%sClick to show its details, double click to go to "
                          "it",
                          about.c_str(), about.empty() ? "" : "\n\n");
    ImGui::SameLine(ImGui::GetContentRegionMax().x -
                    ImGui::CalcTextSize(detail.c_str()).x -
                    ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
    ImGui::TextDisabled("%s", detail.c_str());
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    if (UI::IconButton(ICON_GO_TO, "Go to it", following,
                       ImGui::GetTextLineHeight() +
                           ImGui::GetStyle().FramePadding.y))
      GoToBody(index);
    ImGui::PopStyleColor();
    ImGui::PopID();
  };

  // The Sun and planets, each planet's moons (in order from it) under it, then
  // the dwarf planets and the comets
  const glm::dvec3 sun = lightSource->GetPosition();
  char text[96];
  for (const int group : {0, 1, 2, 3}) {
    if (group == 1)
      UI::SectionLabel("DWARF PLANETS");
    if (group == 2)
      UI::SectionLabel("COMETS");
    if (group == 3)
      UI::SectionLabel("SPACECRAFT");
    for (size_t i = 0; i < namedBodies.size(); i++) {
      const NamedBody &namedBody = namedBodies[i];
      if (!namedBody.parent.empty())
        continue;
      const CelestrialBodyType type = namedBody.body->GetType();
      const int bodyGroup = type == CelestrialBodyType::Spacecraft ? 3
                            : type == CelestrialBodyType::Comet    ? 2
                            : IsDwarfPlanet(namedBody.name)         ? 1
                                                                    : 0;
      if (bodyGroup != group)
        continue;
      if (namedBody.body == lightSource)
        text[0] = '\0';
      else if (!IsBodyShown(*namedBody.body))
        std::snprintf(text, sizeof(text), "not in flight");
      else
        std::snprintf(text, sizeof(text), "%.2f AU",
                      glm::distance(namedBody.body->GetPosition(), sun) /
                          Universe::AU_IN_UNITS);
      BodyRow(i, text);

      size_t moonCount = 0;
      for (size_t j = i + 1;
           j < namedBodies.size() && namedBodies[j].parent == namedBody.name;
           j++)
        moonCount++;
      if (moonCount == 0)
        continue;
      ImGui::Indent();
      ImGui::PushID(namedBody.name.c_str());
      const std::string header =
          moonCount == 1 ? "1 moon" : std::to_string(moonCount) + " moons";
      ImGui::PushStyleColor(ImGuiCol_Text, UI::Colours::TEXT_DIM);
      const bool expanded = ImGui::TreeNode("Moons", "%s", header.c_str());
      ImGui::PopStyleColor();
      if (expanded) {
        for (size_t j = i + 1; j <= i + moonCount; j++) {
          const auto &moon = static_cast<const Moon &>(*namedBodies[j].body);
          const Universe::MoonData &data = moon.GetData();
          std::snprintf(text, sizeof(text), "%s%.0f km", data.radiusEstimated ? "~" : "",
                        2.0 * data.radiusKm);
          std::string about =
              data.regular ? "Regular moon"
                           : "Irregular moon (a captured body on a distant, "
                             "inclined orbit)";
          if (data.radiusEstimated)
            about += "\nSize estimated from its brightness";
          if (data.fitError > 1.0)
            about += "\nPosition approximate (its orbit is strongly perturbed)";
          BodyRow(j, text, about);
        }
        ImGui::TreePop();
      }
      ImGui::PopID();
      ImGui::Unindent();
    }
  }
}

void Application::RenderPlaces() {
  // Places in the universe: the catalogue's best known, and scales of it
  auto Place = [](const char *icon, const char *name, const char *detail,
                      const std::function<void()> &go) {
    const std::string label = std::string(icon) + "  " + name;
    if (ImGui::Selectable(label.c_str()))
      go();
    if (detail != nullptr && detail[0] != '\0')
      ImGui::SetItemTooltip("%s", detail);
  };
  UI::SectionLabel("SCALES");
  Place(ICON_SUN, "The solar system", "From above the inner planets",
        [this] { GoToOverview(); });
  Place(ICON_SPARKLE, "The Milky Way", "Our galaxy, from outside", [this] {
    if (sceneMode != SceneMode::SolarSystem)
      SetSceneMode(SceneMode::SolarSystem);
    MoveTo(lightSource->GetPosition() + GetGalacticCentre() * PARSEC_IN_UNITS,
           (float)(60000.0 * PARSEC_IN_UNITS));
  });
  Place(ICON_SPARKLE, "The Local Group",
        "The Milky Way, Andromeda, Triangulum and their satellites", [this] {
          if (sceneMode != SceneMode::SolarSystem)
            SetSceneMode(SceneMode::SolarSystem);
          MoveTo(lightSource->GetPosition(), (float)(3.0e6 * PARSEC_IN_UNITS));
        });
  Place(ICON_SPARKLE, "The nearby universe",
        "The galaxies of the catalogues, out to about 300 Mpc", [this] {
          if (sceneMode != SceneMode::SolarSystem)
            SetSceneMode(SceneMode::SolarSystem);
          MoveTo(lightSource->GetPosition(), (float)(2.5e8 * PARSEC_IN_UNITS));
        });
  UI::SectionLabel("LANDMARKS");
  if (catalogue == nullptr) {
    ImGui::TextDisabled(pendingCatalogue.valid()
                            ? ICON_LOADING "  Loading the catalogues..."
                            : "No catalogues loaded");
    return;
  }
  for (const char *name :
       {"Sagittarius A*", "Alpha Centauri", "Betelgeuse", "TRAPPIST-1",
        "Orion Nebula", "Crab Nebula", "PSR B0531+21 (Crab)", "Pleiades",
        "Omega Centauri", "Large Magellanic Cloud", "Andromeda Galaxy",
        "Whirlpool Galaxy"}) {
    for (size_t i = 0; i < catalogue->landmarks.size(); i++) {
      const CatalogueLandmark &landmark = catalogue->landmarks[i];
      if (landmark.name != name)
        continue;
      ImGui::PushID((int)i);
      Place(ICON_PLACE, name, landmark.description.c_str(),
            [this, i] { GoToLandmark(i); });
      ImGui::SameLine(ImGui::GetContentRegionMax().x -
                      ImGui::CalcTextSize(GetCatalogueKindName(landmark.kind)).x);
      ImGui::TextDisabled("%s", GetCatalogueKindName(landmark.kind));
      ImGui::PopID();
      break;
    }
  }
}

void Application::RenderBookmarks() {
  // Saving the view
  const bool canSave = sceneMode == SceneMode::SolarSystem;
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x -
                          ImGui::CalcTextSize(ICON_BOOKMARK_PLUS "  Save view").x -
                          3.0f * ImGui::GetStyle().FramePadding.x -
                          ImGui::GetStyle().ItemSpacing.x);
  const bool entered =
      ImGui::InputTextWithHint("##BookmarkName", "Name this view",
                               bookmarkName.data(), bookmarkName.size(),
                               ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  ImGui::BeginDisabled(!canSave);
  if ((UI::PillButton(ICON_BOOKMARK_PLUS, "Save view", true) || entered) &&
      canSave) {
    AddBookmark(bookmarkName.data());
    bookmarkName[0] = '\0';
  }
  ImGui::EndDisabled();
  ImGui::SetItemTooltip("Saves where the camera is, how it is turned and the "
                        "date (kept between runs)");
  ImGui::Spacing();

  if (bookmarks.empty()) {
    UI::Hint("No bookmarks yet. Save a view to come back to it: where the "
             "camera is, how it is turned and the date.");
    return;
  }
  std::optional<size_t> removed;
  for (size_t i = 0; i < bookmarks.size(); i++) {
    const Bookmark &bookmark = bookmarks[i];
    ImGui::PushID((int)i);
    const std::string label = std::string(ICON_BOOKMARK "  ") + bookmark.name;
    if (ImGui::Selectable(label.c_str(), false,
                          ImGuiSelectableFlags_AllowOverlap))
      GoToBookmark(bookmark);
    ImGui::SetItemTooltip("Go to it");
    const std::string detail =
        (bookmark.body.empty() ? std::string() : bookmark.body + ", ") +
        FormatDate(bookmark.days).substr(0, 10);
    ImGui::SameLine(ImGui::GetContentRegionMax().x -
                    ImGui::CalcTextSize(detail.c_str()).x -
                    ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
    ImGui::TextDisabled("%s", detail.c_str());
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    if (UI::IconButton(ICON_DELETE, "Delete it", false,
                       ImGui::GetTextLineHeight() +
                           ImGui::GetStyle().FramePadding.y))
      removed = i;
    ImGui::PopStyleColor();
    ImGui::PopID();
  }
  if (removed)
    bookmarks.erase(bookmarks.begin() + (std::ptrdiff_t)*removed);
}
} // namespace SV
