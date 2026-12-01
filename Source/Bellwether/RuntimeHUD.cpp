#include "RuntimeHUD.h"
#include "UIRenderer.h"
#include "ColorGradingControls.h"
#include "UIFonts.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <vector>

namespace Bellwether
{

	RuntimeHUD::RuntimeHUD(GLFWwindow* window, nvrhi::IDevice* device) : m_Window(window)
	{
		if (!window || !device)
			throw std::invalid_argument("Runtime HUD requires a valid window and graphics device");

		if (ImGui::GetCurrentContext())
			throw std::logic_error("ImGui context already exists");

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();

		auto& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		io.IniFilename = nullptr;
		io.LogFilename = nullptr;

		// Dark Slate Theme with Bellwether Gold accents
		ImGui::StyleColorsDark();
		auto& style = ImGui::GetStyle();
		style.WindowRounding = 6.0f;
		style.FrameRounding = 4.0f;
		style.PopupRounding = 4.0f;
		style.ScrollbarRounding = 4.0f;
		style.GrabRounding = 4.0f;
		style.WindowBorderSize = 1.0f;
		style.FrameBorderSize = 1.0f;
		style.WindowPadding = ImVec2(12, 10);
		style.FramePadding = ImVec2(8, 4);
		style.ItemSpacing = ImVec2(8, 6);

		auto* colors = style.Colors;
		colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.10f, 0.13f, 0.85f);
		colors[ImGuiCol_Border] = ImVec4(0.20f, 0.25f, 0.32f, 0.65f);
		colors[ImGuiCol_Text] = ImVec4(0.92f, 0.94f, 0.96f, 1.0f);
		colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.54f, 0.60f, 1.0f);
		colors[ImGuiCol_Header] = ImVec4(0.18f, 0.22f, 0.28f, 0.9f);
		colors[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.30f, 0.38f, 1.0f);
		colors[ImGuiCol_HeaderActive] = ImVec4(0.90f, 0.66f, 0.24f, 0.9f);
		colors[ImGuiCol_Button] = ImVec4(0.16f, 0.20f, 0.26f, 0.9f);
		colors[ImGuiCol_ButtonHovered] = ImVec4(0.90f, 0.66f, 0.24f, 0.85f);
		colors[ImGuiCol_ButtonActive] = ImVec4(0.95f, 0.72f, 0.30f, 1.0f);

		try
		{
			LoadUIFont();
			if (!ImGui_ImplGlfw_InitForVulkan(m_Window, true))
				throw std::runtime_error("Cannot initialize runtime input backend");
			m_Renderer = std::make_unique<UIRenderer>(device);
		}
		catch (...)
		{
			if (io.BackendPlatformUserData)
				ImGui_ImplGlfw_Shutdown();
			ImGui::DestroyContext();
			throw;
		}
	}

	RuntimeHUD::~RuntimeHUD()
	{
		m_Renderer.reset();
		if (ImGui::GetCurrentContext())
		{
			ImGui_ImplGlfw_Shutdown();
			ImGui::DestroyContext();
		}
	}

	RuntimeHUDAction RuntimeHUD::ConsumeActions()
	{
		RuntimeHUDAction action = m_PendingAction;
		m_PendingAction = {};
		return action;
	}

	void RuntimeHUD::SetError(const std::string& message)
	{
		m_Error = message;
	}

	void RuntimeHUD::Frame(const RuntimeTelemetry& telemetry, RenderSettings& settings,
						   const std::function<void(ImGuiIO&)>& injectInput)
	{
		ImGui_ImplGlfw_NewFrame();
		if (injectInput)
			injectInput(ImGui::GetIO());
		ImGui::NewFrame();
		m_WidgetBounds.clear();
		auto record = [&](const char* key)
		{
			auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
			m_WidgetBounds[key] = {minimum.x, minimum.y, maximum.x, maximum.y};
		};
		auto& io = ImGui::GetIO();
		if (!m_GradeHistoryInitialized)
		{
			m_GradeReference = settings;
			m_GradeHistoryInitialized = true;
		}
		if (m_Visible)
		{
			float width = std::max(180.f, std::min(340.f, io.DisplaySize.x - 24.f));
			ImGui::SetNextWindowPos({12, 12}, ImGuiCond_Always);
			ImGui::SetNextWindowSize({width, 0}, ImGuiCond_Always);
			if (ImGui::Begin("Bellwether | Scene preview", nullptr,
							 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings))
			{
				int totalMinutes = static_cast<int>(std::fmod(std::max(0.f, telemetry.TimeOfDayHours), 24.f) * 60.f);
				ImGui::Text("%02d:%02d", totalMinutes / 60, totalMinutes % 60);
				ImGui::SameLine();
				ImGui::TextDisabled("%.1f FPS | %.2f ms", telemetry.FPS, telemetry.FrameTimeMs);
				if (ImGui::Button(m_ColorStudioOpen ? "Close color studio [C]" : "Color studio [C]", {-1, 0}))
					m_ColorStudioOpen = !m_ColorStudioOpen;
				record("ToggleStudio");
				if (!m_Error.empty())
				{
					ImGui::Separator();
					ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, .65f, .48f, 1.f));
					ImGui::TextWrapped("Settings were not applied: %s", m_Error.c_str());
					ImGui::PopStyleColor();
					record("PreviewError");
					if (ImGui::Button("Dismiss message"))
						m_Error.clear();
					record("DismissError");
				}
				if (ImGui::CollapsingHeader("Preview controls"))
				{
					if (ImGui::Button("Advance one hour"))
						m_PendingAction.AdvanceTime = true;
					if (ImGui::Button("Recenter camera"))
						m_PendingAction.RecenterCamera = true;
					if (ImGui::Button("Toggle shadows"))
						m_PendingAction.ToggleShadows = true;
					if (ImGui::Button("Toggle anti-aliasing"))
						m_PendingAction.ToggleAntiAliasing = true;
					if (ImGui::Button("Toggle bloom"))
						m_PendingAction.ToggleBloom = true;
					if (ImGui::Button("Toggle village lights"))
						m_PendingAction.TogglePointLights = true;
					ImGui::TextUnformatted("Quality");
					int preset = -1;
					ImGui::SetNextItemWidth(-1);
					if (ImGui::Combo("##Quality", &preset, "Low\0Medium\0High\0Ultra\0"))
						m_PendingAction.ApplyPreset = preset;
				}
				ImGui::Checkbox("Show diagnostics", &m_ShowDiagnostics);
				if (m_ShowDiagnostics)
				{
					ImGui::Text("Visible placements: %zu / %zu", telemetry.VisibleInstances, telemetry.TotalInstances);
					ImGui::Text("Camera: %.1f, %.1f, %.1f", telemetry.CameraTarget.x, telemetry.CameraTarget.y,
								telemetry.CameraTarget.z);
					ImGui::TextWrapped("Device: %s", telemetry.DeviceName.c_str());
				}
			}
			ImGui::End();
		}
		if (m_Visible && m_ColorStudioOpen)
		{
			float width = std::max(220.f, std::min(420.f, io.DisplaySize.x - 24.f));
			ImGui::SetNextWindowPos({std::max(12.f, io.DisplaySize.x - width - 12.f), 12}, ImGuiCond_Always);
			ImGui::SetNextWindowSize({width, std::max(200.f, io.DisplaySize.y - 24.f)}, ImGuiCond_Always);
			ImGui::SetNextWindowSizeConstraints(
				{220, 200}, {std::max(220.f, io.DisplaySize.x - 24.f), std::max(200.f, io.DisplaySize.y - 24.f)});
			if (ImGui::Begin("Color Grading Studio", &m_ColorStudioOpen,
							 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize))
			{
				ImGui::TextWrapped(
					"Live preview. Runtime changes are temporary; save a scene in the editor to keep a look.");
				auto before = settings;
				ImGui::BeginDisabled(m_GradeUndo.empty());
				if (ImGui::Button("Undo"))
				{
					m_GradeRedo.push_back(settings);
					CopyColorStudioSettings(settings, m_GradeUndo.back());
					m_GradeUndo.pop_back();
				}
				record("GradeUndo");
				ImGui::EndDisabled();
				ImGui::SameLine();
				ImGui::BeginDisabled(m_GradeRedo.empty());
				if (ImGui::Button("Redo"))
				{
					m_GradeUndo.push_back(settings);
					CopyColorStudioSettings(settings, m_GradeRedo.back());
					m_GradeRedo.pop_back();
				}
				record("GradeRedo");
				ImGui::EndDisabled();
				ImGui::SameLine();
				if (ImGui::Button("Compare A/B"))
				{
					auto current = settings;
					CopyColorStudioSettings(settings, m_GradeReference);
					CopyColorStudioSettings(m_GradeReference, current);
					if (m_GradeUndo.size() >= 32)
						m_GradeUndo.erase(m_GradeUndo.begin());
					m_GradeUndo.push_back(before);
					m_GradeRedo.clear();
				}
				record("GradeCompare");
				before = settings;
				if (DrawColorGradingControls(settings, record))
				{
					if (!m_GradeEditActive)
					{
						m_GradeBefore = before;
						m_GradeEditActive = true;
					}
					settings.Validate();
				}
				if (m_GradeEditActive && !ImGui::IsAnyItemActive())
				{
					if (m_GradeBefore.Serialize() != settings.Serialize())
					{
						if (m_GradeUndo.size() >= 32)
							m_GradeUndo.erase(m_GradeUndo.begin());
						m_GradeUndo.push_back(m_GradeBefore);
						m_GradeRedo.clear();
					}
					m_GradeEditActive = false;
				}
			}
			ImGui::End();
		}
		if (m_Visible && !m_ColorStudioOpen && io.DisplaySize.x >= 600)
		{
			ImGui::SetNextWindowPos({12, io.DisplaySize.y - 46}, ImGuiCond_Always);
			ImGui::SetNextWindowSize({std::max(1.f, io.DisplaySize.x - 24), 34}, ImGuiCond_Always);
			if (ImGui::Begin("##ControlsHint", nullptr,
							 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove |
								 ImGuiWindowFlags_NoSavedSettings))
				ImGui::TextDisabled("WASD pan  |  Wheel zoom  |  C color studio  |  Tab hide interface  |  Esc exit");
			ImGui::End();
		}
		ImGui::Render();
	}

	void RuntimeHUD::Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width,
							uint32_t height)
	{
		if (!m_Visible || !m_Renderer)
			return;

		auto* drawData = ImGui::GetDrawData();
		if (drawData && drawData->CmdListsCount > 0)
			m_Renderer->Render(drawData, commands, framebuffer, width, height);
	}

	void RuntimeHUD::Capture(const std::filesystem::path& path, uint32_t width, uint32_t height)
	{
		m_Renderer->Capture(ImGui::GetDrawData(), path, width, height);
	}

	std::array<float, 4> RuntimeHUD::GetWidgetBounds(const std::string& name) const
	{
		return m_WidgetBounds.at(name);
	}

	bool RuntimeHUD::WantsMouseInput() const
	{
		return m_Visible && ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
	}

	bool RuntimeHUD::WantsKeyboardInput() const
	{
		return m_Visible && ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard;
	}

} // namespace Bellwether
