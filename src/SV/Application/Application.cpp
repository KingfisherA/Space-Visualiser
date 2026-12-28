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
#include <thread>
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
#include "SV/Application/DebugHooks.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Graphics/AdaptiveResolution.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/Profiler.hpp"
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

namespace SV
{
	namespace
	{
		// Mirrors the push constants in Shaders/Grid.vert and Grid.frag
		struct GridPushConstants
		{
			glm::mat4 transform;
			glm::vec4 params; // x = fade distance, y = opacity
		};

		// Where ImGui keeps the window layout (imgui.ini): a per-user settings
		// directory, so it is the same however Space Visualiser is launched (an app
		// bundle is started in "/")
		std::filesystem::path GetSettingsDirectory()
		{
			auto FromEnvironment = [](const char* name) -> std::filesystem::path
			{
#ifdef _MSC_VER
#pragma warning(suppress \
				: 4996) // getenv is fine: the value is copied straight away
#endif
				const char* value = std::getenv(name);
				return value != nullptr ? std::filesystem::path(value)
										: std::filesystem::path();
			};
#if defined(__APPLE__)
			const std::filesystem::path base =
				FromEnvironment("HOME") / "Library" / "Application Support";
			const char* name = "Space Visualiser";
#elif defined(_WIN32)
			const std::filesystem::path base = FromEnvironment("APPDATA");
			const char* name = "Space Visualiser";
#else
			std::filesystem::path base = FromEnvironment("XDG_CONFIG_HOME");
			if (base.empty() && !FromEnvironment("HOME").empty())
				base = FromEnvironment("HOME") / ".config";
			const char* name = "space-visualiser";
#endif
			return base.empty() || !base.is_absolute() ? std::filesystem::current_path()
													   : base / name;
		}

