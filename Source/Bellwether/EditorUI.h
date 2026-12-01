#pragma once

#include "EditorDocument.h"
#include "RenderSettings.h"
#include "UIRenderer.h"
#include <array>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;
struct ImGuiIO;

namespace Bellwether
{

	class ScriptRuntime;

	struct LogEntry
	{
		enum class Level
		{
			Info,
			Warning,
			Error
		};
		Level Severity = Level::Info;
		std::string Message;
		std::string Timestamp;
	};

	class EditorUI
	{
	  public:
		using SettingsPreview = std::function<void(const RenderSettings&)>;
		using StatsQuery = std::function<void(size_t&, size_t&)>;
		using WorldLoader = std::function<void(const std::filesystem::path&)>;

		enum class GizmoMode
		{
			Translate,
			Rotate,
			Scale
		};

		EditorUI(GLFWwindow* window, nvrhi::IDevice* device, const std::filesystem::path& assetRoot,
				 EditorDocument::Preview preview, SettingsPreview settingsPreview = {}, StatsQuery statsQuery = {},
				 const std::string& deviceName = "", WorldLoader worldLoader = {});
		~EditorUI();

		EditorDocument& GetDocument();
		void Frame(const std::function<void(ImGuiIO&)>& injectInput = {});
		void Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width, uint32_t height);
		void Capture(const std::filesystem::path& path, uint32_t width, uint32_t height);
		void RequestClose();
		bool IsCloseApproved() const;
		void SetError(const std::string& message);
		const std::string& GetError() const
		{
			return m_Error;
		}
		std::array<float, 4> GetWidgetBounds(const std::string& name) const;
		// Logical window coordinates; the host converts these to framebuffer pixels for HiDPI.
		std::array<float, 4> GetViewportBounds() const
		{
			return m_ViewportBounds;
		}
		size_t GetVertexCount() const;
		size_t GetDrawCount() const;
		EntityID GetSelection() const;

		void OpenScene(const std::filesystem::path& path);
		void Select(EntityID id);
		void FocusSelection();
		void DuplicateSelection();
		void DeleteSelection();
		void StartSimulation();
		void StopSimulation();
		bool IsSimulating() const;

	  private:
		void ApplyTheme();
		void DrawMenu();
		void DrawToolbar();
		void DrawHierarchy();
		void DrawInspector();
		void DrawAssets();
		void DrawSettingsPanel();
		void DrawConsole();
		void DrawPerformance();
		void DrawViewportOverlay();
		void DrawDialogs();
		void DrawStatus();

		void ApplyDraft();
		void ApplyRendererSettings(const RenderSettings& settings);
		void SyncRenderSettingsFromScene();
		void HandleViewportInput();
		void HandleShortcuts();
		void RecordWidget(const std::string& name);
		void Try(const std::function<void()>& action);
		void RequestAction(const std::string& action);
		void PerformAction(const std::string& action);
		void Log(LogEntry::Level level, const std::string& message);

		EditorDocument m_Document;
		GLFWwindow* m_Window;
		std::unique_ptr<UIRenderer> m_Renderer;
		SettingsPreview m_SettingsPreview;
		EditorDocument::Preview m_ScenePreview;
		StatsQuery m_StatsQuery;
		std::string m_DeviceName;

		std::map<std::string, std::array<float, 4>> m_WidgetBounds;
		EntityID m_Selected = 0;
		std::array<char, 1025> m_Name{}, m_Model{}, m_Path{};
		glm::vec3 m_Position{0}, m_Rotation{0}, m_Scale{1};
		std::string m_Error, m_Status = "Ready", m_PendingAction;
		std::filesystem::path m_BrowserDirectory;

		// Renderer settings editor state
		RenderSettings m_RenderSettings;
		float m_SunElevationDeg = 45.0f;
		float m_SunAzimuthDeg = 135.0f;
		float m_SunIntensity = 3.5f;
		glm::vec3 m_SunColor{1.0f, 0.95f, 0.85f};
		bool m_CameraModified = false;
		bool m_SettingsPending = false;

		// Simulation state
		bool m_IsSimulating = false;
		std::unique_ptr<ScriptRuntime> m_SimulationRuntime;
		Scene m_SceneSimulationBackup;
		Scene m_SimulationScene;

		// Panel visibility toggles
		bool m_ShowHierarchy = true;
		bool m_ShowInspector = true;
		bool m_ShowAssets = true;
		bool m_ShowSettings = true;
		bool m_ShowConsole = true;
		bool m_ShowPerformance = true;
		bool m_ShowViewportOverlay = true;

		// Dialog states
		bool m_OpenDialog = false, m_SaveDialog = false, m_ConfirmDiscard = false, m_CloseApproved = false;
		bool m_ShowShortcutsDialog = false, m_ShowAboutDialog = false;
		bool m_InitialLayout = true;
		unsigned m_DockID = 0;
		std::array<float, 4> m_ViewportBounds{};

		// Filter states
		std::array<char, 256> m_HierarchyFilter{};
		std::array<char, 256> m_AssetFilter{};
		std::array<char, 256> m_ConsoleFilter{};
		int m_AssetFilterType = 0;
		int m_ConsoleLevelFilter = 0;
		bool m_ConsoleAutoScroll = true;

		// Logs
		std::deque<LogEntry> m_Logs;
		static constexpr size_t s_MaxLogs = 500;

		// Performance metrics
		std::chrono::steady_clock::time_point m_LastFrameTime;
		float m_FrameTimeMs = 16.6f;
		int m_FPS = 60;
		std::array<float, 60> m_FrameTimeHistory{};
		size_t m_FrameTimeHistoryIndex = 0;
		size_t m_SceneDrawCount = 0;
		size_t m_SceneVertexCount = 0;
		WorldLoader m_WorldLoader;
		GizmoMode m_GizmoMode = GizmoMode::Translate;
	};

} // namespace Bellwether
