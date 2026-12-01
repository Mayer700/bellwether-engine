#include "GraphicsSettings.h"

namespace Bellwether
{

	GraphicsQualityPreset GraphicsSettings::GetLowPreset()
	{
		GraphicsQualityPreset preset;
		preset.Name = "Low";

		preset.Rendering.Shadows = false;
		preset.Rendering.Exposure = 1.0f;

		preset.PostProcessing.Exposure = 1.0f;
		preset.PostProcessing.Contrast = 1.0f;
		preset.PostProcessing.SSAO.Enabled = false;
		preset.PostProcessing.Bloom.Enabled = false;
		preset.PostProcessing.ColorGrading.Saturation = 1.0f;
		preset.PostProcessing.ColorGrading.Vignette = 0.0f;

		preset.Lighting.SunIntensity = 1.0f;
		preset.Lighting.AmbientIntensity = 0.3f;
		preset.Lighting.FogDensity = 0.0f;
		preset.Lighting.UseAtmosphericScattering = false;

		return preset;
	}

	GraphicsQualityPreset GraphicsSettings::GetMediumPreset()
	{
		GraphicsQualityPreset preset;
		preset.Name = "Medium";

		preset.Rendering.Shadows = true;
		preset.Rendering.Exposure = 1.0f;

		preset.PostProcessing.Exposure = 1.0f;
		preset.PostProcessing.Contrast = 1.05f;
		preset.PostProcessing.SSAO.Enabled = true;
		preset.PostProcessing.SSAO.Radius = 0.5f;
		preset.PostProcessing.SSAO.Intensity = 1.2f;
		preset.PostProcessing.SSAO.SampleCount = 16;
		preset.PostProcessing.Bloom.Enabled = false;
		preset.PostProcessing.ColorGrading.Saturation = 1.0f;
		preset.PostProcessing.ColorGrading.Vignette = 0.1f;

		preset.Lighting.SunIntensity = 1.0f;
		preset.Lighting.AmbientIntensity = 0.2f;
		preset.Lighting.FogDensity = 0.00005f;
		preset.Lighting.UseAtmosphericScattering = false;

		return preset;
	}

	GraphicsQualityPreset GraphicsSettings::GetHighPreset()
	{
		GraphicsQualityPreset preset;
		preset.Name = "High";

		preset.Rendering.Shadows = true;
		preset.Rendering.Exposure = 1.0f;

		preset.PostProcessing.Exposure = 1.0f;
		preset.PostProcessing.Contrast = 1.05f;
		preset.PostProcessing.SSAO.Enabled = true;
		preset.PostProcessing.SSAO.Radius = 0.5f;
		preset.PostProcessing.SSAO.Intensity = 1.5f;
		preset.PostProcessing.SSAO.SampleCount = 32;
		preset.PostProcessing.Bloom.Enabled = true;
		preset.PostProcessing.Bloom.Threshold = 1.0f;
		preset.PostProcessing.Bloom.Intensity = 0.15f;
		preset.PostProcessing.Bloom.Iterations = 4;
		preset.PostProcessing.ColorGrading.Saturation = 1.05f;
		preset.PostProcessing.ColorGrading.Temperature = 0.0f;
		preset.PostProcessing.ColorGrading.Vignette = 0.15f;

		preset.Lighting.SunIntensity = 1.0f;
		preset.Lighting.AmbientIntensity = 0.2f;
		preset.Lighting.FogDensity = 0.0001f;
		preset.Lighting.UseAtmosphericScattering = false;

		return preset;
	}

	GraphicsQualityPreset GraphicsSettings::GetUltraPreset()
	{
		GraphicsQualityPreset preset;
		preset.Name = "Ultra";

		preset.Rendering.Shadows = true;
		preset.Rendering.Exposure = 1.0f;

		preset.PostProcessing.Exposure = 1.0f;
		preset.PostProcessing.Contrast = 1.05f;
		preset.PostProcessing.SSAO.Enabled = true;
		preset.PostProcessing.SSAO.Radius = 0.5f;
		preset.PostProcessing.SSAO.Intensity = 1.5f;
		preset.PostProcessing.SSAO.SampleCount = 64;
		preset.PostProcessing.Bloom.Enabled = true;
		preset.PostProcessing.Bloom.Threshold = 1.0f;
		preset.PostProcessing.Bloom.Intensity = 0.2f;
		preset.PostProcessing.Bloom.Iterations = 5;
		preset.PostProcessing.ColorGrading.Saturation = 1.05f;
		preset.PostProcessing.ColorGrading.Temperature = 0.0f;
		preset.PostProcessing.ColorGrading.Tint = 0.0f;
		preset.PostProcessing.ColorGrading.Vignette = 0.15f;

		preset.Lighting.SunIntensity = 1.0f;
		preset.Lighting.AmbientIntensity = 0.2f;
		preset.Lighting.FogDensity = 0.0001f;
		preset.Lighting.UseAtmosphericScattering = true;

		return preset;
	}

	void GraphicsSettings::ApplyPreset(const GraphicsQualityPreset& preset, RenderSettings& render,
									   PostProcessingSettings& post, AdvancedLightingSettings& lighting)
	{
		render = preset.Rendering;
		post = preset.PostProcessing;
		lighting = preset.Lighting;
	}

} // namespace Bellwether
