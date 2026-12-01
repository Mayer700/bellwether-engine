#include "Bellwether/Scene.h"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace Bellwether;
static int s_Passed = 0;
static void Check(bool value, const char* name)
{
	if (!value)
		throw std::runtime_error(name);
	++s_Passed;
}
template <typename Function> static void Reject(Function function, const char* name)
{
	try
	{
		function();
	}
	catch (const std::exception&)
	{
		++s_Passed;
		return;
	}
	throw std::runtime_error(name);
}
int main()
{
	try
	{
		RenderSettings settings;
		settings.ColorGrading.Lift = {.01f, -.1f, .2f};
		settings.ColorGrading.Gamma = {.8f, 1.1f, 1.3f};
		settings.ColorGrading.Gain = {1.2f, .9f, 1.1f};
		settings.RayTracedGI = true;
		settings.GIIntensity = 1.5f;
		settings.GIRange = 40;
		settings.GIRays = 4;
		Check(RenderSettings::Deserialize(settings.Serialize()).Serialize() == settings.Serialize(),
			  "Grade and GI roundtrip");
		Scene scene;
		scene.ApplyCommands(Json::array({{{"Operation", "SetRendererSettings"}, {"Settings", settings.Serialize()}}}));
		auto before = scene.Serialize();
		Scene restored;
		restored.Deserialize(before);
		Check(restored.Serialize() == before, "Scene persists grade/GI");
		for (const auto& invalid :
			 {Json{{"ColorLift", {-2, 0, 0}}}, Json{{"ColorGamma", {0, 1, 1}}}, Json{{"ColorGain", {1, 5, 1}}},
			  Json{{"ColorGamma", {1, 1}}}, Json{{"ColorLift", {"bad", 0, 0}}}, Json{{"ColorPreset", 6}},
			  Json{{"ColorPreset", 4294967296ULL}}, Json{{"GIRays", 0}}, Json{{"GIRays", 9}}, Json{{"GIRays", 2.5}},
			  Json{{"GIRays", 4294967296ULL}}, Json{{"GIIntensity", -1}}, Json{{"GIRange", 101}},
			  Json{{"RayTracedGI", 1}}})
		{
			Reject(
				[&]
				{ scene.ApplyCommands(Json::array({{{"Operation", "SetRendererSettings"}, {"Settings", invalid}}})); },
				"Invalid renderer command accepted");
			Check(scene.Serialize() == before, "Invalid renderer command lost scene state");
		}
		for (int preset = 0; preset <= 5; ++preset)
		{
			RenderSettings fresh, used;
			fresh.ApplyColorPreset(preset);
			used.ApplyColorPreset(3);
			used.ApplyColorPreset(5);
			used.ApplyColorPreset(preset);
			Check(fresh.Serialize() == used.Serialize(), "Presets depend on previous selection");
		}
		Reject([&] { settings.ApplyColorPreset(6); }, "Invalid preset accepted");
		for (float invalid : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
		{
			Reject([&] { RenderSettings::CreateTimeOfDay(invalid); }, "Invalid clock accepted");
			settings.ColorGrading.Gamma.x = invalid;
			Reject([&] { settings.Validate(); }, "Nonfinite gamma accepted");
		}
		std::cout << "RENDER_SETTINGS_TEST_COMPLETE " << s_Passed << " passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << "FAIL " << error.what() << '\n';
		return 1;
	}
}
