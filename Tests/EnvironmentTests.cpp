#include "Bellwether/EnvironmentMap.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
	int s_Passed = 0, s_Failed = 0;
	void Check(bool condition, const std::string& name)
	{
		std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
		(condition ? s_Passed : s_Failed)++;
	}
	template <typename Operation> void Reject(Operation&& operation, const std::string& name)
	{
		bool rejected = false;
		try
		{
			operation();
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		Check(rejected, name);
	}
	bool Near(glm::vec3 actual, glm::vec3 expected, float tolerance = .005f)
	{
		return glm::all(glm::lessThanEqual(glm::abs(actual - expected), glm::vec3(tolerance)));
	}
} // namespace

int main(int argumentCount, char** arguments)
{
	using namespace Bellwether;
	try
	{
		if (argumentCount != 2)
			throw std::invalid_argument("Environment tests require generated fixtures");
		auto root = std::filesystem::path(arguments[1]);
		auto constant = EnvironmentImage::Load(root / "Constant.hdr");
		Check(constant.Width == 32 && constant.Height == 16 && Near(constant.Pixels.at(0), {.5f, 1, 2}),
			  "Radiance RLE decode retains linear HDR values above one");
		auto flat = EnvironmentImage::Load(root / "Flat.hdr");
		Check(flat.Width == 4 && Near(flat.Pixels.at(7), {.5f, 1, 2}), "Flat RGBE decode");
		auto flatWide = EnvironmentImage::Load(root / "FlatWide.hdr");
		Check(flatWide.Width == 32 && flatWide.Pixels == constant.Pixels, "Wide flat RGBE matches RLE pixels exactly");
		for (const char* name : {"Truncated.hdr", "TruncatedFlat.hdr", "Trailing.hdr", "NotHDR.hdr", "BadRatio.hdr",
								 "Excessive.hdr", "Missing.hdr"})
			Reject([&] { EnvironmentImage::Load(root / name); }, std::string("Reject environment ") + name);
		Reject([&] { constant.Sample({0, 0, 0}); }, "Reject zero sample direction");
		Reject([&] { constant.Sample({std::numeric_limits<float>::infinity(), 0, 0}); }, "Reject nonfinite direction");
		auto invalid = constant;
		invalid.Pixels[0].x = std::numeric_limits<float>::quiet_NaN();
		Reject([&] { invalid.Validate(); }, "Reject nonfinite environment radiance");
		invalid = constant;
		invalid.Pixels[0].y = -1;
		Reject([&] { invalid.Validate(); }, "Reject negative environment radiance");
		invalid = constant;
		invalid.Pixels.pop_back();
		Reject([&] { invalid.Validate(); }, "Reject inconsistent image dimensions");
		EnvironmentBakeOptions options;
		options.SkySize = 16;
		options.DiffuseSize = 4;
		options.SpecularSize = 16;
		options.BRDFSize = 16;
		options.Samples = 256;
		auto badOptions = options;
		badOptions.SpecularSize = 17;
		Reject([&] { badOptions.Validate(); }, "Reject nonpower-of-two convolution size");
		badOptions = options;
		badOptions.Samples = 100000;
		Reject([&] { badOptions.Validate(); }, "Reject unbounded convolution samples");
		Reject([&] { EnvironmentCubeDirection(6, 0, 0); }, "Reject invalid cube face");
		Reject([&] { EnvironmentCubeDirection(0, 2, 0); }, "Reject cube coordinates outside face");
		std::array<glm::vec3, 6> axes{glm::vec3(1, 0, 0),  glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0),
									  glm::vec3(0, -1, 0), glm::vec3(0, 0, 1),	glm::vec3(0, 0, -1)};
		bool axesCorrect = true;
		for (uint32_t face = 0; face < 6; face++)
			axesCorrect &= Near(EnvironmentCubeDirection(face, 0, 0), axes[face]);
		Check(axesCorrect, "Vulkan cube face center direction conventions");
		auto lighting = EnvironmentLighting::Bake(constant, options);
		bool energy = true;
		for (const auto* cube : {&lighting.Sky, &lighting.Diffuse})
			for (const auto& face : cube->Faces)
				for (auto value : face)
					energy &= Near(glm::vec3(value), {.5f, 1, 2});
		for (const auto& level : lighting.Specular)
			for (const auto& face : level.Faces)
				for (auto value : face)
					energy &= Near(glm::vec3(value), {.5f, 1, 2});
		Check(energy, "Constant environment conserves energy in sky, diffuse and every GGX mip");
		Check(lighting.Specular.size() == 5 && lighting.Specular.back().Size == 1 && lighting.BRDF.size() == 256,
			  "Complete specular mip chain and BRDF lookup dimensions");
		bool brdfFinite = true;
		for (auto value : lighting.BRDF)
			brdfFinite &= std::isfinite(value.x) && std::isfinite(value.y) && value.x >= 0 && value.y >= 0 &&
						  value.x + value.y <= 1.05f;
		Check(brdfFinite, "Integrated BRDF finite, nonnegative and energy bounded");
		auto smoothNormal = lighting.BRDF[15];
		Check(smoothNormal.x > .99f && smoothNormal.y < .001f, "Smooth normal-incidence BRDF tends to Fresnel F0");
		auto directional = EnvironmentImage::Load(root / "Directional.hdr");
		Check(directional.Sample({1, 0, 0}).r > directional.Sample({-1, 0, 0}).r + 1.4f &&
				  directional.Sample({0, 1, 0}).g > directional.Sample({0, -1, 0}).g + .75f,
			  "Panorama longitude and latitude orientation");
		Check(Near(directional.Sample({-1, 0, .00001f}), directional.Sample({-1, 0, -.00001f})),
			  "Longitude sampling wraps across seam");
		auto directionalBake = EnvironmentLighting::Bake(directional, options);
		bool analytical = true;
		for (uint32_t face = 0; face < 6; face++)
			for (uint32_t y = 0; y < options.DiffuseSize; y++)
				for (uint32_t x = 0; x < options.DiffuseSize; x++)
				{
					auto normal = EnvironmentCubeDirection(face, (x + .5f) * 2 / options.DiffuseSize - 1,
														   (y + .5f) * 2 / options.DiffuseSize - 1);
					auto expected = glm::vec3(1, .6f, .3f) + glm::vec3(.75f, .4f, .2f) * normal * (2.f / 3.f);
					analytical &= Near(glm::vec3(directionalBake.Diffuse.Faces[face][y * options.DiffuseSize + x]),
									   expected, .022f);
				}
		Check(analytical, "Cosine convolution agrees with analytical constant-plus-directional radiance");
		auto repeated = EnvironmentLighting::Bake(directional, options);
		Check(repeated.BRDF == directionalBake.BRDF && repeated.Specular[3].Faces == directionalBake.Specular[3].Faces,
			  "Environment convolution is deterministic");
	}
	catch (const std::exception& exception)
	{
		std::cerr << "FAIL unhandled environment test: " << exception.what() << '\n';
		++s_Failed;
	}
	std::cout << "ENVIRONMENT_TEST_COMPLETE " << s_Passed << " passed, " << s_Failed << " failed\n";
	return s_Failed ? 1 : 0;
}
