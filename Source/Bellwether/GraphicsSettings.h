#pragma once

#include "RenderSettings.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <string>

namespace Bellwether
{

	struct SSAOSettings
	{
		float Radius = 0.5f;
		float Bias = 0.025f;
		float Intensity = 1.5f;
		uint32_t SampleCount = 32;
		bool Enabled = true;
	};

	struct BloomSettings
	{
		float Threshold = 1.0f;
		float Knee = 0.5f;
		float Intensity = 0.2f;
		uint32_t Iterations = 5;
		bool Enabled = true;
	};

	struct ColorGradingSettings
	{
		float Saturation = 1.0f;
		float Temperature = 0.0f;
		float Tint = 0.0f;
		float Vignette = 0.15f;
	};

	struct PostProcessingSettings
	{
		float Exposure = 1.0f;
		float Contrast = 1.05f;
		SSAOSettings SSAO;
		BloomSettings Bloom;
		ColorGradingSettings ColorGrading;
	};

	struct AdvancedLightingSettings
	{
		float SunIntensity = 1.0f;
		glm::vec3 SunColor{1.0f, 0.98f, 0.95f};
		float AmbientIntensity = 0.2f;
		glm::vec3 AmbientColor{0.32f, 0.43f, 0.59f};
		float FogDensity = 0.0001f;
		glm::vec3 FogColor{0.25f, 0.36f, 0.5f};
		bool UseAtmosphericScattering = false;
	};

	struct GraphicsQualityPreset
	{
		std::string Name;
		RenderSettings Rendering;
		PostProcessingSettings PostProcessing;
		AdvancedLightingSettings Lighting;
	};

	class GraphicsSettings
	{
	  public:
		static GraphicsQualityPreset GetLowPreset();
		static GraphicsQualityPreset GetMediumPreset();
		static GraphicsQualityPreset GetHighPreset();
		static GraphicsQualityPreset GetUltraPreset();

		static void ApplyPreset(const GraphicsQualityPreset& preset, RenderSettings& render,
								PostProcessingSettings& post, AdvancedLightingSettings& lighting);
	};

} // namespace Bellwether
