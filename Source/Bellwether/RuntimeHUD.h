#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <array>
#include <functional>
#include <map>
#include <vector>
#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>
#include "RenderSettings.h"

struct GLFWwindow;
struct ImGuiIO;

namespace Bellwether
{
	class UIRenderer;

	struct RuntimeTelemetry
	{
		float FPS = 0.0f;
		float FrameTimeMs = 0.0f;
		glm::vec3 CameraTarget{0.0f};
		float CameraSize = 24.0f;
		float TimeOfDayHours = 12.0f;
		bool ShadowsEnabled = true;
		size_t TotalInstances = 0;
		size_t VisibleInstances = 0;
		bool AntiAliasing = true;
		float BloomIntensity = 0.20f;
		bool PointLights = true;
		std::string DeviceName;
	};

	struct RuntimeHUDAction
	{
		bool AdvanceTime = false;
		bool ToggleShadows = false;
		bool ToggleAntiAliasing = false;
		bool ToggleBloom = false;
		bool TogglePointLights = false;
		bool RecenterCamera = false;
		float ZoomStep = 0.0f;
		int ApplyPreset = -1;
	};

	class RuntimeHUD
	{
	  public:
		RuntimeHUD(GLFWwindow* window, nvrhi::IDevice* device);
		~RuntimeHUD();

		RuntimeHUD(const RuntimeHUD&) = delete;
		RuntimeHUD& operator=(const RuntimeHUD&) = delete;

		void Frame(const RuntimeTelemetry& telemetry, RenderSettings& settings,
				   const std::function<void(ImGuiIO&)>& injectInput = {});
		void Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width, uint32_t height);
		void Capture(const std::filesystem::path& path, uint32_t width, uint32_t height);
		std::array<float, 4> GetWidgetBounds(const std::string& name) const;
		bool WantsMouseInput() const;
		bool WantsKeyboardInput() const;
		void SetError(const std::string& message);
		const std::string& GetError() const
		{
			return m_Error;
		}

		bool IsVisible() const
		{
			return m_Visible;
		}
		void SetVisible(bool visible)
		{
			m_Visible = visible;
		}
		void ToggleVisible()
		{
			m_Visible = !m_Visible;
		}

		bool IsColorStudioOpen() const
		{
			return m_ColorStudioOpen;
		}
		void SetColorStudioOpen(bool open)
		{
			m_ColorStudioOpen = open;
		}
		void ToggleColorStudio()
		{
			m_ColorStudioOpen = !m_ColorStudioOpen;
		}

		RuntimeHUDAction ConsumeActions();

	  private:
		GLFWwindow* m_Window = nullptr;
		std::unique_ptr<UIRenderer> m_Renderer;
		bool m_Visible = true;
		bool m_ColorStudioOpen = false;
		bool m_ShowDiagnostics = false;
		std::string m_Error;
		bool m_GradeHistoryInitialized = false, m_GradeEditActive = false;
		RenderSettings m_GradeBefore, m_GradeReference;
		std::vector<RenderSettings> m_GradeUndo, m_GradeRedo;
		std::map<std::string, std::array<float, 4>> m_WidgetBounds;
		RuntimeHUDAction m_PendingAction;
	};

} // namespace Bellwether
