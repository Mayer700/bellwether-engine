#pragma once

#include "RenderSettings.h"
#include <imgui.h>
#include <functional>

namespace Bellwether
{

	using UIWidgetRecorder = std::function<void(const char*)>;

	inline void CopyColorStudioSettings(RenderSettings& target, const RenderSettings& source)
	{
		target.ColorGrading = source.ColorGrading;
		target.Exposure = source.Exposure;
		target.BloomIntensity = source.BloomIntensity;
		target.Vignette = source.Vignette;
		target.RayTracedGI = source.RayTracedGI;
		target.GIIntensity = source.GIIntensity;
		target.GIRange = source.GIRange;
		target.GIRays = source.GIRays;
	}

	// Labels sit above full-width controls so this works in a narrow dock or a window.
	inline bool DrawGradingSlider(const char* label, const char* key, float& value, float minimum, float maximum,
								  const char* format, const UIWidgetRecorder& record = {})
	{
		ImGui::TextUnformatted(label);
		ImGui::SetNextItemWidth(-1);
		ImGui::PushID(key);
		bool changed = ImGui::SliderFloat("##Value", &value, minimum, maximum, format, ImGuiSliderFlags_AlwaysClamp);
		if (record)
			record(key);
		ImGui::PopID();
		return changed;
	}

	inline bool DrawColorGradingControls(RenderSettings& settings, const UIWidgetRecorder& record = {})
	{
		bool changed = false;
		const char* presets[] = {"Custom",		  "Nordic Frost",	"Golden Sunset",
								 "Grim Survival", "Alpine Vibrant", "Cinematic Film"};
		int preset = settings.ColorGrading.Preset;
		ImGui::TextUnformatted("Look");
		ImGui::SetNextItemWidth(-1);
		if (ImGui::Combo("##ColorPreset", &preset, presets, 6))
		{
			if (preset)
				settings.ApplyColorPreset(preset);
			else
				settings.ColorGrading.Preset = 0;
			changed = true;
		}
		if (record)
			record("ColorPreset");
		if (ImGui::Button("Reset grade", {-1, 0}))
		{
			settings.ColorGrading = {};
			changed = true;
		}
		if (record)
			record("ResetGrade");
		ImGui::TextWrapped("Ctrl+click a slider to enter an exact value.");
		if (ImGui::CollapsingHeader("Balance", ImGuiTreeNodeFlags_DefaultOpen))
		{
			bool manual = false;
			manual |= DrawGradingSlider("Exposure", "Exposure", settings.Exposure, .05f, 8.f, "%.2f", record);
			manual |= DrawGradingSlider("Saturation", "Saturation", settings.ColorGrading.Saturation, 0.f, 2.5f, "%.2f",
										record);
			manual |= DrawGradingSlider("Temperature / cool to warm", "Temperature", settings.ColorGrading.Temperature,
										-1.f, 1.f, "%.2f", record);
			manual |= DrawGradingSlider("Tint / green to magenta", "Tint", settings.ColorGrading.Tint, -1.f, 1.f,
										"%.2f", record);
			manual |=
				DrawGradingSlider("Contrast", "Contrast", settings.ColorGrading.Contrast, .5f, 2.5f, "%.2f", record);
			if (manual)
				settings.ColorGrading.Preset = 0;
			changed |= manual;
		}
		if (ImGui::CollapsingHeader("Shadows, midtones & highlights"))
		{
			bool manual = false;
			ImGui::TextUnformatted("Shadow lift / RGB");
			ImGui::SetNextItemWidth(-1);
			manual |= ImGui::SliderFloat3("##Lift", &settings.ColorGrading.Lift.x, -.5f, .5f, "%.2f",
										  ImGuiSliderFlags_AlwaysClamp);
			ImGui::TextUnformatted("Midtone gamma / RGB");
			ImGui::SetNextItemWidth(-1);
			manual |= ImGui::SliderFloat3("##Gamma", &settings.ColorGrading.Gamma.x, .2f, 3.f, "%.2f",
										  ImGuiSliderFlags_AlwaysClamp);
			ImGui::TextUnformatted("Highlight gain / RGB");
			ImGui::SetNextItemWidth(-1);
			manual |= ImGui::SliderFloat3("##Gain", &settings.ColorGrading.Gain.x, 0.f, 3.f, "%.2f",
										  ImGuiSliderFlags_AlwaysClamp);
			if (manual)
				settings.ColorGrading.Preset = 0;
			changed |= manual;
		}
		if (ImGui::CollapsingHeader("Optics & atmosphere"))
		{
			changed |=
				DrawGradingSlider("Sun shafts", "SunShafts", settings.ColorGrading.GodRays, 0.f, 1.5f, "%.2f", record);
			changed |= DrawGradingSlider("Shadow-map contact approximation", "ContactShadows",
										 settings.ColorGrading.ContactShadows, 0.f, 1.5f, "%.2f", record);
			changed |= DrawGradingSlider("Bloom", "Bloom", settings.BloomIntensity, 0.f, .8f, "%.2f", record);
			changed |= DrawGradingSlider("Vignette", "Vignette", settings.Vignette, 0.f, .6f, "%.2f", record);
			changed |= DrawGradingSlider("Chromatic aberration", "Aberration",
										 settings.ColorGrading.ChromaticAberration, 0.f, .01f, "%.4f", record);
			changed |= DrawGradingSlider("Film grain", "FilmGrain", settings.ColorGrading.FilmGrain, 0.f, .05f, "%.3f",
										 record);
		}
		if (ImGui::CollapsingHeader("Geometry ray-traced illumination"))
		{
			changed |= ImGui::Checkbox("Enable indirect lighting", &settings.RayTracedGI);
			if (record)
				record("RayTracedGI");
			ImGui::TextWrapped(
				"Software BVH tracing against scene geometry. More rays and longer distances increase GPU cost.");
			ImGui::BeginDisabled(!settings.RayTracedGI);
			changed |= DrawGradingSlider("Indirect light intensity", "GIIntensity", settings.GIIntensity, 0.f, 4.f,
										 "%.2f", record);
			changed |= DrawGradingSlider("Trace distance (m)", "GIRange", settings.GIRange, .5f, 100.f, "%.1f", record);
			ImGui::TextUnformatted("Rays per sample");
			ImGui::SetNextItemWidth(-1);
			changed |= ImGui::SliderInt("##GIRays", &settings.GIRays, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp);
			ImGui::EndDisabled();
		}
		return changed;
	}

} // namespace Bellwether