		// A line list grid on the XZ plane, from (0, 0, 0) to (scale, 0, scale)
		DH::Mesh_F32 CreateGridLines(float scale, unsigned int lines)
		{
			const uint32_t rowSize = lines + 1;
			DH::Mesh_F32 mesh(3, (size_t)rowSize * rowSize * 3, 0, 0,
							  (size_t)lines * lines * 8);
			std::vector<float>& vertices = mesh.GetVertexArray();
			std::vector<uint32_t>& indices = mesh.GetIndicesArray();

			size_t v = 0;
			for (uint32_t j = 0; j <= lines; ++j)
			{
				for (uint32_t i = 0; i <= lines; ++i)
				{
					vertices[v++] = ((float)i / (float)lines) * scale;
					vertices[v++] = 0.0f;
					vertices[v++] = ((float)j / (float)lines) * scale;
				}
			}

			size_t k = 0;
			for (uint32_t j = 0; j < lines; ++j)
			{
				for (uint32_t i = 0; i < lines; ++i)
				{
					const uint32_t row1 = j * rowSize;
					const uint32_t row2 = (j + 1) * rowSize;
					for (uint32_t index : { row1 + i, row1 + i + 1, row1 + i + 1, row2 + i + 1,
											row2 + i + 1, row2 + i, row2 + i, row1 + i })
						indices[k++] = index;
				}
			}
			return mesh;
		}
	} // namespace

	Application::Application() : DH::GraphicsApp("Space Visualiser", 1280, 800,
												 DH::FramebufferSpecification{
													 800,
													 600,
													 1,
													 { DH::FramebufferAttachment(DH::Format::RGBA8),
													   DH::FramebufferAttachment(DH::Format::D24S8) } }) {}

	Application::~Application() = default;

	bool Application::OnInit()
	{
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
				  << mDeviceStr << ", " << mVendorStr << ")\n";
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
		sceneContext.targetLayout = BloomCompositor::GetDisplaySceneLayout();

		const FrameUniforms frameUniforms{};
		frameUniformBuffer =
			DH::Buffer::Create({ sizeof(FrameUniforms), DH::BufferUsage::Uniform,
								 DH::BufferMemory::Dynamic },
							   &frameUniforms);
		sceneContext.frameLayout =
			DH::BindGroupLayout::Create({ { 0, DH::ShaderResourceType::UniformBuffer,
											DH::ShaderStage::AllGraphics } });
		sceneContext.frameGroup = DH::BindGroup::Create(
			sceneContext.frameLayout,
			{ DH::BindGroupEntry::UniformBuffer(0, frameUniformBuffer) });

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

		// The scene onto the viewport
		SceneContext displayContext = sceneContext;
		displayContext.targetLayout = mViewportFramebuffer->GetLayout();
		finalCompositor = umake<BloomCompositor>(displayContext, true);

		const unsigned char black[4] = { 0, 0, 0, 255 };
		sceneContext.blackTexture =
			DH::Texture2D::Create({ 1, 1 }, black, DH::Format::RGBA8);

		CreateActions();
		return true;
	}

	void Application::CreateScene()
	{
		// Grid
		gridMesh = DH::GPUMesh::Create(CreateGridLines(1.0f, GRID_LINES));
		DH::GraphicsPipelineDesc gridDesc;
		gridDesc.vertexShader = Shaders::Create("Grid.vert");
		gridDesc.fragmentShader = Shaders::Create("Grid.frag");
		gridDesc.vertexBindings = gridMesh->GetVertexBindings();
		gridDesc.vertexAttributes = gridMesh->GetVertexAttributes();
		gridDesc.topology = DH::PrimitiveTopology::Lines;
		// Faded transparent lines that never hide what is behind them
		gridDesc.depth = { true, false, DH::CompareOp::Less };
		gridDesc.blend = DH::BlendPreset::Alpha;
		gridDesc.targetLayout = sceneContext.targetLayout;
		gridDesc.bindGroupLayouts = { sceneContext.frameLayout };
		gridDesc.pushConstantSize = sizeof(GridPushConstants);
		gridPipeline = DH::GraphicsPipeline::Create(gridDesc);
		orbitRenderer = umake<OrbitRenderer>(sceneContext);
		skyLines = umake<SkyLinesRenderer>(sceneContext);
		cometRenderer = umake<CometRenderer>(sceneContext);
		spacecraftRenderer = umake<SpacecraftRenderer>(sceneContext);

		// The solar system
		starRenderer = make<StarRenderer>(sceneContext);
		planetRenderer = make<PlanetRenderer>(sceneContext);
		solarSystem = umake<Universe::PlanetarySystem>(starRenderer, planetRenderer);

		// The Sun, planets and moons where they are today, to scale
		for (const Universe::SolarSystemBody& body :
			 Universe::CreateSolarSystem(*solarSystem, Universe::DaysSinceJ2000Now()))
			namedBodies.push_back({ body.name, body.body, body.parent });
		lightSource = namedBodies.front().body;

		// Earth's satellites, after everything else (see NamedBody)
		for (const NamedBody& earth : std::vector<NamedBody>(namedBodies))
		{
			if (earth.name != "Earth" || !earth.parent.empty())
				continue;
			for (const sRef<Satellite>& satellite :
				 LoadSatellites(GetCatalogueDirectory(), solarSystem->GetTime()))
			{
				solarSystem->AddSatellite(satellite, earth.body);
				namedBodies.push_back({ satellite->GetElements().name, satellite, "" });
			}
		}

		RecordDefaultSettings();
		ApplySettings();
		BuildSearchIndex();

		// Start where the debug hooks say, if any are set (Earth otherwise)
		ApplyStartupHooks();

		// The catalogues (stars, galaxies, nebulae and pulsars) load in the
		// background
		pendingCatalogue = std::async(std::launch::async, []()
									  { return LoadCatalogue(GetCatalogueDirectory()); });
	}

	void Application::OnDestroy()
	{
		Trackpad::Uninstall();
		if (loadStage >= LoadStage::LoadTextures)
			SaveSettings();

		// GPU resources must be released before Dahlia destroys the device
		DH::GPUContext::Get()->WaitIdle();
		splashScreen.reset();
		aboutIcon.reset();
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
		// The bodies the camera follows or travels to, in this scene and those left, keep their
		// meshes and textures alive
		followBody.reset();
		travelBody.reset();
		sceneCameras = {};
		lightSource.reset();
		solarSystem.reset();
		planetRenderer.reset();
		starRenderer.reset();
		orbitRenderer.reset();
		smallBodyRenderer.reset();
		cometRenderer.reset();
		spacecraftRenderer.reset();
		skyLines.reset();
		finalCompositor.reset();
		gridPipeline.reset();
		gridMesh.reset();
		sceneContext = SceneContext{};
		frameUniformBuffer.reset();

		DH::GraphicsApp::OnDestroy();
	}

	void Application::UpdateProjectionMatrix()
	{
		const float width = (float)mViewportFramebuffer->GetWidth();
		const float height = (float)mViewportFramebuffer->GetHeight();
		if (width <= 0.0f || height <= 0.0f)
			return;

		// Fit the near and far planes to the bodies (in render coordinates, around
		// the camera), so the depth buffer's precision is spent where the nearest
		// body is
		const glm::vec3& eye = camera.GetActualPosition();
		if (sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar ||
			sceneMode == SceneMode::Nebula || sceneMode == SceneMode::Stars)
		{
			// Only the frame's camera is used (each pixel's ray is traced or marched),
			// so the planes are nominal
			const float fieldOfView =
				sceneMode == SceneMode::Nebula  ? GetNebulaPreset(nebulaType).fieldOfView
				: sceneMode == SceneMode::Stars ? STAR_FOV
												: COMPACT_OBJECT_FOV;
			projectionMatrix =
				glm::perspective(glm::radians(fieldOfView), width / height,
								 MIN_NEAR_PLANE, 10.0f * GetMaxZoom());
			return;
		}
		if (sceneMode == SceneMode::Galaxy)
		{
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
		if (solarSystem != nullptr)
		{
			for (const sRef<CelestrialBody>& body : solarSystem->GetBodies())
			{
				const float distance = glm::distance(body->GetTranslation(), eye);
				const float radius = body->GetScale().x;
				nearest = std::min(nearest, distance - GetOuterRadius(*body) *
														   BODY_SURFACE_EXTENT);
				farthest = std::max(farthest, distance + radius * BODY_BOUNDING_EXTENT);
			}
			// And all of each orbit drawn
			if (showOrbits && sceneMode == SceneMode::SolarSystem)
			{
				for (const OrbitRenderer::Line& line : orbitLines)
				{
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

	void Application::OnViewportResize()
	{
		GraphicsApp::OnViewportResize();
		GetDisplaySettings().pixelScale = pendingPixelScale;
		UpdateProjectionMatrix();
	}

	glm::vec2 Application::GetViewportSize() const
	{
		return glm::vec2((float)mViewportFramebuffer->GetWidth(),
						 (float)mViewportFramebuffer->GetHeight()) /
			   GetDisplaySettings().pixelScale;
	}

	void Application::MoveTo(const sRef<CelestrialBody>& body, const float zoom)
	{
		camera.StopKeyMovement();
		travelBody = body;
		travelBodyPosition = body->GetPosition();
		travelZoom = zoom;
		isTravelling = true;
		followBody = nullptr;
	}

	void Application::MoveTo(const glm::dvec3& point, const float zoom)
	{
		camera.StopKeyMovement();
		travelBody = nullptr;
		travelPoint = point;
		travelBodyPosition = point;
		travelZoom = zoom;
		isTravelling = true;
		followBody = nullptr;
	}

	void Application::StopFollowing()
	{
		isTravelling = false;
		followBody = nullptr;
		starFocus.reset();
	}

	float Application::GetMinZoom() const
	{
		if (sceneMode == SceneMode::Galaxy)
			return GALAXY_MIN_ZOOM;
		if (sceneMode == SceneMode::BlackHole)
			return BLACK_HOLE_MIN_ZOOM;
		if (sceneMode == SceneMode::Pulsar)
			return PULSAR_MIN_ZOOM;
		if (sceneMode == SceneMode::Nebula)
			return NEBULA_MIN_ZOOM;
		if (sceneMode == SceneMode::Stars)
		{
			const float radius = starFocus.has_value()
									 ? starSystemRenderer->GetNodeRadius(*starFocus)
									 : 0.0f;
			return std::max(STAR_MIN_ZOOM, STAR_MIN_ZOOM_PER_RADIUS * radius);
		}
		const sRef<CelestrialBody>& body = isTravelling ? travelBody : followBody;
		float minZoom =
			body != nullptr
				? std::max(MIN_ZOOM, MIN_ZOOM_PER_RADIUS * GetOuterRadius(*body))
				: MIN_ZOOM;
		// Outside a black hole's horizon (or a neutron star) the camera is centred on
		if (showUniverse && universeRenderer != nullptr)
		{
			const glm::dvec3 centre = GetUniverseCentre();
			minZoom = std::max(minZoom, (float)(universeRenderer->GetMinZoom(centre) *
												PARSEC_IN_UNITS));
		}
		return minZoom;
	}

	float Application::GetMaxZoom() const
	{
		switch (sceneMode)
		{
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

	void Application::UpdateCamera(const float deltaTime)
	{
		// W/A/S/D move the camera's centre relative to where it is looking
		// (Camera3D::GetKeyDirection: forwards and backwards along its view, and to
		// its left and right), any number held together (GraphicsApp::IsKeyHeld), at
		// a speed in proportion to the zoom so they work at any scale. The camera
		// eases up to speed and back to rest (Camera3D::UpdateKeyMovement, called
		// every frame so it can slow down after the keys are released). They work
		// while the viewport is focused or under the cursor, and no text is being
		// typed (ImGui's WantCaptureKeyboard is set whenever any of its windows is
		// focused, the viewport included, as keyboard navigation is enabled).
		const ImGuiIO& io = ImGui::GetIO();
		glm::vec3 keyDirection(0.0f);
		if ((mIsViewportFocused || isViewportHovered) && !io.WantTextInput)
			keyDirection = camera.GetKeyDirection(
				IsKeyHeld(DH::KeyCode::K_W), IsKeyHeld(DH::KeyCode::K_S),
				IsKeyHeld(DH::KeyCode::K_A), IsKeyHeld(DH::KeyCode::K_D));
		float keySpeed = 0.0f;
		if (glm::length(keyDirection) > 1e-6f)
		{
			StopFollowing();
			// No faster than the distance to the nearest body's surface allows, so the
			// camera slows as it nears one (to see its surface close up) rather than
			// flying through it
			float distance = camera.GetZoom();
			if (sceneMode == SceneMode::SolarSystem && solarSystem != nullptr)
			{
				for (const sRef<CelestrialBody>& body : solarSystem->GetBodies())
				{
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

		if (isTravelling)
		{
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
			if (far)
			{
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
				std::abs(std::log(zoom / travelZoom)) < THRESHOLD)
			{
				isTravelling = false;
				followBody = travelBody;
				cameraOrigin = target;
				camera.SetZoom(travelZoom);
			}
			else
			{
				camera.SetZoom(zoom);
			}
		}
		else
		{
			if (followBody != nullptr)
				cameraOrigin = followBody->GetPosition();
			if (sceneMode == SceneMode::Stars && starFocus.has_value())
				cameraOrigin = starSystemRenderer->GetNodePosition(*starFocus);
			// Never inside the body being followed or past the solar system (travel
			// eases into its own zoom, so is left alone)
			camera.SetZoom(std::clamp(camera.GetZoom(), GetMinZoom(), GetMaxZoom()));
		}

		if (const std::optional<double> spin = GetDebugHooks().spin)
			TurnCamera(camera, 0.0f, (float)*spin * deltaTime);
		camera.UpdateCamera(deltaTime);

		// Back in the solar system, its own coordinates are precise enough (and the
		// Sun's wobble about its barycentre shows). Not while setting out from it.
		if (sceneMode == SceneMode::SolarSystem && universeAnchor.has_value() &&
			!isTravelling &&
			GetSunDistance() < SOLAR_SYSTEM_EXTENT * Universe::AU_IN_UNITS)
			universeAnchor.reset();
	}

	void Application::ClearViewport(DH::CommandList& cmd)
	{
		ClearTarget(cmd, *mViewportFramebuffer);
	}

	void Application::ClearTarget(DH::CommandList& cmd, DH::Framebuffer& target)
	{
		DH::RenderPassDesc pass;
		pass.target = &target;
		pass.clearColour = { 0.0f, 0.0f, 0.0f, 1.0f };
		cmd.BeginRenderPass(pass);
		cmd.EndRenderPass();
	}

	void Application::PaceFrame()
	{
		DisplaySettings& display = GetDisplaySettings();
		if (display.vsync != mWindow->GetVSync())
			mWindow->SetVSync(display.vsync);

		// The frame rate cap: each frame starts at least an interval after the last. While
		// nothing moves (time paused, no input for a few seconds, no travel or tour), at most
		// IDLE_FRAME_RATE, to save power: what is drawn barely changes.
		using Clock = std::chrono::steady_clock;
		constexpr int IDLE_FRAME_RATE = 30;
		constexpr double IDLE_SECONDS = 3.0;
		int cap = GetFrameRateCap();
		const bool idle = display.idleThrottle && loadStage == LoadStage::Loaded && paused &&
						  !isTravelling && !tour.has_value() && ImGui::GetTime() - lastActivityTime > IDLE_SECONDS;
		if (idle)
			cap = cap > 0 ? std::min(cap, IDLE_FRAME_RATE) : IDLE_FRAME_RATE;
		if (cap > 0)
		{
			const auto interval = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / cap));
			const auto start = std::max(nextFrameStart, Clock::now());
			std::this_thread::sleep_until(start);
			// (Not more than a frame behind, so a slow frame does not let the next few through)
			nextFrameStart = std::max(start + interval, Clock::now());
		}

		// The adaptive quality, from the GPU's times (which it times when either needs them)
		DH::GPUContext* ctx = DH::GPUContext::Get();
		ctx->SetGPUTimingEnabled(GetProfiler().IsEnabled() || display.adaptiveQuality);
		const double refresh = std::max(mWindow->GetRefreshRate(), 1.0);
		const double frameRate = cap > 0 ? std::min((double)cap, refresh) : refresh;
		const float qualityFactor = VolumetricQualityFactor(GetVolumetricQuality());
		if (ctx->IsGPUTimingEnabled())
		{
			const DH::GPUTimings timings = ctx->GetGPUTimings();
			adaptiveResolution.Update(display.adaptiveQuality, timings.frame, timings.frameMilliseconds,
									  1000.0 / frameRate, qualityFactor, display.rayMarched);
		}
		else
		{
			// No GPU times (OpenGL on macOS): the frames' own
			adaptiveFrame++;
			adaptiveResolution.Update(display.adaptiveQuality, adaptiveFrame, mDeltaTime * 1000.0, 1000.0 / frameRate,
									  qualityFactor, display.rayMarched, false);
		}
		display.adaptiveScale = adaptiveResolution.GetScale();
		display.rayMarched = false;
	}

	bool Application::RenderFrame(DH::CommandList& cmd)
	{
		PaceFrame();
		GetProfiler().BeginFrame(mDeltaTime * 1000.0);
		if (splashScreen != nullptr)
		{
			splashScreen->Update(mDeltaTime);
			if (splashScreen->IsFinished())
			{
				// Its icon may still be in use by the frame in flight
				DH::GPUContext::Get()->WaitIdle();
				splashScreen.reset();
			}
		}

		// Each slow loading step runs in its own frame, while the last frame (showing
		// the splash screen and what it is waiting for) is on screen
		switch (loadStage)
		{
			case LoadStage::Start:
				loadStage = LoadStage::CreateScene;
				ClearViewport(cmd);
				return false;
			case LoadStage::CreateScene:
				CreateScene();
				LogLoadTime("Created the scene");
				loadStage = LoadStage::Precompute;
				ClearViewport(cmd);
				return false;
			case LoadStage::Precompute:
				// PlanetRenderer::Prepare precomputes the atmospheres in this frame
				loadStage = LoadStage::LoadTextures;
				framesUntilAtmospheresReady = 2;
				break;
			default:
				break;
		}

		// Take a screenshot this many seconds after loading (a debug hook)
		// Timed from the end of loading, which on a slow (software) renderer takes minutes
		if (const std::optional<double> after = GetDebugHooks().screenshotAfter)
		{
			static bool taken = false;
			static double loadedAt = -1.0;
			if (loadStage == LoadStage::Loaded && loadedAt < 0.0)
				loadedAt = ImGui::GetTime();
			if (!taken && loadedAt >= 0.0 && ImGui::GetTime() - loadedAt > *after)
			{
				taken = true;
				screenshotRequested = true;
			}
		}
		// Profile for this many seconds after loading (and one to settle), then print it (a debug
		// hook)
		if (const std::optional<double> seconds = GetDebugHooks().profileFor)
		{
			static double loadedAt = -1.0;
			static bool printed = false;
			if (loadStage == LoadStage::Loaded && loadedAt < 0.0)
				loadedAt = ImGui::GetTime();
			if (loadedAt >= 0.0 && !printed)
			{
				const double since = ImGui::GetTime() - loadedAt;
				if (since > 1.0 && !GetProfiler().IsEnabled())
					GetProfiler().SetEnabled(true);
				if (since > 1.0 + *seconds)
				{
					printed = true;
					std::cout << "[SV] Profile:\n" << GetProfiler().ToCsv() << "adaptive,ray march scale,"
							  << adaptiveResolution.GetScale() << ',' << adaptiveResolution.GetStep() << '\n'
							  << std::flush;
				}
			}
		}
		if (screenshotRequested)
		{
			screenshotRequested = false;
			SaveScreenshot();
		}

		// The first frame's delta covers start up, and the atmosphere precompute
		// makes a long frame; clamp so the camera and simulation don't jump
		const double frameTime = std::min(mDeltaTime, MAX_FRAME_TIME);
		const float deltaTime = (float)frameTime;
		// What is only animated (not simulated) moves on by the frame's time, or is held at the
		// debug hook's
		double animationStep = frameTime;
		if (const std::optional<double> held = GetDebugHooks().time)
		{
			animationStep = heldAnimation ? 0.0 : *held;
			heldAnimation = true;
			animationTime = ANIMATION_SPEED * *held;
		}
		else
			animationTime += ANIMATION_SPEED * frameTime;

		// The simulation first, so the camera follows a body to where it is this
		// frame
		if (!paused)
		{
			const CpuScope scope("Simulation");
			solarSystem->Update(frameTime * timeDirection * daysPerSecond *
								SECONDS_PER_DAY);
		}
		if (sceneMode == SceneMode::Stars)
			starSystemRenderer->Update(animationStep);
		UpdateCamera(deltaTime);
		UpdateExposureAdaptation(deltaTime);
		if (sceneMode == SceneMode::SolarSystem)
		{
			solarSystem->SetRenderOrigin(cameraOrigin);
			const CpuScope scope("Orbit lines");
			UpdateOrbitLines();
		}
		UpdateProjectionMatrix();

		const glm::mat4& view = camera.GetViewMatrix();
		viewProjection = projectionMatrix * view;
		FrameUniforms frame;
		frame.viewProjection = viewProjection;
		frame.view = view;
		frame.projection = projectionMatrix;
		frame.cameraPosition = glm::vec4(camera.GetActualPosition(), 1.0f);
		frame.cameraCentre = glm::vec4(camera.GetCentrePosition(), 1.0f);
		frame.sun =
			glm::vec4(lightSource->GetTranslation(), lightSource->GetScale().x);
		// (The drift's turn is wrapped in doubles: the date runs to tens of thousands
		// of days)
		const double cloudDrift = solarSystem->GetTime() / CLOUD_DRIFT_DAYS;
		frame.times =
			glm::vec4((float)animationTime, (float)animationTime * 0.05f,
					  (float)(cloudDrift - std::floor(cloudDrift)), 0.0f);
		frame.display = glm::vec4(GetSolarSystemExposure(), 0.0f, auroraBrightness,
								  (float)GetDisplaySettings().toneMap);
		if (sceneMode == SceneMode::Galaxy)
		{
			const GpuScope scope(cmd, "Galaxy test");
			RenderGalaxyTest(cmd, frame);
			return true;
		}
		if (sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar)
		{
			const GpuScope scope(cmd, "Compact object test");
			RenderCompactObjectTest(cmd, frame, animationStep);
			return true;
		}
		if (sceneMode == SceneMode::Nebula)
		{
			const GpuScope scope(cmd, "Nebula test");
			RenderNebulaTest(cmd, frame, animationStep);
			return true;
		}
		if (sceneMode == SceneMode::Stars)
		{
			const GpuScope scope(cmd, "Star test");
			RenderStarTest(cmd, frame);
			return true;
		}
		SetOccluders(frame);
		frameUniformBuffer->Update(&frame, sizeof(frame));

		// Atmosphere precomputation and texture uploads happen outside the scene pass
		{
			const GpuScope scope(cmd, "Atmospheres and uploads");
			planetRenderer->Prepare(cmd);
		}
		{
			const GpuScope scope(cmd, "Jupiter's clouds");
			const std::optional<int> hook = GetDebugHooks().jupiter;
			planetRenderer->UpdateClouds(cmd, frame, GetPointAngle(glm::radians(FOV)), animationStep,
										 hook ? *hook != 0 : planetRenderer->proceduralJupiter);
		}
		if (framesUntilAtmospheresReady > 0 && --framesUntilAtmospheresReady == 0)
			LogLoadTime("Prepared the atmospheres");

		// The universe behind the solar system (once its catalogues have loaded)
		if (catalogue == nullptr && pendingCatalogue.valid() &&
			pendingCatalogue.wait_for(std::chrono::seconds(0)) ==
				std::future_status::ready)
		{
			catalogue = umake<Catalogue>(pendingCatalogue.get());
			LogLoadTime("Loaded the catalogues");
			for (const std::string& line : catalogue->report)
				std::cout << "Catalogue: " << line << '\n';
			universeRenderer = umake<UniverseRenderer>(sceneContext, *catalogue);
			universeRenderer->starRenderer = starRenderer;
			smallBodyRenderer =
				umake<SmallBodyRenderer>(sceneContext, catalogue->smallBodies);
			catalogue->smallBodies = {};
			skyLines->SetConstellations(catalogue->constellations);
			for (const Constellation& constellation : catalogue->constellations)
				constellationLabels.push_back(
					{ constellation.name, constellation.labelDirection });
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
			ApplyLandmarkHook();
		}
		const bool drawUniverse = showUniverse && universeRenderer != nullptr;
		if (drawUniverse)
			RenderUniverse(cmd, animationStep);
		if (!IsSolarSystemShown())
		{
			if (!drawUniverse)
				ClearTarget(cmd, GetSceneTarget());
			if (GetSkyLinesPresence() > 0.0f)
			{
				DH::RenderPassDesc linesPass;
				linesPass.target = &GetSceneTarget();
				linesPass.colourLoadOp = DH::LoadOp::Load;
				const GpuScope scope(cmd, "Sky lines");
				cmd.BeginRenderPass(linesPass);
				RenderSkyLines(cmd);
				cmd.EndRenderPass();
			}
			return true;
		}

		const glm::vec3& cameraPosition = camera.GetActualPosition();
		planetRenderer->PopulateDistanceCache(cameraPosition);
		starRenderer->PopulateDistanceCache(cameraPosition);

		DH::RenderPassDesc pass;
		pass.target = &GetSceneTarget();
		pass.clearColour = { 0.0f, 0.0f, 0.0f, 1.0f };
		// Over the universe
		pass.colourLoadOp = drawUniverse ? DH::LoadOp::Load : DH::LoadOp::Clear;
		// Profiling, the pass may be split where its parts are drawn, so each is timed (each part
		// loading what the last stored: not with a multisampled viewport, whose depth isn't kept)
		const bool split = GetProfiler().IsEnabled() && profileSceneParts &&
						   !GetSceneTarget().IsMultisampled();
		std::optional<GpuScope> part;
		part.emplace(cmd, split ? "Sky lines and grid" : "Solar system");
		auto Part = [&](const char* name)
		{
			if (!split)
				return;
			cmd.EndRenderPass();
			part.reset();
			part.emplace(cmd, name);
			DH::RenderPassDesc next = pass;
			next.colourLoadOp = DH::LoadOp::Load;
			next.depthLoadOp = DH::LoadOp::Load;
			cmd.BeginRenderPass(next);
			cmd.BindGroup(0, *sceneContext.frameGroup);
		};
		cmd.BeginRenderPass(pass);

		RenderSkyLines(cmd);
		cmd.BindGroup(0, *sceneContext.frameGroup);

		if (showGrid)
			RenderGrid(cmd);

		// Draw the furthest kind of body first so blending (coronas, atmospheres)
		// composites correctly
		// (In points: the smallest discs drawn look the same at any pixel scale)
		const float pixelAngle = GetPointAngle(glm::radians(FOV));
		Part("Planets, moons and the Sun");
		auto RenderPlanets = [&]()
		{
			planetRenderer->Render(cmd, polygonMode, cameraPosition, pixelAngle);
		};
		auto RenderStars = [&]()
		{ starRenderer->Render(cmd, polygonMode); };
		if (planetRenderer->GetClosestDistance() <=
			starRenderer->GetClosestDistance())
		{
			RenderStars();
			RenderPlanets();
		}
		else
		{
			RenderPlanets();
			RenderStars();
		}

		// Over the bodies, so those in front of them hide them
		Part("Orbits, asteroids, comets and spacecraft");
		if (showOrbits)
			orbitRenderer->Render(cmd, orbitLines, cameraOrigin);
		if (showSmallBodies && smallBodyRenderer != nullptr)
		{
			SmallBodyRenderer::View smallBodyView;
			smallBodyView.sun = lightSource->GetTranslation();
			smallBodyView.days = solarSystem->GetTime();
			smallBodyView.auInUnits = (float)Universe::AU_IN_UNITS;
			smallBodyView.zoom = (float)(camera.GetZoom() / Universe::AU_IN_UNITS);
			smallBodyView.viewport = GetViewportSize();
			smallBodyView.opacity = GetSolarSystemPresence();
			smallBodyRenderer->Render(cmd, smallBodyView);
		}
		{
			// The comets' nuclei, and (if shown) their comae and tails
			std::vector<const Comet*> comets;
			for (const NamedBody& namedBody : namedBodies)
			{
				if (namedBody.body->GetType() == CelestrialBodyType::Comet)
					comets.push_back(static_cast<const Comet*>(namedBody.body.get()));
			}
			CometRenderer::View cometView;
			cometView.sun = lightSource->GetTranslation();
			cometView.camera = cameraPosition;
			cometView.pixelAngle = pixelAngle;
			cometView.opacity = GetSolarSystemPresence();
			cometView.showTails = showCometTails;
			cometRenderer->Render(cmd, comets, cometView);
		}
		if (showSpacecraft)
		{
			// The spacecraft's paths
			std::vector<const Spacecraft*> spacecraft;
			for (const NamedBody& namedBody : namedBodies)
			{
				if (namedBody.body->GetType() == CelestrialBodyType::Spacecraft)
					spacecraft.push_back(static_cast<const Spacecraft*>(namedBody.body.get()));
			}
			SpacecraftRenderer::View spacecraftView;
			spacecraftView.sun = lightSource->GetPosition() - cameraOrigin;
			spacecraftView.camera = glm::dvec3(cameraPosition);
			spacecraftView.days = solarSystem->GetTime();
			spacecraftView.opacity = GetSolarSystemPresence();
			spacecraftRenderer->Render(cmd, spacecraft, spacecraftView);
		}

		// The Sun's glare when it is far away, over everything (fading out as the
		// universe draws the Sun as one of its stars)
		const glm::vec2 viewportSize = GetViewportSize();
		const float flareIntensity = starRenderer->flareIntensity;
		if (drawUniverse)
			starRenderer->flareIntensity *= 1.0f - universeView.sunVisibility;
		Part("The Sun's glare");
		starRenderer->RenderFlares(cmd,
								   FlareView{ viewProjection, cameraPosition,
											  projectionMatrix[1][1], viewportSize },
								   solarSystem->GetBodies());
		starRenderer->flareIntensity = flareIntensity;

		cmd.EndRenderPass();
		part.reset();
		return true;
	}

	DH::Framebuffer& Application::GetSceneTarget()
	{
		return finalCompositor->GetSceneTarget(mViewportFramebuffer->GetWidth(), mViewportFramebuffer->GetHeight(), 1.0f);
	}

	void Application::OnRender(DH::CommandList& cmd)
	{
		if (!RenderFrame(cmd))
			return;
		// The scene, drawn in light, bloomed and tone mapped onto the display. (Nebulae, black holes and the
		// star test have a bloom of their own.)
		const float bloom = sceneMode == SceneMode::SolarSystem ? sceneBloom
							: sceneMode == SceneMode::Galaxy	? GALAXY_TEST_BLOOM
																: 0.0f;
		const GpuScope scope(cmd, "Bloom and tone mapping");
		finalCompositor->Composite(cmd, *mViewportFramebuffer, 1.0f, bloom);
	}

	void Application::UpdateExposureAdaptation(const float deltaTime)
	{
		// Auto exposure eases over about this long (s), within these limits
		constexpr float ADAPTATION_TIME = 0.6f;
		constexpr float MIN_ADAPTATION = 0.4f, MAX_ADAPTATION = 20.0f;
		float target = 1.0f;
		const sRef<CelestrialBody>& focus = isTravelling ? travelBody : followBody;
		if (GetDisplaySettings().autoExposure && focus != nullptr &&
			focus != lightSource)
		{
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

	float Application::GetSkyLinesPresence() const
	{
		if (!showConstellations && skyGrid == SkyGrid::None)
			return 0.0f;
		const double parsecs = GetSunDistance() / PARSEC_IN_UNITS;
		const double t = std::clamp((parsecs - SKY_LINES_FADE_START) /
										(SKY_LINES_FADE_END - SKY_LINES_FADE_START),
									0.0, 1.0);
		return (float)(1.0 - t * t * (3.0 - 2.0 * t));
	}

	void Application::RenderSkyLines(DH::CommandList& cmd)
	{
		const float presence = GetSkyLinesPresence();
		if (presence <= 0.0f)
			return;
		const glm::mat4 rotation(glm::mat3(camera.GetViewMatrix()));
		skyLines->Render(cmd, projectionMatrix * rotation, skyGrid, presence,
						 showConstellations ? presence : 0.0f,
						 YearsSinceJ2000(solarSystem->GetTime()));
	}

	float Application::GetSolarSystemPresence() const
	{
		const double sunDistance = GetSunDistance() / Universe::AU_IN_UNITS;
		const double away = std::clamp((sunDistance - SUN_POINT_START) /
										   (SOLAR_SYSTEM_EXTENT - SUN_POINT_START),
									   0.0, 1.0);
		return (float)(1.0 - away * away * (3.0 - 2.0 * away));
	}

	void Application::UpdateOrbitLines()
	{
		using SV::Maths::Gravity::G;
		orbitLines.clear();
		if (!showOrbits)
			return;

		const glm::dvec3 eye =
			cameraOrigin + glm::dvec3(camera.GetActualPosition());
		// (Orbits fade by their size in points)
		const float pixelAngle = GetPointAngle(glm::radians(FOV));
		const float presence = GetSolarSystemPresence();
		auto Opacity = [&](const OrbitRenderer::Line& line, const float radius)
		{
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
		const sRef<CelestrialBody>& focus = isTravelling ? travelBody : followBody;
		std::string focusPlanet;
		for (const NamedBody& namedBody : namedBodies)
		{
			if (focus != nullptr && namedBody.body == focus)
				focusPlanet = namedBody.body->GetType() == CelestrialBodyType::Satellite ? "Earth"
							  : namedBody.parent.empty()                                 ? namedBody.name
																						 : namedBody.parent;
		}

		const CelestrialBody& sun = *lightSource;
		const double days = solarSystem->GetTime();
		const CelestrialBody* focusBody = nullptr;
		for (const NamedBody& namedBody : namedBodies)
		{
			const CelestrialBody& body = *namedBody.body;
			if (namedBody.body == lightSource || !namedBody.parent.empty() ||
				body.GetType() == CelestrialBodyType::Spacecraft ||
				body.GetType() == CelestrialBodyType::Satellite)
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
		for (const NamedBody& namedBody : namedBodies)
		{
			if (namedBody.parent != focusPlanet ||
				namedBody.body->GetType() != CelestrialBodyType::Moon)
				continue;
			const auto& moon = static_cast<const Moon&>(*namedBody.body);
			const Universe::MoonData& data = moon.GetData();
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

		// About Earth, its satellites' orbits (the one followed or gone to brightest)
		if (focusPlanet != "Earth" || !showSatellites)
			return;
		for (const NamedBody& namedBody : namedBodies)
		{
			if (namedBody.body->GetType() != CelestrialBodyType::Satellite ||
				!IsBodyShown(*namedBody.body))
				continue;
			const auto& satellite = static_cast<const Satellite&>(*namedBody.body);
			const std::optional<OrbitEllipse> ellipse =
				OsculatingEllipse(satellite.GetEarthOffset(), satellite.GetEarthVelocity(),
								  G * focusBody->GetMass());
			if (!ellipse)
				continue;
			OrbitRenderer::Line line;
			line.body = satellite.GetPosition();
			line.ellipse = *ellipse;
			line.colour = SATELLITE_ORBIT_COLOUR;
			const bool focused = namedBody.body == focus;
			line.opacity = (focused ? MOON_ORBIT_OPACITY : SATELLITE_ORBIT_OPACITY) *
						   Opacity(line, satellite.GetScale().x);
			orbitLines.push_back(line);
		}
	}

	void Application::RenderGrid(DH::CommandList& cmd)
	{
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
		for (const auto& [spacing, opacity] :
			 { std::pair{ fineSpacing, fineOpacity },
			   std::pair{ 10.0 * fineSpacing, gridOpacity } })
		{
			const double halfSize = 0.5 * GRID_LINES * spacing;
			const glm::dvec3 corner(
				std::floor(centre.x / spacing) * spacing - halfSize, 0.0,
				std::floor(centre.z / spacing) * spacing - halfSize);
			const glm::mat4 transform =
				glm::translate(glm::vec3(corner - cameraOrigin)) *
				glm::scale(glm::vec3((float)(GRID_LINES * spacing)));
			cmd.PushConstants(GridPushConstants{
				transform,
				glm::vec4((float)(GRID_FADE_SPACINGS * spacing), LineOpacity(opacity),
						  0.0f, 0.0f) });
			gridMesh->Draw(cmd);
		}
	}

	void Application::SetDate(const double daysSinceJ2000)
	{
		const double days = std::clamp(daysSinceJ2000, Universe::FIRST_VALID_DAY,
									   Universe::LAST_VALID_DAY);
		std::vector<Universe::SolarSystemBody> bodies;
		bodies.reserve(namedBodies.size());
		for (const NamedBody& namedBody : namedBodies)
			bodies.push_back({ namedBody.name, namedBody.body, namedBody.parent });
		Universe::SetSolarSystemDate(*solarSystem, bodies, days);
	}

	void Application::LogLoadTime(const char* what) const
	{
		const double seconds = std::chrono::duration<double>(
								   std::chrono::steady_clock::now() - loadStartTime)
								   .count();
		std::printf("[SV] %s: %.2f s after starting\n", what, seconds);
	}

	void Application::DrawSplashScreen()
	{
		// Progress through the loading steps, the textures taking the most time
		float progress = 0.0f;
		std::string status;
		switch (loadStage)
		{
			case LoadStage::Start:
			case LoadStage::CreateScene:
				status = "Creating the solar system";
				break;
			case LoadStage::Precompute:
				progress = 0.15f;
				status = "Precomputing atmospheres";
				break;
			case LoadStage::LoadTextures:
			{
				const PlanetRenderer::MapLoadProgress maps =
					planetRenderer->GetMapLoadProgress();
				const float fraction =
					maps.total > 0 ? (float)maps.loaded / (float)maps.total : 1.0f;
				progress = 0.4f + 0.6f * fraction;
				status = "Loading textures (" + std::to_string(maps.loaded) + " of " +
						 std::to_string(maps.total) + ")";
				if ((maps.loaded == maps.total &&
					 splashScreen->GetAge() >= MIN_SPLASH_SECONDS) ||
					splashScreen->GetAge() >= MAX_SPLASH_SECONDS)
				{
					splashScreen->Dismiss();
					loadStage = LoadStage::Loaded;
					LogLoadTime(maps.loaded == maps.total ? "Loaded the textures" : "Stopped waiting for the textures");
					// Most pipelines have been made by now: kept however this run ends
					if (!DH::GPUContext::GetPipelineCacheDirectory().empty())
					{
						DH::GPUContext* gpu = DH::GPUContext::Get();
						const DH::PipelineCacheStats& stats = gpu->GetPipelineCacheStats();
						// (Not every driver has a cache, or says what came from it)
						if (stats.compiled + stats.loaded > 0)
							std::cout << "[SV] Pipelines: " << stats.compiled << " compiled, " << stats.loaded
									  << " loaded from the cache\n";
						if (gpu->SavePipelineCache())
							LogLoadTime("Saved the compiled pipelines");
					}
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

	void Application::SetOccluders(FrameUniforms& frame) const
	{
		// By apparent size from the camera's centre
		const glm::vec3 centre = camera.GetCentrePosition();
		std::vector<std::pair<float, const CelestrialBody*>> candidates;
		for (const sRef<CelestrialBody>& body : solarSystem->GetBodies())
		{
			if (body->GetType() == CelestrialBodyType::Star)
				continue;
			const float radius = body->GetScale().x;
			const float distance =
				std::max(glm::distance(body->GetTranslation(), centre), radius);
			candidates.push_back({ radius / distance, body.get() });
		}
		const size_t count = std::min<size_t>(candidates.size(), MAX_OCCLUDERS);
		std::partial_sort(
			candidates.begin(), candidates.begin() + count, candidates.end(),
			[](const auto& a, const auto& b)
			{ return a.first > b.first; });

		frame.occluderCount = glm::vec4((float)count, 0.0f, 0.0f, 0.0f);
		for (size_t i = 0; i < count; i++)
		{
			const CelestrialBody& body = *candidates[i].second;
			// Earth's atmosphere reddens its umbra (the only one thick enough to light
			// a moon in its shadow)
			const bool reddens = body.GetType() == CelestrialBodyType::Planet &&
								 dynamic_cast<const Earth*>(&body) != nullptr;
			frame.occluders[i] =
				glm::vec4(body.GetTranslation(),
						  reddens ? -body.GetScale().x : body.GetScale().x);
		}
	}

	CompactObjectRenderer& Application::GetCompactObjectRenderer() const
	{
		return sceneMode == SceneMode::Pulsar ? *pulsarRenderer : *blackHoleRenderer;
	}

	float Application::GetPixelAngle(const float fieldOfView) const
	{
		return 2.0f * std::tan(glm::radians(fieldOfView) * 0.5f) /
			   (float)std::max<size_t>(mViewportFramebuffer->GetHeight(), 1);
	}

	float Application::GetPointAngle(const float fieldOfView) const
	{
		return 2.0f * std::tan(fieldOfView * 0.5f) / std::max(GetViewportSize().y, 1.0f);
	}

	double Application::GetSunDistance() const
	{
		return glm::distance(cameraOrigin + glm::dvec3(camera.GetActualPosition()),
							 lightSource->GetPosition());
	}

	bool Application::IsSolarSystemShown() const
	{
		// (Always, without the universe around it)
		return !(showUniverse && universeRenderer != nullptr) ||
			   GetSunDistance() < SOLAR_SYSTEM_EXTENT * Universe::AU_IN_UNITS;
	}

	void Application::MoveLandmarks()
	{
		if (catalogue == nullptr)
			return;
		const double years = YearsSinceJ2000(solarSystem->GetTime());
		if (std::abs(years - landmarkYears) < UniverseRenderer::STAR_MOTION_STEP)
			return;
		landmarkYears = years;
		for (CatalogueLandmark& landmark : catalogue->landmarks)
			landmark.position =
				landmark.basePosition + glm::dvec3(landmark.velocity) * years;
	}

	void Application::RenderUniverse(DH::CommandList& cmd, const double deltaTime)
	{
		universeTime += deltaTime;
		MoveLandmarks();
		// (A debug hook: once its system is reached and its planets are placed)
		if (const std::optional<int> index = GetDebugHooks().exoplanet; index && !exoplanetHookDone && !isTravelling)
		{
			if (const ExoplanetRenderer* exoplanets = universeRenderer->GetExoplanets(); exoplanets != nullptr)
			{
				const std::vector<ExoplanetRenderer::Label> planets = exoplanets->GetLabels();
				if (*index >= 0 && (size_t)*index < planets.size())
				{
					MoveTo(lightSource->GetPosition() + planets[(size_t)*index].position * PARSEC_IN_UNITS,
						   (float)(3.2 * planets[(size_t)*index].radius * Universe::AU_IN_UNITS));
					exoplanetHookDone = true;
					std::cout << "Going on to " << planets[(size_t)*index].name << ", " << planets[(size_t)*index].radius << " AU in radius" << std::endl;
				}
			}
		}
		// In parsecs from the Sun
		UniverseView& view = universeView;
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
		universeRenderer->Render(cmd, GetSceneTarget(), view);
	}

	void Application::GoToLandmark(const CatalogueLandmark& landmark)
	{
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

	glm::dvec3 Application::GetUniverseCentre() const
	{
		const glm::dvec3 centre = cameraOrigin + glm::dvec3(camera.GetCentrePosition());
		if (universeAnchor.has_value())
			return *universeAnchor + (centre - universeAnchorOrigin) / PARSEC_IN_UNITS;
		return (centre - lightSource->GetPosition()) / PARSEC_IN_UNITS;
	}

	bool Application::OnMouseMove(DH::MouseMoveEvent& e)
	{
		GraphicsApp::OnMouseMove(e);

		if (mIsViewportFocused && mMouseButtonDown != DH::MouseButton::None)
		{
			const ImGuiIO& io = ImGui::GetIO();
			const glm::vec2 delta =
				mDeltaMousePos /
				glm::vec2((float)mWindow->GetWidth(), (float)mWindow->GetHeight());

			// Shift + drag zooms (dragging down zooms out). Camera3D's own Shift zoom
			// moves the distance at a fixed speed with momentum, which crawls across
			// the solar system, leaps past bodies up close and can zoom through them,
			// so the zoom is applied here instead: exponentially (like scrolling) and
			// within the zoom limits.
			if (io.KeyShift)
			{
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

	void Application::ZoomBy(const float amount)
	{
		// Exponential, so each step covers the same fraction of the distance at any
		// zoom
		const float factor = std::exp(-amount);
		if (isTravelling)
			travelZoom = std::clamp(travelZoom * factor, GetMinZoom(), GetMaxZoom());
		camera.SetZoom(
			std::clamp(camera.GetZoom() * factor, GetMinZoom(), GetMaxZoom()));
	}

	bool Application::OnMouseScroll(DH::MouseScrollEvent& e)
	{
		// GraphicsApp's scroll speed is derived from the time between events, which
		// explodes with the rapid stream of small events a trackpad sends, so the raw
		// offsets are used instead
		if (!isViewportHovered)
			return false;

		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 offset(e.GetXOffset(), e.GetYOffset());

		if (!Trackpad::LastScrollWasPrecise())
		{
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
		else if (io.KeyShift)
		{
			StopFollowing();
			camera.UpdateMovement(delta, DH::MouseButton::Right);
		}
		else
			camera.UpdateMovement(delta * TRACKPAD_ORBIT_SCALE, DH::MouseButton::Left);
		return true;
	}
} // namespace SV
