#include "EditorUI.h"
#include "ScriptRuntime.h"
#include "ColorGradingControls.h"
#include "UIFonts.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <backends/imgui_impl_glfw.h>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace Bellwether
{

	template <size_t Size> static void CopyText(std::array<char, Size>& output, const std::string& value)
	{
		output.fill(0);
		std::memcpy(output.data(), value.data(), std::min(value.size(), Size - 1));
	}

	static Json Vector(const glm::vec3& value)
	{
		return Json::array({value.x, value.y, value.z});
	}

	static std::string GetCurrentTimestamp()
	{
		auto now = std::chrono::system_clock::now();
		auto inTimeT = std::chrono::system_clock::to_time_t(now);
		std::stringstream stream;
		struct tm timeInfo{};
#if defined(_WIN32)
		localtime_s(&timeInfo, &inTimeT);
#else
		localtime_r(&inTimeT, &timeInfo);
#endif
		stream << std::put_time(&timeInfo, "%H:%M:%S");
		return stream.str();
	}

	static bool DrawVec3Control(const char* label, glm::vec3& values, float resetValue = 0.f, float speed = .05f,
								const char* format = "%.2f")
	{
		ImGui::PushID(label);
		ImGui::TextUnformatted(label);
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::DragFloat3("##Vector", &values.x, speed, 0, 0, format);
		if (ImGui::BeginPopupContextItem("ResetVector"))
		{
			if (ImGui::MenuItem("Reset vector"))
			{
				values = glm::vec3(resetValue);
				changed = true;
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
		return changed;
	}

	EditorUI::EditorUI(GLFWwindow* window, nvrhi::IDevice* device, const std::filesystem::path& assetRoot,
					   EditorDocument::Preview preview, SettingsPreview settingsPreview, StatsQuery statsQuery,
					   const std::string& deviceName, WorldLoader worldLoader)
		: m_Document(assetRoot, preview), m_Window(window), m_SettingsPreview(std::move(settingsPreview)),
		  m_ScenePreview(std::move(preview)), m_StatsQuery(std::move(statsQuery)),
		  m_DeviceName(deviceName.empty() ? "Vulkan Physical Device" : deviceName),
		  m_BrowserDirectory(m_Document.GetAssetRoot()), m_LastFrameTime(std::chrono::steady_clock::now()),
		  m_WorldLoader(std::move(worldLoader))
	{
		if (!window || !device || ImGui::GetCurrentContext())
			throw std::invalid_argument("Editor UI requires a window, device and no existing ImGui context");

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		try
		{
			auto& io = ImGui::GetIO();
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
			io.IniFilename = nullptr;
			io.LogFilename = nullptr;

			LoadUIFont();

			ApplyTheme();

			if (!ImGui_ImplGlfw_InitForVulkan(window, true))
				throw std::runtime_error("Cannot initialize editor GLFW input");
			m_Renderer = std::make_unique<UIRenderer>(device);

			SyncRenderSettingsFromScene();
			Log(LogEntry::Level::Info, "Bellwether Engine Editor initialized");
			Log(LogEntry::Level::Info, "Device: " + m_DeviceName);
			Log(LogEntry::Level::Info, "Asset root: " + m_Document.GetAssetRoot().string());
		}
		catch (...)
		{
			if (ImGui::GetIO().BackendPlatformUserData)
				ImGui_ImplGlfw_Shutdown();
			ImGui::DestroyContext();
			throw;
		}
	}

	EditorUI::~EditorUI()
	{
		m_SimulationRuntime.reset();
		m_Renderer.reset();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
	}

	void EditorUI::ApplyTheme()
	{
		auto& style = ImGui::GetStyle();
		style.WindowPadding = {10, 10};
		style.FramePadding = {8, 5};
		style.CellPadding = {6, 4};
		style.ItemSpacing = {8, 6};
		style.ItemInnerSpacing = {6, 6};
		style.TouchExtraPadding = {0, 0};
		style.IndentSpacing = 18.0f;
		style.ScrollbarSize = 13.0f;
		style.GrabMinSize = 10.0f;

		style.WindowBorderSize = 1.0f;
		style.ChildBorderSize = 1.0f;
		style.PopupBorderSize = 1.0f;
		style.FrameBorderSize = 1.0f;
		style.TabBorderSize = 0.0f;

		style.WindowRounding = 4.0f;
		style.ChildRounding = 4.0f;
		style.FrameRounding = 3.0f;
		style.PopupRounding = 4.0f;
		style.ScrollbarRounding = 6.0f;
		style.GrabRounding = 3.0f;
		style.TabRounding = 4.0f;

		auto* colors = style.Colors;
		colors[ImGuiCol_Text] = ImVec4(0.92f, 0.94f, 0.96f, 1.00f);
		colors[ImGuiCol_TextDisabled] = ImVec4(0.48f, 0.54f, 0.60f, 1.00f);
		colors[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.11f, 0.13f, 0.98f);
		colors[ImGuiCol_ChildBg] = ImVec4(0.07f, 0.08f, 0.10f, 0.95f);
		colors[ImGuiCol_PopupBg] = ImVec4(0.11f, 0.13f, 0.16f, 0.99f);
		colors[ImGuiCol_Border] = ImVec4(0.20f, 0.23f, 0.28f, 0.85f);
		colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
		colors[ImGuiCol_FrameBg] = ImVec4(0.14f, 0.17f, 0.20f, 1.00f);
		colors[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.24f, 0.29f, 1.00f);
		colors[ImGuiCol_FrameBgActive] = ImVec4(0.25f, 0.30f, 0.36f, 1.00f);
		colors[ImGuiCol_TitleBg] = ImVec4(0.08f, 0.10f, 0.12f, 1.00f);
		colors[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.15f, 0.18f, 1.00f);
		colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.06f, 0.07f, 0.09f, 0.75f);
		colors[ImGuiCol_MenuBarBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.00f);
		colors[ImGuiCol_ScrollbarBg] = ImVec4(0.08f, 0.09f, 0.11f, 0.60f);
		colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.22f, 0.26f, 0.31f, 1.00f);
		colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.30f, 0.35f, 0.42f, 1.00f);
		colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.38f, 0.45f, 0.53f, 1.00f);
		colors[ImGuiCol_CheckMark] = ImVec4(0.90f, 0.70f, 0.25f, 1.00f);
		colors[ImGuiCol_SliderGrab] = ImVec4(0.85f, 0.65f, 0.20f, 1.00f);
		colors[ImGuiCol_SliderGrabActive] = ImVec4(0.98f, 0.78f, 0.30f, 1.00f);
		colors[ImGuiCol_Button] = ImVec4(0.18f, 0.22f, 0.27f, 1.00f);
		colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.32f, 0.39f, 1.00f);
		colors[ImGuiCol_ButtonActive] = ImVec4(0.33f, 0.41f, 0.50f, 1.00f);
		colors[ImGuiCol_Header] = ImVec4(0.18f, 0.23f, 0.28f, 1.00f);
		colors[ImGuiCol_HeaderHovered] = ImVec4(0.25f, 0.32f, 0.39f, 1.00f);
		colors[ImGuiCol_HeaderActive] = ImVec4(0.30f, 0.39f, 0.47f, 1.00f);
		colors[ImGuiCol_Separator] = ImVec4(0.20f, 0.23f, 0.28f, 0.90f);
		colors[ImGuiCol_SeparatorHovered] = ImVec4(0.35f, 0.42f, 0.50f, 1.00f);
		colors[ImGuiCol_SeparatorActive] = ImVec4(0.90f, 0.70f, 0.25f, 1.00f);
		colors[ImGuiCol_ResizeGrip] = ImVec4(0.20f, 0.23f, 0.28f, 0.50f);
		colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.35f, 0.42f, 0.50f, 0.75f);
		colors[ImGuiCol_ResizeGripActive] = ImVec4(0.90f, 0.70f, 0.25f, 1.00f);
		colors[ImGuiCol_Tab] = ImVec4(0.11f, 0.13f, 0.16f, 1.00f);
		colors[ImGuiCol_TabHovered] = ImVec4(0.22f, 0.27f, 0.33f, 1.00f);
		colors[ImGuiCol_TabSelected] = ImVec4(0.18f, 0.22f, 0.27f, 1.00f);
		colors[ImGuiCol_TabDimmed] = ImVec4(0.09f, 0.11f, 0.13f, 1.00f);
		colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.14f, 0.17f, 0.21f, 1.00f);
		colors[ImGuiCol_DockingPreview] = ImVec4(0.85f, 0.65f, 0.20f, 0.35f);
		colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.05f, 0.06f, 0.08f, 1.00f);
		colors[ImGuiCol_PlotLines] = ImVec4(0.85f, 0.65f, 0.20f, 1.00f);
		colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.98f, 0.78f, 0.30f, 1.00f);
		colors[ImGuiCol_PlotHistogram] = ImVec4(0.22f, 0.60f, 0.40f, 1.00f);
		colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.30f, 0.75f, 0.50f, 1.00f);
		colors[ImGuiCol_TableHeaderBg] = ImVec4(0.13f, 0.16f, 0.19f, 1.00f);
		colors[ImGuiCol_TableBorderStrong] = ImVec4(0.24f, 0.28f, 0.34f, 1.00f);
		colors[ImGuiCol_TableBorderLight] = ImVec4(0.18f, 0.21f, 0.25f, 1.00f);
		colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
		colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
		colors[ImGuiCol_TextSelectedBg] = ImVec4(0.22f, 0.45f, 0.75f, 0.45f);
		colors[ImGuiCol_DragDropTarget] = ImVec4(0.90f, 0.70f, 0.25f, 0.90f);
		colors[ImGuiCol_NavHighlight] = ImVec4(0.90f, 0.70f, 0.25f, 1.00f);
	}

	EditorDocument& EditorUI::GetDocument()
	{
		return m_Document;
	}
	EntityID EditorUI::GetSelection() const
	{
		return m_Selected;
	}
	bool EditorUI::IsCloseApproved() const
	{
		return m_CloseApproved;
	}
	void EditorUI::RequestClose()
	{
		RequestAction("Quit");
	}
	void EditorUI::SetError(const std::string& message)
	{
		m_Error = message;
	}
	size_t EditorUI::GetVertexCount() const
	{
		return m_Renderer ? m_Renderer->GetVertexCount() : 0;
	}
	size_t EditorUI::GetDrawCount() const
	{
		return m_Renderer ? m_Renderer->GetDrawCount() : 0;
	}
	bool EditorUI::IsSimulating() const
	{
		return m_IsSimulating;
	}

	void EditorUI::Log(LogEntry::Level level, const std::string& message)
	{
		LogEntry entry{level, message, GetCurrentTimestamp()};
		m_Logs.push_back(std::move(entry));
		if (m_Logs.size() > s_MaxLogs)
			m_Logs.pop_front();
	}

	void EditorUI::Try(const std::function<void()>& action)
	{
		try
		{
			action();
			m_Error.clear();
		}
		catch (const std::exception& exception)
		{
			m_Error = exception.what();
			Log(LogEntry::Level::Error, m_Error);
		}
	}

	void EditorUI::RecordWidget(const std::string& name)
	{
		auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
		m_WidgetBounds[name] = {minimum.x, minimum.y, maximum.x, maximum.y};
	}

	std::array<float, 4> EditorUI::GetWidgetBounds(const std::string& name) const
	{
		auto found = m_WidgetBounds.find(name);
		if (found == m_WidgetBounds.end())
			throw std::out_of_range("Editor widget is unavailable: " + name);
		return found->second;
	}

	void EditorUI::SyncRenderSettingsFromScene()
	{
		m_RenderSettings = m_Document.GetScene().GetRenderSettings();
		auto dir = glm::normalize(m_RenderSettings.SunDirection);
		m_SunElevationDeg = glm::degrees(std::asin(std::clamp(dir.y, 0.02f, 0.999f)));
		float horizontalLength = std::sqrt(dir.x * dir.x + dir.z * dir.z);
		if (horizontalLength > 1e-4f)
		{
			float azimuth = glm::degrees(std::atan2(dir.x, -dir.z));
			if (azimuth < 0.0f)
				azimuth += 360.0f;
			m_SunAzimuthDeg = azimuth;
		}

		float maxRadiance =
			std::max({m_RenderSettings.SunRadiance.r, m_RenderSettings.SunRadiance.g, m_RenderSettings.SunRadiance.b});
		if (maxRadiance > 1e-4f)
		{
			m_SunIntensity = maxRadiance;
			m_SunColor = m_RenderSettings.SunRadiance / maxRadiance;
		}
		else
		{
			m_SunIntensity = 0.0f;
			m_SunColor = glm::vec3(1.0f);
		}

		if (m_SettingsPreview)
			m_SettingsPreview(m_RenderSettings);
	}

	void EditorUI::Select(EntityID id)
	{
		m_Selected = m_Document.GetScene().Exists(id) ? id : 0;
		if (!m_Selected)
			return;
		const auto& entity = m_Document.GetScene().GetEntity(m_Selected);
		CopyText(m_Name, entity.Name);
		CopyText(m_Model, entity.ModelAsset);
		m_Position = entity.Transform.Translation;
		m_Rotation = glm::degrees(entity.Transform.Rotation);
		m_Scale = entity.Transform.Scale;
	}

	void EditorUI::ApplyDraft()
	{
		if (!m_Selected || !m_Document.GetScene().Exists(m_Selected))
			return;
		m_Document.Apply(Json::array({{{"Operation", "Rename"}, {"ID", m_Selected}, {"Name", m_Name.data()}},
									  {{"Operation", "SetTransform"},
									   {"ID", m_Selected},
									   {"Transform",
										{{"Translation", Vector(m_Position)},
										 {"Rotation", Vector(glm::radians(m_Rotation))},
										 {"Scale", Vector(m_Scale)}}}},
									  {{"Operation", "SetModel"}, {"ID", m_Selected}, {"Asset", m_Model.data()}}}));
		Select(m_Selected);
		m_Status = "Entity updated: " + std::string(m_Name.data());
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::ApplyRendererSettings(const RenderSettings& settings)
	{
		m_Document.Apply(Json::array({{{"Operation", "SetRendererSettings"}, {"Settings", settings.Serialize()}}}));
		SyncRenderSettingsFromScene();
		m_Status = "Render settings updated";
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::OpenScene(const std::filesystem::path& path)
	{
		m_Document.Open(path);
		Select(0);
		m_BrowserDirectory = m_Document.GetAssetRoot();
		SyncRenderSettingsFromScene();
		m_Status = "Opened scene: " + path.filename().string();
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::FocusSelection()
	{
		if (!m_Selected || !m_Document.GetScene().Exists(m_Selected))
			return;
		auto entity = m_Document.GetScene().GetEntity(m_Selected);
		m_RenderSettings.CameraTarget = entity.Transform.Translation;
		if (m_SettingsPreview)
			m_SettingsPreview(m_RenderSettings);
		ApplyRendererSettings(m_RenderSettings);
		m_Status = "Camera focused on " + entity.Name;
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::DuplicateSelection()
	{
		if (!m_Selected || !m_Document.GetScene().Exists(m_Selected))
			return;
		auto source = m_Document.GetScene().GetEntity(m_Selected);
		if (!source.Script.empty())
			throw std::logic_error("Duplicating script attachments needs a shared scene command; duplicate is "
								   "unavailable for this entity");
		auto newId = m_Document.GetScene().Serialize().at("NextID").get<EntityID>();
		auto position = source.Transform.Translation + glm::vec3(1, 0, 1);
		Json batch = Json::array({{{"Operation", "Create"}, {"Name", source.Name + " (Copy)"}},
								  {{"Operation", "SetTransform"},
								   {"ID", newId},
								   {"Transform",
									{{"Translation", Vector(position)},
									 {"Rotation", Vector(source.Transform.Rotation)},
									 {"Scale", Vector(source.Transform.Scale)}}}},
								  {{"Operation", "SetModel"}, {"ID", newId}, {"Asset", source.ModelAsset}}});
		m_Document.Apply(batch);
		Select(newId);
		m_Status = "Duplicated entity #" + std::to_string(newId);
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::DeleteSelection()
	{
		if (!m_Selected || !m_Document.GetScene().Exists(m_Selected))
			return;
		auto id = m_Selected;
		m_Document.Apply(Json::array({{{"Operation", "Destroy"}, {"ID", id}}}));
		Select(0);
		m_Status = "Deleted entity #" + std::to_string(id);
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::StartSimulation()
	{
		if (m_IsSimulating)
			return;
		m_SimulationScene = m_Document.GetScene();
		auto runtime = std::make_unique<ScriptRuntime>(m_SimulationScene);
		std::string source;
		for (auto id : m_SimulationScene.GetEntities())
		{
			const auto& script = m_SimulationScene.GetEntity(id).Script;
			if (script.empty())
				continue;
			if (!source.empty())
				throw std::logic_error(
					"Script preview supports one scene script; per-entity Lua lifecycles are pending");
			auto root = std::filesystem::weakly_canonical(m_Document.GetAssetRoot());
			auto path = std::filesystem::weakly_canonical(root / script);
			if (std::mismatch(root.begin(), root.end(), path.begin(), path.end()).first != root.end())
				throw std::invalid_argument("Script path leaves the scene asset folder");
			std::ifstream input(path, std::ios::binary | std::ios::ate);
			if (!input || input.tellg() < 0 || input.tellg() > 1024 * 1024)
				throw std::runtime_error("Cannot read preview script (maximum 1 MiB): " + path.string());
			source.resize(static_cast<size_t>(input.tellg()));
			input.seekg(0);
			input.read(source.data(), static_cast<std::streamsize>(source.size()));
			if (!input)
				throw std::runtime_error("Cannot read preview script: " + path.string());
		}
		std::string error;
		if (!source.empty() && !runtime->Execute(source, error))
			throw std::runtime_error(error);
		if (m_ScenePreview)
			m_ScenePreview(m_SimulationScene, m_Document.GetAssetRoot());
		m_SimulationRuntime = std::move(runtime);
		m_IsSimulating = true;
		m_Status = "Script preview running; authoring is paused";
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::StopSimulation()
	{
		if (!m_IsSimulating)
			return;
		if (m_ScenePreview)
			m_ScenePreview(m_Document.GetScene(), m_Document.GetAssetRoot());
		m_SimulationRuntime.reset();
		m_IsSimulating = false;
		m_Status = "Script preview stopped; scene unchanged";
		Log(LogEntry::Level::Info, m_Status);
	}

	void EditorUI::RequestAction(const std::string& action)
	{
		if (m_IsSimulating)
			StopSimulation();
		if (m_Document.IsDirty())
		{
			m_PendingAction = action;
			m_ConfirmDiscard = true;
		}
		else
		{
			PerformAction(action);
		}
	}

	void EditorUI::PerformAction(const std::string& action)
	{
		if (action == "New")
		{
			m_Document.New();
			Select(0);
			SyncRenderSettingsFromScene();
			m_Status = "Created new scene";
			Log(LogEntry::Level::Info, m_Status);
		}
		else if (action == "Open")
		{
			m_OpenDialog = true;
			CopyText(m_Path, m_Document.GetAssetRoot().generic_string() + "/");
		}
		else if (action == "Quit")
		{
			m_CloseApproved = true;
		}
	}

	void EditorUI::DrawMenu()
	{
		if (!ImGui::BeginMainMenuBar())
			return;

		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 0.70f, 0.25f, 1.0f));
		ImGui::TextUnformatted("BELLWETHER");
		ImGui::PopStyleColor();

		ImGui::Separator();

		if (ImGui::BeginMenu("Scene"))
		{
			if (ImGui::MenuItem("New Scene", "Ctrl+N"))
				Try([&] { RequestAction("New"); });
			if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
				Try([&] { RequestAction("Open"); });
			if (ImGui::MenuItem("Save Scene", "Ctrl+S"))
				Try(
					[&]
					{
						if (m_Document.GetPath().empty())
						{
							m_SaveDialog = true;
							CopyText(m_Path, (m_Document.GetAssetRoot() / "Untitled.bwscene").generic_string());
						}
						else
						{
							m_Document.Save(m_Document.GetPath());
							m_Status = "Scene saved: " + m_Document.GetPath().filename().string();
							Log(LogEntry::Level::Info, m_Status);
						}
					});
			if (ImGui::MenuItem("Save Scene As..."))
			{
				m_SaveDialog = true;
				CopyText(m_Path, m_Document.GetPath().generic_string());
			}

			ImGui::Separator();

			if (std::filesystem::exists("Scenes/FeatureTest.bwscene"))
			{
				if (ImGui::MenuItem("Load Feature Test Scene"))
					Try([&] { OpenScene("Scenes/FeatureTest.bwscene"); });
			}

			ImGui::Separator();
			if (ImGui::MenuItem("Quit", "Ctrl+Q"))
				Try([&] { RequestAction("Quit"); });
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Game World"))
		{
			bool hasWorldData = std::filesystem::exists("Cache/Bellwether/world.json") ||
								std::filesystem::exists("../Cache/Bellwether/world.json");
			if (ImGui::MenuItem("Load Game World (Cache/Bellwether)", "F5", false, hasWorldData))
			{
				Try(
					[&]
					{
						std::filesystem::path worldPath = std::filesystem::exists("Cache/Bellwether/world.json")
															  ? "Cache/Bellwether"
															  : "../Cache/Bellwether";
						if (m_WorldLoader)
						{
							m_WorldLoader(worldPath);
							m_Status = "Loaded game world: " + worldPath.string();
							Log(LogEntry::Level::Info, m_Status);
						}
					});
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Reset to Feature Test Scene"))
			{
				Try(
					[&]
					{
						if (std::filesystem::exists("Scenes/FeatureTest.bwscene"))
							OpenScene("Scenes/FeatureTest.bwscene");
					});
			}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Edit", !m_IsSimulating))
		{
			if (ImGui::MenuItem("Undo", "Ctrl+Z", false, m_Document.CanUndo()))
				Try(
					[&]
					{
						m_Document.Undo();
						Select(m_Selected);
						SyncRenderSettingsFromScene();
						m_Status = "Action undone";
						Log(LogEntry::Level::Info, m_Status);
					});
			if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_Document.CanRedo()))
				Try(
					[&]
					{
						m_Document.Redo();
						Select(m_Selected);
						SyncRenderSettingsFromScene();
						m_Status = "Action redone";
						Log(LogEntry::Level::Info, m_Status);
					});

			ImGui::Separator();

			if (ImGui::MenuItem("Duplicate Selected", "Ctrl+D", false, m_Selected != 0))
				Try([&] { DuplicateSelection(); });
			if (ImGui::MenuItem("Delete Selected", "Del", false, m_Selected != 0))
				Try([&] { DeleteSelection(); });
			if (ImGui::MenuItem("Focus Camera on Selected", "F", false, m_Selected != 0))
				Try([&] { FocusSelection(); });
			if (ImGui::MenuItem("Deselect", "Esc", false, m_Selected != 0))
				Select(0);

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Entity", !m_IsSimulating))
		{
			if (ImGui::MenuItem("Create Empty Entity"))
				Try(
					[&]
					{
						m_Document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "New Entity"}}}));
						Select(m_Document.GetScene().GetEntities().back());
						m_Status = "Entity created";
						Log(LogEntry::Level::Info, m_Status);
					});

			if (ImGui::MenuItem("Create Model Entity..."))
				Try(
					[&]
					{
						m_Document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "Model Entity"}}}));
						auto id = m_Document.GetScene().GetEntities().back();
						Select(id);
						m_Status = "Model entity created; assign a model in Inspector";
						Log(LogEntry::Level::Info, m_Status);
					});

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("View"))
		{
			ImGui::MenuItem("Hierarchy", nullptr, &m_ShowHierarchy);
			ImGui::MenuItem("Inspector", nullptr, &m_ShowInspector);
			ImGui::MenuItem("Asset Browser", nullptr, &m_ShowAssets);
			ImGui::MenuItem("Scene & Lighting Settings", nullptr, &m_ShowSettings);
			ImGui::MenuItem("Console & Logs", nullptr, &m_ShowConsole);
			ImGui::MenuItem("Performance & Stats", nullptr, &m_ShowPerformance);
			ImGui::MenuItem("Viewport HUD Overlay", nullptr, &m_ShowViewportOverlay);

			ImGui::Separator();
			if (ImGui::MenuItem("Reset Layout"))
				m_InitialLayout = true;

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Help"))
		{
			if (ImGui::MenuItem("Keyboard Shortcuts"))
				m_ShowShortcutsDialog = true;
			if (ImGui::MenuItem("About Bellwether Engine"))
				m_ShowAboutDialog = true;
			ImGui::EndMenu();
		}

		ImGui::Separator();

		// Scene title and dirty state
		auto name = m_Document.GetPath().empty() ? std::string("Untitled") : m_Document.GetPath().filename().string();
		ImGui::Text("%s%s", name.c_str(), m_Document.IsDirty() ? " *" : "");

		// Right side stats badge
		float rightOffset = 180.0f;
		if (ImGui::GetContentRegionAvail().x > rightOffset + 20)
		{
			ImGui::SameLine(ImGui::GetWindowWidth() - rightOffset);
			ImVec4 fpsColor = m_FPS >= 60
								  ? ImVec4(0.2f, 0.8f, 0.3f, 1.0f)
								  : (m_FPS >= 30 ? ImVec4(0.9f, 0.7f, 0.2f, 1.0f) : ImVec4(0.9f, 0.2f, 0.2f, 1.0f));
			ImGui::TextColored(fpsColor, "%d FPS", m_FPS);
			ImGui::SameLine();
			ImGui::TextDisabled("| %.1f ms", m_FrameTimeMs);
		}

		ImGui::EndMainMenuBar();
	}

	void EditorUI::DrawToolbar()
	{
		ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x, viewport->WorkPos.y));
		ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, 34.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 4));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

		if (ImGui::Begin("##Toolbar", nullptr,
						 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove |
							 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar))
		{
			// Quick create button
			ImGui::BeginDisabled(m_IsSimulating);
			if (ImGui::Button("+ Entity"))
			{
				Try(
					[&]
					{
						m_Document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "Entity"}}}));
						Select(m_Document.GetScene().GetEntities().back());
						m_Status = "Entity created";
					});
			}
			RecordWidget("Create");

			ImGui::SameLine();
			if (ImGui::Button("Save"))
			{
				Try(
					[&]
					{
						if (m_Document.GetPath().empty())
						{
							m_SaveDialog = true;
							CopyText(m_Path, (m_Document.GetAssetRoot() / "Untitled.bwscene").generic_string());
						}
						else
						{
							m_Document.Save(m_Document.GetPath());
							m_Status = "Scene saved";
						}
					});
			}

			ImGui::SameLine();
			ImGui::BeginDisabled(m_Selected == 0);
			if (ImGui::Button("Focus (F)"))
				Try([&] { FocusSelection(); });
			ImGui::EndDisabled();

			ImGui::SameLine();
			ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
			ImGui::SameLine();

			ImGui::EndDisabled();
			// Simulation controls
			if (!m_IsSimulating)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.25f, 1.0f));
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.70f, 0.35f, 1.0f));
				if (ImGui::Button("Script preview"))
					Try([&] { StartSimulation(); });
				ImGui::PopStyleColor(2);
			}
			else
			{
				ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.22f, 0.25f, 1.0f));
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.30f, 0.32f, 1.0f));
				if (ImGui::Button("Stop preview"))
					Try([&] { StopSimulation(); });
				ImGui::PopStyleColor(2);

				ImGui::SameLine();
				ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f), "[Simulating]");
			}

			ImGui::SameLine();
			ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
			ImGui::SameLine();

			// Quick stats summary
			auto entityCount = m_Document.GetScene().GetEntities().size();
			if (ImGui::GetContentRegionAvail().x > 330.f)
				ImGui::TextDisabled("Entities: %zu | Draws: %zu | Camera: (%.1f, %.1f, %.1f)", entityCount,
									m_SceneDrawCount, m_RenderSettings.CameraTarget.x, m_RenderSettings.CameraTarget.y,
									m_RenderSettings.CameraTarget.z);
		}
		ImGui::End();
		ImGui::PopStyleVar(2);
	}

	void EditorUI::DrawHierarchy()
	{
		if (!m_ShowHierarchy)
			return;

		if (ImGui::Begin("Hierarchy", &m_ShowHierarchy))
		{
			// Search filter
			ImGui::SetNextItemWidth(-30.0f);
			ImGui::InputTextWithHint("##SearchHierarchy", "Search entities...", m_HierarchyFilter.data(),
									 m_HierarchyFilter.size());
			RecordWidget("SearchHierarchy");
			ImGui::SameLine();
			if (ImGui::Button("x##ClearSearch"))
				m_HierarchyFilter.fill(0);

			ImGui::Spacing();
			if (ImGui::Button("+ Create Entity", {-1, 0}))
			{
				Try(
					[&]
					{
						m_Document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "Entity"}}}));
						Select(m_Document.GetScene().GetEntities().back());
						m_Status = "Entity created";
					});
			}

			ImGui::Separator();
			auto entities = m_Document.GetScene().GetEntities();

			std::string filterStr(m_HierarchyFilter.data());
			std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(),
						   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

			ImGui::TextDisabled("%zu entities", entities.size());

			ImGui::BeginChild("EntityList", {0, 0}, false);
			if (entities.empty())
			{
				ImGui::TextWrapped("This scene is empty. Click '+ Create Entity' to begin.");
			}

			for (auto id : entities)
			{
				const auto& entity = m_Document.GetScene().GetEntity(id);

				if (!filterStr.empty())
				{
					std::string nameLower = entity.Name;
					std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(),
								   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
					std::string idStr = std::to_string(id);
					if (nameLower.find(filterStr) == std::string::npos && idStr.find(filterStr) == std::string::npos)
						continue;
				}

				std::string badge;
				if (!entity.ModelAsset.empty())
					badge += " [M]";
				if (!entity.Script.empty())
					badge += " [S]";

				std::string label = entity.Name + badge + "##Entity" + std::to_string(id);

				bool isSelected = (m_Selected == id);
				if (ImGui::Selectable(label.c_str(), isSelected))
					Select(id);

				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
					Try([&] { FocusSelection(); });

				// Right click context menu on entity
				if (ImGui::BeginPopupContextItem())
				{
					Select(id);
					if (ImGui::MenuItem("Focus Camera (F)"))
						Try([&] { FocusSelection(); });
					if (ImGui::MenuItem("Duplicate (Ctrl+D)"))
						Try([&] { DuplicateSelection(); });
					ImGui::Separator();
					if (ImGui::MenuItem("Delete (Del)"))
						Try([&] { DeleteSelection(); });
					ImGui::EndPopup();
				}
			}

			// Right click context menu on empty space
			if (ImGui::BeginPopupContextWindow(nullptr,
											   ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
			{
				if (ImGui::MenuItem("Create Empty Entity"))
				{
					Try(
						[&]
						{
							m_Document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "Entity"}}}));
							Select(m_Document.GetScene().GetEntities().back());
						});
				}
				ImGui::EndPopup();
			}

			ImGui::EndChild();
		}
		ImGui::End();
	}

	void EditorUI::DrawInspector()
	{
		if (!m_ShowInspector)
			return;

		if (ImGui::Begin("Inspector", &m_ShowInspector))
		{
			if (!m_Selected || !m_Document.GetScene().Exists(m_Selected))
			{
				ImGui::Spacing();
				ImGui::TextDisabled("No entity selected");
				ImGui::Spacing();
				ImGui::TextWrapped("Select an entity in the hierarchy to edit its components, or create a new entity.");
				ImGui::End();
				return;
			}

			ImGui::TextDisabled("ENTITY #%llu", static_cast<unsigned long long>(m_Selected));
			ImGui::SameLine();
			if (ImGui::SmallButton("Focus (F)"))
				Try([&] { FocusSelection(); });

			ImGui::SetNextItemWidth(-1);
			if (ImGui::InputText("##Name", m_Name.data(), m_Name.size()))
			{
				// Keep m_Name edited
			}
			RecordWidget("Name");

			ImGui::Spacing();

			// Transform Card
			if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen))
			{
				bool changed = false;
				changed |= DrawVec3Control("Position", m_Position, 0.0f, 0.05f, "%.2f");
				RecordWidget("Position");

				changed |= DrawVec3Control("Rotation", m_Rotation, 0.0f, 0.5f, "%.1f");
				RecordWidget("Rotation");

				changed |= DrawVec3Control("Scale", m_Scale, 1.0f, 0.02f, "%.2f");
				RecordWidget("Scale");

				if (changed)
					m_Status = "Transform edited; Apply Changes to commit";
			}

			ImGui::Spacing();

			// Model Component Card
			if (ImGui::CollapsingHeader("Model Asset", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::TextDisabled("Relative .gltf or .glb path:");
				ImGui::SetNextItemWidth(-1);
				if (ImGui::InputText("##Model", m_Model.data(), m_Model.size()))
				{
					// model path edited
				}
				RecordWidget("Model");

				std::string currentModel(m_Model.data());
				if (!currentModel.empty())
				{
					auto fullPath = m_Document.GetAssetRoot() / currentModel;
					if (std::filesystem::exists(fullPath))
					{
						ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.4f, 1.0f), "Asset file resolved");
					}
					else
					{
						ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.3f, 1.0f), "Warning: file not found on disk");
					}
				}

				if (ImGui::Button("Clear Model"))
					Try(
						[&]
						{
							m_Model.fill(0);
							ApplyDraft();
						});
			}

			ImGui::Spacing();

			// Script Component Card
			const auto& script = m_Document.GetScene().GetEntity(m_Selected).Script;
			if (ImGui::CollapsingHeader("Script Component", ImGuiTreeNodeFlags_DefaultOpen))
			{
				if (!script.empty())
				{
					ImGui::Text("Attached Script: %s", script.c_str());
					auto scriptPath = m_Document.GetAssetRoot() / script;
					if (std::filesystem::exists(scriptPath))
						ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.4f, 1.0f), "Script file verified");
					else
						ImGui::TextColored(ImVec4(0.9f, 0.6f, 0.2f, 1.0f), "Warning: script file missing");
				}
				else
				{
					ImGui::TextDisabled("No script attached to this entity.");
				}
			}

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();

			if (ImGui::Button("Apply Changes", {-1, 0}))
				Try([&] { ApplyDraft(); });
			RecordWidget("Apply");

			if (ImGui::Button("Reset Fields", {-1, 0}))
				Select(m_Selected);

			if (ImGui::Button("Duplicate Entity", {-1, 0}))
				Try([&] { DuplicateSelection(); });

			ImGui::Spacing();
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.18f, 0.20f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.25f, 0.28f, 1.0f));
			if (ImGui::Button("Delete Entity", {-1, 0}))
				Try([&] { DeleteSelection(); });
			ImGui::PopStyleColor(2);
			RecordWidget("Delete");
		}
		ImGui::End();
	}

	void EditorUI::DrawSettingsPanel()
	{
		if (!m_ShowSettings)
			return;
		if (ImGui::Begin("Scene & Lighting", &m_ShowSettings))
		{
			bool changed = false;
			if (ImGui::BeginTabBar("LightingTabs"))
			{
				if (ImGui::BeginTabItem("Look"))
				{
					changed |= DrawColorGradingControls(m_RenderSettings, [&](const char* key) { RecordWidget(key); });
					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("Lighting"))
				{
					int lightingTime = -1;
					ImGui::TextUnformatted("Time of day lighting");
					ImGui::SetNextItemWidth(-1);
					if (ImGui::Combo("##LightingTime", &lightingTime, "Dawn\0Noon\0Sunset\0Night\0"))
					{
						const float hours[] = {7.f, 12.f, 17.5f, 22.f};
						auto light = RenderSettings::CreateTimeOfDay(hours[lightingTime]);
						m_RenderSettings.SunDirection = light.SunDirection;
						m_RenderSettings.SunRadiance = light.SunRadiance;
						m_RenderSettings.FogDensity = light.FogDensity;
						m_SunElevationDeg =
							glm::degrees(std::asin(std::clamp(glm::normalize(light.SunDirection).y, .02f, .999f)));
						m_SunAzimuthDeg = glm::degrees(std::atan2(light.SunDirection.x, -light.SunDirection.z));
						if (m_SunAzimuthDeg < 0)
							m_SunAzimuthDeg += 360;
						m_SunIntensity = std::max({light.SunRadiance.x, light.SunRadiance.y, light.SunRadiance.z});
						m_SunColor = m_SunIntensity > .0001f ? light.SunRadiance / m_SunIntensity : glm::vec3(0);
						changed = true;
					}
					bool sunChanged = false;
					sunChanged |=
						DrawGradingSlider("Sun elevation", "SunElevation", m_SunElevationDeg, 2.f, 88.f, "%.1f deg");
					sunChanged |=
						DrawGradingSlider("Sun azimuth", "SunAzimuth", m_SunAzimuthDeg, 0.f, 360.f, "%.1f deg");
					ImGui::TextUnformatted("Sun color");
					ImGui::SetNextItemWidth(-1);
					sunChanged |= ImGui::ColorEdit3("##SunTint", &m_SunColor.x);
					sunChanged |= DrawGradingSlider("Sun intensity", "SunIntensity", m_SunIntensity, 0.f, 10.f, "%.2f");
					if (sunChanged)
					{
						float elevation = glm::radians(m_SunElevationDeg), azimuth = glm::radians(m_SunAzimuthDeg);
						m_RenderSettings.SunDirection = {std::cos(elevation) * std::sin(azimuth), std::sin(elevation),
														 -std::cos(elevation) * std::cos(azimuth)};
						m_RenderSettings.SunRadiance = m_SunColor * m_SunIntensity;
					}
					changed |= sunChanged;
					changed |= ImGui::Checkbox("Sun shadows", &m_RenderSettings.Shadows);
					RecordWidget("Shadows");
					changed |= ImGui::Checkbox("Village lights", &m_RenderSettings.PointLights);
					changed |=
						DrawGradingSlider("Fog density", "FogDensity", m_RenderSettings.FogDensity, 0.f, .02f, "%.5f");

					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("Camera"))
				{
					changed |= DrawVec3Control("Camera target (m)", m_RenderSettings.CameraTarget, 0, .2f);
					changed |= DrawGradingSlider("Orthographic size", "CameraSize", m_RenderSettings.CameraSize, 4.f,
												 120.f, "%.1f");
					changed |= ImGui::Checkbox("Anti-aliasing", &m_RenderSettings.AntiAliasing);
					if (ImGui::Button("Reset camera", {-1, 0}))
					{
						m_RenderSettings.CameraTarget = {0, 1, 10};
						m_RenderSettings.CameraSize = 24;
						changed = true;
					}
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}
			if (changed)
			{
				Try(
					[&]
					{
						m_RenderSettings.Validate();
						if (m_SettingsPreview)
							m_SettingsPreview(m_RenderSettings);
					});
				m_SettingsPending = true;
			}
			if (m_SettingsPending && !ImGui::IsAnyItemActive())
			{
				Try([&] { ApplyRendererSettings(m_RenderSettings); });
				m_SettingsPending = false;
			}
			ImGui::Spacing();
			ImGui::TextWrapped("Edits commit when released. Ctrl+Z undoes; save the scene to keep changes.");
		}
		ImGui::End();
	}

	void EditorUI::DrawAssets()
	{
		if (!m_ShowAssets)
			return;

		if (ImGui::Begin("Asset Browser", &m_ShowAssets))
		{
			auto root = m_Document.GetAssetRoot();
			std::error_code directoryError;
			auto directory = std::filesystem::weakly_canonical(m_BrowserDirectory, directoryError);
			auto prefix = std::mismatch(root.begin(), root.end(), directory.begin(), directory.end());
			if (directoryError || prefix.first != root.end() ||
				!std::filesystem::is_directory(directory, directoryError))
				directory = root;
			m_BrowserDirectory = directory;

			// Breadcrumb navigation
			if (directory != root)
			{
				if (ImGui::Button("< Back"))
					m_BrowserDirectory = directory.parent_path();
				ImGui::SameLine();
			}

			if (ImGui::Button("[Root]"))
				m_BrowserDirectory = root;

			auto relPath = directory.lexically_relative(root);
			if (relPath != ".")
			{
				for (const auto& part : relPath)
				{
					ImGui::SameLine();
					ImGui::TextUnformatted("/");
					ImGui::SameLine();
					ImGui::TextUnformatted(part.string().c_str());
				}
			}

			ImGui::SameLine();
			ImGui::SetNextItemWidth(180.0f);
			ImGui::InputTextWithHint("##SearchAssets", "Filter...", m_AssetFilter.data(), m_AssetFilter.size());
			RecordWidget("SearchAssets");

			ImGui::Separator();

			std::error_code error;
			std::vector<std::filesystem::directory_entry> entries;
			for (std::filesystem::directory_iterator iterator(directory, error), end; !error && iterator != end;
				 iterator.increment(error))
			{
				if (entries.size() >= 512)
					break;
				if (!iterator->is_symlink(error))
					entries.push_back(*iterator);
			}

			std::sort(entries.begin(), entries.end(),
					  [](const auto& first, const auto& second)
					  {
						  std::error_code ec;
						  bool firstDir = first.is_directory(ec);
						  bool secondDir = second.is_directory(ec);
						  if (firstDir != secondDir)
							  return firstDir;
						  return first.path().filename() < second.path().filename();
					  });

			std::string filterStr(m_AssetFilter.data());
			std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(),
						   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

			ImGui::BeginChild("AssetEntries");
			for (const auto& entry : entries)
			{
				bool isDir = entry.is_directory(error);
				auto extension = entry.path().extension().string();
				auto filename = entry.path().filename().string();

				if (!filterStr.empty())
				{
					std::string nameLower = filename;
					std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(),
								   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
					if (nameLower.find(filterStr) == std::string::npos)
						continue;
				}

				if (!isDir && extension != ".gltf" && extension != ".glb" && extension != ".bwscene" &&
					extension != ".lua" && extension != ".json" && extension != ".png")
					continue;

				std::string typeBadge;
				ImVec4 badgeColor(0.7f, 0.7f, 0.7f, 1.0f);
				if (isDir)
				{
					typeBadge = "[DIR] ";
					badgeColor = ImVec4(0.9f, 0.75f, 0.3f, 1.0f);
				}
				else if (extension == ".gltf" || extension == ".glb")
				{
					typeBadge = "[MDL] ";
					badgeColor = ImVec4(0.3f, 0.7f, 0.95f, 1.0f);
				}
				else if (extension == ".bwscene")
				{
					typeBadge = "[SCN] ";
					badgeColor = ImVec4(0.9f, 0.4f, 0.8f, 1.0f);
				}
				else if (extension == ".lua")
				{
					typeBadge = "[LUA] ";
					badgeColor = ImVec4(0.4f, 0.85f, 0.5f, 1.0f);
				}
				else
				{
					typeBadge = "[FILE] ";
				}

				ImGui::TextColored(badgeColor, "%s", typeBadge.c_str());
				ImGui::SameLine();

				if (ImGui::Selectable(filename.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
					ImGui::IsMouseDoubleClicked(0))
				{
					Try(
						[&]
						{
							if (isDir)
							{
								m_BrowserDirectory = entry.path();
							}
							else if (extension == ".bwscene")
							{
								if (m_Document.IsDirty())
									throw std::logic_error("Save or discard the current scene first");
								OpenScene(entry.path());
							}
							else if (extension == ".gltf" || extension == ".glb")
							{
								auto relative = std::filesystem::relative(entry.path(), root).generic_string();
								if (m_Selected)
								{
									m_Document.Apply(Json::array(
										{{{"Operation", "SetModel"}, {"ID", m_Selected}, {"Asset", relative}}}));
									Select(m_Selected);
									m_Status = "Assigned model: " + relative;
									Log(LogEntry::Level::Info, m_Status);
								}
								else
								{
									// Instantiate as new entity
									std::string entityName = entry.path().stem().string();
									EntityID newId = m_Document.GetScene().Serialize().at("NextID").get<EntityID>();
									m_Document.Apply(
										Json::array({{{"Operation", "Create"},
													  {"Name", entityName},
													  {"Translation", Vector(m_RenderSettings.CameraTarget)}},
													 {{"Operation", "SetModel"}, {"ID", newId}, {"Asset", relative}}}));
									Select(newId);
									m_Status = "Created entity with model: " + entityName;
									Log(LogEntry::Level::Info, m_Status);
								}
							}
						});
				}

				// Asset right-click context menu
				if (ImGui::BeginPopupContextItem())
				{
					if (extension == ".glb" || extension == ".gltf")
					{
						auto relative = std::filesystem::relative(entry.path(), root).generic_string();
						if (ImGui::MenuItem("Instantiate in Scene"))
						{
							Try(
								[&]
								{
									std::string entityName = entry.path().stem().string();
									EntityID newId = m_Document.GetScene().Serialize().at("NextID").get<EntityID>();
									m_Document.Apply(
										Json::array({{{"Operation", "Create"},
													  {"Name", entityName},
													  {"Translation", Vector(m_RenderSettings.CameraTarget)}},
													 {{"Operation", "SetModel"}, {"ID", newId}, {"Asset", relative}}}));
									Select(newId);
								});
						}
						if (m_Selected != 0 && ImGui::MenuItem("Assign to Selected Entity"))
						{
							Try(
								[&]
								{
									m_Document.Apply(Json::array(
										{{{"Operation", "SetModel"}, {"ID", m_Selected}, {"Asset", relative}}}));
									Select(m_Selected);
								});
						}
					}
					else if (extension == ".bwscene")
					{
						if (ImGui::MenuItem("Open Scene"))
						{
							Try([&] { OpenScene(entry.path()); });
						}
					}
					ImGui::EndPopup();
				}
			}
			ImGui::EndChild();
		}
		ImGui::End();
	}

	void EditorUI::DrawConsole()
	{
		if (!m_ShowConsole)
			return;

		if (ImGui::Begin("Console & Logs", &m_ShowConsole))
		{
			// Top filter bar
			if (ImGui::Button("Clear"))
				m_Logs.clear();
			RecordWidget("ClearLog");

			ImGui::SameLine();
			ImGui::Checkbox("Auto-Scroll", &m_ConsoleAutoScroll);

			ImGui::SameLine();
			ImGui::SetNextItemWidth(140.0f);
			const char* levels[] = {"All Levels", "Info", "Warnings", "Errors"};
			ImGui::Combo("##LevelFilter", &m_ConsoleLevelFilter, levels, 4);

			ImGui::SameLine();
			ImGui::SetNextItemWidth(180.0f);
			ImGui::InputTextWithHint("##FilterConsole", "Search logs...", m_ConsoleFilter.data(),
									 m_ConsoleFilter.size());

			ImGui::Separator();

			std::string searchStr(m_ConsoleFilter.data());
			std::transform(searchStr.begin(), searchStr.end(), searchStr.begin(),
						   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

			ImGui::BeginChild("LogScrollRegion", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);

			for (const auto& entry : m_Logs)
			{
				if (m_ConsoleLevelFilter == 1 && entry.Severity != LogEntry::Level::Info)
					continue;
				if (m_ConsoleLevelFilter == 2 && entry.Severity != LogEntry::Level::Warning)
					continue;
				if (m_ConsoleLevelFilter == 3 && entry.Severity != LogEntry::Level::Error)
					continue;

				if (!searchStr.empty())
				{
					std::string msgLower = entry.Message;
					std::transform(msgLower.begin(), msgLower.end(), msgLower.begin(),
								   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
					if (msgLower.find(searchStr) == std::string::npos)
						continue;
				}

				ImVec4 color;
				const char* levelPrefix = "[INFO]";
				switch (entry.Severity)
				{
				case LogEntry::Level::Info:
					color = ImVec4(0.5f, 0.8f, 0.95f, 1.0f);
					levelPrefix = "[INFO]";
					break;
				case LogEntry::Level::Warning:
					color = ImVec4(0.95f, 0.75f, 0.25f, 1.0f);
					levelPrefix = "[WARN]";
					break;
				case LogEntry::Level::Error:
					color = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
					levelPrefix = "[ERROR]";
					break;
				}

				ImGui::TextDisabled("[%s]", entry.Timestamp.c_str());
				ImGui::SameLine();
				ImGui::TextColored(color, "%s", levelPrefix);
				ImGui::SameLine();
				ImGui::TextUnformatted(entry.Message.c_str());
			}

			if (m_ConsoleAutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
				ImGui::SetScrollHereY(1.0f);

			ImGui::EndChild();
		}
		ImGui::End();
	}

	void EditorUI::DrawPerformance()
	{
		if (!m_ShowPerformance)
			return;

		if (ImGui::Begin("Performance & Stats", &m_ShowPerformance))
		{
			ImGui::Text("Framerate: %d FPS (%.2f ms)", m_FPS, m_FrameTimeMs);

			ImGui::PlotLines("##FramePlot", m_FrameTimeHistory.data(), static_cast<int>(m_FrameTimeHistory.size()),
							 static_cast<int>(m_FrameTimeHistoryIndex), "Frame Time (ms)", 0.0f, 33.3f, ImVec2(0, 60));

			ImGui::Separator();
			ImGui::TextDisabled("Rendering Statistics");
			ImGui::Text("Scene Model Placements: %zu", m_SceneDrawCount);
			ImGui::Text("Scene Meshes: %zu", m_SceneVertexCount);
			ImGui::Text("UI Draw Calls: %zu", GetDrawCount());
			ImGui::Text("UI Vertices: %zu", GetVertexCount());

			ImGui::Separator();
			ImGui::TextDisabled("Hardware & Vulkan");
			ImGui::Text("Adapter: %s", m_DeviceName.c_str());
			ImGui::Text("Graphics API: Vulkan 1.3 / NVRHI");
			ImGui::Text("Swapchain Format: RGBA16_FLOAT HDR");
			ImGui::Text("Shadow Cascades: 2x 2048 (5x5 PCF)");
		}
		ImGui::End();
	}

	void EditorUI::DrawViewportOverlay()
	{
		if (!m_ShowViewportOverlay)
			return;
		auto* central = ImGui::DockBuilderGetCentralNode(m_DockID);
		if (!central || central->Size.x < 240.f)
			return;
		ImGui::SetNextWindowPos({central->Pos.x + 12, central->Pos.y + 12}, ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(.75f);
		if (ImGui::Begin("##ViewportOverlay", nullptr,
						 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
							 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove))
		{
			ImGui::TextDisabled("ORTHOGRAPHIC VIEW");
			ImGui::TextDisabled("Right-drag pan | Wheel zoom");
			if (m_Selected && ImGui::Button("Focus selection [F]"))
				Try([&] { FocusSelection(); });
		}
		ImGui::End();
	}

	void EditorUI::DrawDialogs()
	{
		if (m_OpenDialog)
		{
			ImGui::OpenPopup("Open Scene");
			m_OpenDialog = false;
		}
		if (m_SaveDialog)
		{
			ImGui::OpenPopup("Save Scene");
			m_SaveDialog = false;
		}

		for (bool isSave : {false, true})
		{
			ImGui::SetNextWindowSize({620, 0}, ImGuiCond_Appearing);
			if (ImGui::BeginPopupModal(isSave ? "Save Scene" : "Open Scene", nullptr,
									   ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::TextUnformatted("Scene file path (.bwscene)");
				ImGui::SetNextItemWidth(580);
				ImGui::InputText("##ScenePath", m_Path.data(), m_Path.size());
				RecordWidget("ScenePath");

				if (!m_Error.empty())
					ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", m_Error.c_str());

				if (ImGui::Button(isSave ? "Save" : "Open", {110, 0}))
				{
					Try(
						[&]
						{
							if (isSave)
							{
								m_Document.Save(m_Path.data());
								m_Status = "Scene saved: " + std::string(m_Path.data());
								Log(LogEntry::Level::Info, m_Status);
							}
							else
							{
								OpenScene(m_Path.data());
							}
							ImGui::CloseCurrentPopup();
						});
				}
				RecordWidget(isSave ? "ConfirmSave" : "ConfirmOpen");

				ImGui::SameLine();
				if (ImGui::Button("Cancel", {110, 0}))
				{
					ImGui::CloseCurrentPopup();
					m_Error.clear();
				}
				ImGui::EndPopup();
			}
		}

		if (m_ConfirmDiscard)
		{
			ImGui::OpenPopup("Unsaved Changes");
			m_ConfirmDiscard = false;
		}
		if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextUnformatted("The current scene has unsaved changes.");
			ImGui::TextUnformatted("Discard changes to proceed, or Cancel to continue editing.");
			ImGui::Spacing();

			if (ImGui::Button("Discard Changes"))
			{
				Try(
					[&]
					{
						ImGui::CloseCurrentPopup();
						PerformAction(m_PendingAction);
					});
			}
			RecordWidget("Discard");

			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
			{
				ImGui::CloseCurrentPopup();
				m_PendingAction.clear();
			}
			RecordWidget("CancelDiscard");

			ImGui::EndPopup();
		}

		if (m_ShowShortcutsDialog)
		{
			ImGui::OpenPopup("Keyboard Shortcuts");
			m_ShowShortcutsDialog = false;
		}
		if (ImGui::BeginPopupModal("Keyboard Shortcuts", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextDisabled("KEYBOARD SHORTCUTS");
			ImGui::Separator();
			ImGui::Columns(2, nullptr, false);
			ImGui::SetColumnWidth(0, 160.0f);

			ImGui::TextUnformatted("Ctrl + N");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Create New Scene");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Ctrl + O");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Open Scene Dialog");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Ctrl + S");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Save Current Scene");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Ctrl + Z");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Undo Last Action");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Ctrl + Y");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Redo Last Action");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Ctrl + D");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Duplicate Selected Entity");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Delete");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Delete Selected Entity");
			ImGui::NextColumn();

			ImGui::TextUnformatted("F");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Focus Camera on Entity");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Right-Drag");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Pan Viewport Camera");
			ImGui::NextColumn();

			ImGui::TextUnformatted("Scroll Wheel");
			ImGui::NextColumn();
			ImGui::TextUnformatted("Zoom Viewport Camera");
			ImGui::NextColumn();

			ImGui::Columns(1);
			ImGui::Separator();
			if (ImGui::Button("Close", {100, 0}))
				ImGui::CloseCurrentPopup();

			ImGui::EndPopup();
		}

		if (m_ShowAboutDialog)
		{
			ImGui::OpenPopup("About Bellwether Engine");
			m_ShowAboutDialog = false;
		}
		if (ImGui::BeginPopupModal("About Bellwether Engine", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextColored(ImVec4(0.90f, 0.70f, 0.25f, 1.0f), "Bellwether Engine 0.1.0");
			ImGui::TextDisabled("C++20, CMake, Vulkan 1.3, NVRHI, GLFW, GLM, Lua, Jolt");
			ImGui::Separator();
			ImGui::TextWrapped("A modern 3D game engine and editor built for precision, determinism and performance.");
			ImGui::Spacing();
			ImGui::TextDisabled("Graphics Adapter: %s", m_DeviceName.c_str());
			ImGui::Spacing();
			if (ImGui::Button("Close", {100, 0}))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}

	void EditorUI::DrawStatus()
	{
		auto* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos({viewport->Pos.x, viewport->Pos.y + viewport->Size.y - 28.0f});
		ImGui::SetNextWindowSize({viewport->Size.x, 28.0f});
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 4});

		ImGui::Begin("##Status", nullptr,
					 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove |
						 ImGuiWindowFlags_NoSavedSettings);

		if (m_Error.empty())
		{
			ImGui::TextUnformatted(m_Status.c_str());
		}
		else
		{
			ImGui::TextColored({1.0f, 0.45f, 0.35f, 1.0f}, "[Error] %s", m_Error.c_str());
		}

		if (ImGui::GetContentRegionAvail().x > 260)
		{
			ImGui::SameLine(ImGui::GetWindowWidth() - 250);
			ImGui::TextDisabled("Bellwether Engine | Vulkan 1.3");
		}

		ImGui::End();
		ImGui::PopStyleVar();
	}

	void EditorUI::HandleViewportInput()
	{
		auto& io = ImGui::GetIO();
		if (io.WantCaptureMouse)
			return;

		// Mouse wheel zoom
		if (io.MouseWheel != 0.0f)
		{
			float newSize = std::clamp(m_RenderSettings.CameraSize - io.MouseWheel * 2.0f, 4.0f, 150.0f);
			if (newSize != m_RenderSettings.CameraSize)
			{
				m_RenderSettings.CameraSize = newSize;
				if (m_SettingsPreview)
					m_SettingsPreview(m_RenderSettings);
				m_CameraModified = true;
				Try([&] { ApplyRendererSettings(m_RenderSettings); });
				m_CameraModified = false;
			}
		}

		// Mouse drag pan
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
		{
			auto delta = io.MouseDelta;
			float factor = m_RenderSettings.CameraSize * 0.002f;
			glm::vec3 rightDir = glm::normalize(glm::vec3(1.0f, 0.0f, -0.7f));
			glm::vec3 upDir = glm::normalize(glm::vec3(-0.7f, 1.0f, -0.7f));
			m_RenderSettings.CameraTarget += (-delta.x * rightDir + delta.y * upDir) * factor;

			if (m_SettingsPreview)
				m_SettingsPreview(m_RenderSettings);
			m_CameraModified = true;
		}

		if (m_CameraModified &&
			(ImGui::IsMouseReleased(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Middle)))
		{
			ApplyRendererSettings(m_RenderSettings);
			m_CameraModified = false;
		}
	}

	void EditorUI::HandleShortcuts()
	{
		auto& io = ImGui::GetIO();
		if (io.WantTextInput || m_IsSimulating || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
			return;

		if (io.KeyCtrl)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_N))
				Try([&] { RequestAction("New"); });
			if (ImGui::IsKeyPressed(ImGuiKey_O))
				Try([&] { RequestAction("Open"); });
			if (ImGui::IsKeyPressed(ImGuiKey_S))
				Try(
					[&]
					{
						if (m_Document.GetPath().empty())
						{
							m_SaveDialog = true;
							CopyText(m_Path, (m_Document.GetAssetRoot() / "Untitled.bwscene").generic_string());
						}
						else
						{
							m_Document.Save(m_Document.GetPath());
							m_Status = "Scene saved";
						}
					});
			if (ImGui::IsKeyPressed(ImGuiKey_Z) && m_Document.CanUndo())
				Try(
					[&]
					{
						m_Document.Undo();
						Select(m_Selected);
						SyncRenderSettingsFromScene();
					});
			if (ImGui::IsKeyPressed(ImGuiKey_Y) && m_Document.CanRedo())
				Try(
					[&]
					{
						m_Document.Redo();
						Select(m_Selected);
						SyncRenderSettingsFromScene();
					});
			if (ImGui::IsKeyPressed(ImGuiKey_D) && m_Selected != 0)
				Try([&] { DuplicateSelection(); });
		}
		else
		{
			if (ImGui::IsKeyPressed(ImGuiKey_Delete) && m_Selected != 0)
				Try([&] { DeleteSelection(); });
			if (ImGui::IsKeyPressed(ImGuiKey_F) && m_Selected != 0)
				Try([&] { FocusSelection(); });
			if (ImGui::IsKeyPressed(ImGuiKey_Escape))
				Select(0);
		}
	}

	void EditorUI::Frame(const std::function<void(ImGuiIO&)>& injectInput)
	{
		// Update frame timing metrics
		auto now = std::chrono::steady_clock::now();
		auto duration = std::chrono::duration_cast<std::chrono::microseconds>(now - m_LastFrameTime).count();
		m_LastFrameTime = now;
		m_FrameTimeMs = static_cast<float>(duration) / 1000.0f;
		if (m_FrameTimeMs > 0.001f)
			m_FPS = static_cast<int>(std::round(1000.0f / m_FrameTimeMs));

		m_FrameTimeHistory[m_FrameTimeHistoryIndex] = m_FrameTimeMs;
		m_FrameTimeHistoryIndex = (m_FrameTimeHistoryIndex + 1) % m_FrameTimeHistory.size();

		// Query scene stats if callback provided
		if (m_StatsQuery)
			m_StatsQuery(m_SceneDrawCount, m_SceneVertexCount);

		if (m_IsSimulating && m_SimulationRuntime)
		{
			Try(
				[&]
				{
					auto before = m_SimulationScene.Serialize();
					std::string error;
					if (!m_SimulationRuntime->Update(std::min(double(m_FrameTimeMs) * .001, .1), error))
					{
						StopSimulation();
						throw std::runtime_error("Script preview stopped: " + error);
					}
					if (before != m_SimulationScene.Serialize() && m_ScenePreview)
						m_ScenePreview(m_SimulationScene, m_Document.GetAssetRoot());
				});
		}

		ImGui_ImplGlfw_NewFrame();
		if (injectInput)
			injectInput(ImGui::GetIO());
		ImGui::NewFrame();

		m_WidgetBounds.clear();

		auto* viewport = ImGui::GetMainViewport();
		float toolbarHeight = 34.0f;
		float statusHeight = 28.0f;

		// Main dockspace workspace
		ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + toolbarHeight});
		ImGui::SetNextWindowSize({viewport->WorkSize.x, viewport->WorkSize.y - toolbarHeight - statusHeight});
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});

		ImGui::Begin("##Workspace", nullptr,
					 ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
						 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
						 ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoBackground);
		ImGui::PopStyleVar(3);

		auto dock = ImGui::GetID("BellwetherDock");
		m_DockID = dock;
		if (m_InitialLayout)
		{
			ImGui::DockBuilderRemoveNode(dock);
			ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dock,
										  {viewport->WorkSize.x, viewport->WorkSize.y - toolbarHeight - statusHeight});

			ImGuiID center = dock, left = 0, right = 0, bottom = 0;
			ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, std::clamp(270.f / viewport->WorkSize.x, .18f, .28f),
										&left, &center);
			ImGui::DockBuilderSplitNode(center, ImGuiDir_Right,
										std::clamp(340.f / (viewport->WorkSize.x * .78f), .28f, .44f), &right, &center);
			ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, &bottom, &center);

			ImGui::DockBuilderDockWindow("Hierarchy", left);
			ImGui::DockBuilderDockWindow("Scene & Lighting", left);
			ImGui::DockBuilderDockWindow("Inspector", right);
			ImGui::DockBuilderDockWindow("Asset Browser", bottom);
			ImGui::DockBuilderDockWindow("Console & Logs", bottom);
			ImGui::DockBuilderDockWindow("Performance & Stats", bottom);

			ImGui::DockBuilderFinish(dock);
			m_InitialLayout = false;
		}

		ImGui::DockSpace(dock, {0, 0}, ImGuiDockNodeFlags_PassthruCentralNode);
		if (auto* center = ImGui::DockBuilderGetCentralNode(dock))
			m_ViewportBounds = {center->Pos.x, center->Pos.y, center->Pos.x + center->Size.x,
								center->Pos.y + center->Size.y};
		ImGui::End();

		// Draw all editor components
		DrawMenu();
		DrawToolbar();
		HandleShortcuts();
		try
		{
			HandleViewportInput();
		}
		catch (const std::exception& exception)
		{
			m_Error = exception.what();
			Log(LogEntry::Level::Error, m_Error);
		}

		ImGui::BeginDisabled(m_IsSimulating);
		DrawHierarchy();
		DrawInspector();
		DrawSettingsPanel();
		DrawAssets();
		ImGui::EndDisabled();
		DrawConsole();
		DrawPerformance();
		DrawViewportOverlay();
		DrawStatus();
		DrawDialogs();

		ImGui::Render();
	}

	void EditorUI::Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width,
						  uint32_t height)
	{
		if (m_Renderer)
			m_Renderer->Render(ImGui::GetDrawData(), commands, framebuffer, width, height);
	}

	void EditorUI::Capture(const std::filesystem::path& path, uint32_t width, uint32_t height)
	{
		if (m_Renderer)
			m_Renderer->Capture(ImGui::GetDrawData(), path, width, height);
	}

} // namespace Bellwether
