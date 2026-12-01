#include "Bellwether/VulkanContext.h"
#include "Bellwether/WorldRenderer.h"

#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>

namespace
{
	using namespace Bellwether;
	struct Image
	{
		std::vector<uint8_t> Bytes;
		std::vector<glm::vec4> Linear;
		float Milliseconds = 0;
	};
	Image Capture(nvrhi::IDevice* device, WorldRenderer& world, const std::filesystem::path& output = {},
				  uint32_t width = 640, uint32_t height = 400)
	{
		auto description = nvrhi::TextureDesc()
							   .setWidth(width)
							   .setHeight(height)
							   .setFormat(nvrhi::Format::RGBA8_UNORM)
							   .setIsRenderTarget(true)
							   .setInitialState(nvrhi::ResourceStates::CopySource)
							   .setKeepInitialState(true);
		auto color = device->createTexture(description);
		if (!color)
			throw std::runtime_error("Cannot create ray test color target");
		auto framebuffer = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(color));
		auto staging = device->createStagingTexture(description, nvrhi::CpuAccessMode::Read);
		auto commands = device->createCommandList();
		auto timer = device->createTimerQuery();
		if (!framebuffer || !staging || !commands || !timer)
			throw std::runtime_error("Cannot create ray capture resources");
		commands->open();
		commands->beginTimerQuery(timer);
		world.Render(commands, framebuffer, width, height);
		commands->endTimerQuery(timer);
		commands->copyTexture(staging, nvrhi::TextureSlice(), color, nvrhi::TextureSlice());
		auto hdr = world.GetHDRTexture();
		auto hdrStaging = device->createStagingTexture(hdr->getDesc(), nvrhi::CpuAccessMode::Read);
		if (!hdrStaging)
			throw std::runtime_error("Cannot create ray HDR staging");
		commands->copyTexture(hdrStaging, nvrhi::TextureSlice(), hdr, nvrhi::TextureSlice());
		commands->close();
		device->executeCommandList(commands);
		if (!device->waitForIdle())
			throw std::runtime_error("GPU lost during ray capture");
		Image image;
		image.Bytes.resize(size_t(width) * height * 4);
		image.Linear.resize(size_t(width) * height);
		size_t pitch = 0;
		auto bytes = static_cast<const uint8_t*>(
			device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
		if (!bytes)
			throw std::runtime_error("Cannot map ray output");
		for (uint32_t y = 0; y < height; y++)
			std::memcpy(image.Bytes.data() + size_t(y) * width * 4, bytes + y * pitch, width * 4);
		device->unmapStagingTexture(staging);
		bytes = static_cast<const uint8_t*>(
			device->mapStagingTexture(hdrStaging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
		if (!bytes)
			throw std::runtime_error("Cannot map ray HDR");
		bool finite = true;
		for (uint32_t y = 0; y < height; y++)
			for (uint32_t x = 0; x < width; x++)
				for (int channel = 0; channel < 4; channel++)
				{
					uint16_t bits = 0;
					std::memcpy(&bits, bytes + y * pitch + x * 8 + channel * 2, 2);
					float value = glm::unpackHalf1x16(bits);
					image.Linear[size_t(y) * width + x][channel] = value;
					finite &= std::isfinite(value) && value >= 0 && value <= 65000;
				}
		device->unmapStagingTexture(hdrStaging);
		if (!finite)
			throw std::runtime_error("Ray GI generated nonfinite or negative final HDR");
		if (!device->pollTimerQuery(timer))
			throw std::runtime_error("Ray GPU timer incomplete after idle");
		image.Milliseconds = device->getTimerQueryTime(timer) * 1000;
		if (!output.empty())
		{
			std::ofstream stream(output, std::ios::binary);
			stream << "P6\n" << width << ' ' << height << "\n255\n";
			for (size_t offset = 0; offset < image.Bytes.size(); offset += 4)
				stream.write(reinterpret_cast<const char*>(image.Bytes.data() + offset), 3);
			if (!stream)
				throw std::runtime_error("Cannot write ray GI capture");
		}
		return image;
	}
	glm::vec3 CenterMean(const Image& image)
	{
		glm::vec3 sum(0);
		int count = 0;
		for (int y = 160; y < 240; y++)
			for (int x = 260; x < 380; x++)
			{
				sum += glm::vec3(image.Linear[size_t(y) * 640 + x]);
				count++;
			}
		return sum / float(count);
	}
	RenderSettings Neutral()
	{
		RenderSettings result;
		result.CameraTarget = {0, 0, 0};
		result.CameraSize = 8;
		result.FogDensity = 0;
		result.SunRadiance = {0, 0, 0};
		result.Shadows = false;
		result.PointLights = false;
		result.AntiAliasing = false;
		result.BloomIntensity = 0;
		result.Vignette = 0;
		result.ColorGrading.Saturation = 1;
		result.ColorGrading.Contrast = 1;
		result.ColorGrading.GodRays = 0;
		result.ColorGrading.ChromaticAberration = 0;
		result.ColorGrading.FilmGrain = 0;
		result.ColorGrading.ContactShadows = 0;
		result.GIRays = 8;
		return result;
	}
} // namespace

int main(int argumentCount, char** arguments)
{
	using namespace Bellwether;
	try
	{
		if (argumentCount != 3 && argumentCount != 4)
			throw std::invalid_argument("Ray GPU tests require fixture and evidence directories");
		auto fixtures = std::filesystem::path(arguments[1]), output = std::filesystem::path(arguments[2]);
		auto fixture = ReadJson(fixtures / "Fixture.json");
		if (fixture.value("Fixture", "") != "BellwetherRayGI_v1")
			throw std::invalid_argument("Wrong ray GI fixtures");
		std::filesystem::create_directories(output);
		Json report{{"Checks", Json::array()}};
		int passed = 0, failed = 0;
		auto check = [&](bool value, const char* name)
		{
			std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
			(value ? passed : failed)++;
			report["Checks"].push_back({{"Name", name}, {"Passed", value}});
		};
		VulkanContext context(320, 200, "Bellwether software triangle-ray GI proof", true);
		report["Device"] = context.GetDeviceName();
		{
			auto device = context.GetGraphicsDevice();
			WorldRenderer world(device);
			auto settings = Neutral();
			world.LoadModel(fixtures / "Emissive.gltf");
			world.SetSettings(settings);
			check(world.GetRayTriangleCount() == 4, "Static glTF world triangles uploaded to software BVH");
			bool offscreen = true;
			for (const auto& point : fixture["WallVertices"])
			{
				auto clip = settings.GetViewProjection(1.6f) * glm::vec4(ReadVector(point), 1);
				offscreen &= clip.x / clip.w > 1;
			}
			check(offscreen, "All emissive wall vertices lie outside the raster camera frustum");
			auto baseline = Capture(device, world, output / "Raster.ppm");
			settings.RayTracedGI = true;
			world.SetSettings(settings);
			check(world.GetRayStatistics() == glm::uvec4(0), "Traversal counters initialize before first GI dispatch");
			auto emissive = Capture(device, world, output / "EmissiveBounce.ppm");
			check(world.GetRayGITexture() && world.GetRayGITexture()->getDesc().width == 160 &&
					  world.GetRayGITexture()->getDesc().height == 100,
				  "GPU compute traces quarter-resolution rays into real triangle acceleration data");
			world.LoadModel(fixtures / "Dark.gltf");
			world.SetSettings(settings);
			auto dark = Capture(device, world, output / "Occluded.ppm");
			auto bounceMean = CenterMean(emissive), darkMean = CenterMean(dark), baselineMean = CenterMean(baseline);
			check(bounceMean.r > darkMean.r + .025f && std::abs(bounceMean.g - darkMean.g) < .003f,
				  "Offscreen red emissive triangles produce colored indirect lighting on the floor");
			check(darkMean.g < baselineMean.g - .015f,
				  "Actual offscreen triangles occlude diffuse environment lighting");
			auto rayStatistics = world.GetRayStatistics();
			check(rayStatistics.x > 0 && rayStatistics.y > 0 && rayStatistics.z == 0,
				  "GPU traversal counters confirm real triangle work with no budget exhaustion");
			settings.GIRange = 1;
			world.SetSettings(settings);
			auto shortRay = Capture(device, world, output / "ShortRange.ppm");
			check(shortRay.Bytes == baseline.Bytes,
				  "Ray distance bound excludes the distant wall without fabricated occlusion");
			settings.GIRange = 24;
			settings.GIIntensity = 0;
			world.SetSettings(settings);
			check(Capture(device, world).Bytes == baseline.Bytes,
				  "Zero GI intensity exactly preserves neutral raster rendering");
			settings.GIIntensity = 1;
			world.SetSettings(settings);
			auto beforeInvalid = Capture(device, world);
			bool rejected = false;
			try
			{
				world.LoadModel(fixtures / "Missing.gltf");
			}
			catch (const std::exception&)
			{
				rejected = true;
			}
			check(rejected && world.GetRayTriangleCount() == 4 && Capture(device, world).Bytes == beforeInvalid.Bytes,
				  "Rejected replacement preserves both raster and ray geometry transactionally");
			world.LoadModel(fixtures / "Open.gltf");
			world.SetSettings(settings);
			auto open = Capture(device, world, output / "Open.ppm");
			check(world.GetRayTriangleCount() == 2 && open.Bytes == baseline.Bytes,
				  "Scene replacement removes old ray occluders and restores open-sky ambient");
			auto resized = Capture(device, world, output / "Resized.ppm", 800, 450);
			check(resized.Linear.size() == 800 * 450 && world.GetRayGITexture()->getDesc().width == 200,
				  "GI render targets resize with native viewport");
			world.LoadModel(fixtures / "ZeroAO.gltf");
			auto aoSettings = settings;
			aoSettings.SunRadiance = {4, 3.3f, 2.5f};
			aoSettings.RayTracedGI = false;
			world.SetSettings(aoSettings);
			auto aoRaster = Capture(device, world, output / "ZeroAORaster.ppm");
			aoSettings.RayTracedGI = true;
			world.SetSettings(aoSettings);
			auto aoGI = Capture(device, world, output / "ZeroAOGI.ppm");
			check(aoGI.Bytes == aoRaster.Bytes && CenterMean(aoGI).r > .05f,
				  "Zero-AO surfaces preserve direct illumination when GI is enabled");
			world.LoadModel(fixtures / "Emissive.gltf");
			auto fogSettings = settings;
			fogSettings.FogDensity = .1f;
			world.SetSettings(fogSettings);
			auto fogEmission = Capture(device, world, output / "FogEmissive.ppm");
			world.LoadModel(fixtures / "Dark.gltf");
			world.SetSettings(fogSettings);
			auto fogDark = Capture(device, world, output / "FogDark.ppm");
			check(glm::length(CenterMean(fogEmission) - CenterMean(fogDark)) < .003f,
				  "Dense atmospheric fog attenuates indirect bounce before final composition");
			std::vector<float> withoutGI, withGI;
			world.LoadModel(fixtures / "Emissive.gltf");
			for (int i = 0; i < 8; i++)
			{
				settings.RayTracedGI = false;
				world.SetSettings(settings);
				withoutGI.push_back(Capture(device, world).Milliseconds);
				settings.RayTracedGI = true;
				world.SetSettings(settings);
				withGI.push_back(Capture(device, world).Milliseconds);
			}
			std::sort(withoutGI.begin(), withoutGI.end());
			std::sort(withGI.begin(), withGI.end());
			report["FixtureGPUTimeMedianMilliseconds"] = {{"Raster", withoutGI[4]}, {"SoftwareRayGI", withGI[4]}};
			report["Backend"] = world.GetRayTracingBackend();
			report["MeanLinearRGB"] = {{"Raster", {baselineMean.r, baselineMean.g, baselineMean.b}},
									   {"OffscreenEmissive", {bounceMean.r, bounceMean.g, bounceMean.b}},
									   {"OffscreenDark", {darkMean.r, darkMean.g, darkMean.b}}};
			settings.RayTracedGI = false;
			world.SetSettings(settings);
			world.LoadModel(fixtures / "OverBudget.gltf");
			check(!world.IsRayTracingAvailable() && !world.GetRayTracingUnavailableReason().empty() &&
					  world.GetDrawCount() == 8001,
				  "Ray geometry over portable buffer budget keeps raster scene with explicit unavailable reason");
			Capture(device, world, {}, 4, 4);
			bool budgetRejected = false;
			settings.RayTracedGI = true;
			try
			{
				world.SetSettings(settings);
			}
			catch (const std::invalid_argument&)
			{
				budgetRejected = true;
			}
			check(budgetRejected && !world.GetSettings().RayTracedGI,
				  "Enabling unavailable GI reports a clear error without changing raster settings");
			world.LoadModel(fixtures / "BeyondRayBounds.gltf");
			Capture(device, world, {}, 4, 4);
			check(!world.IsRayTracingAvailable() && world.GetDrawCount() == 1 &&
					  world.GetRayTracingUnavailableReason().find("world bounds") != std::string::npos,
				  "Valid raster transforms beyond ray numerical bounds retain explicit raster fallback");
			if (argumentCount == 4)
			{
				world.Load(arguments[3]);
				auto gameSettings = Neutral();
				gameSettings.CameraTarget = {0, 1, 10};
				gameSettings.CameraSize = 24;
				gameSettings.SunRadiance = {4, 3.3f, 2.5f};
				gameSettings.Shadows = true;
				gameSettings.GIRays = 2;
				gameSettings.FogDensity = .003f;
				world.SetSettings(gameSettings);
				Capture(device, world, output / "WorldRaster.ppm", 960, 600);
				gameSettings.RayTracedGI = true;
				world.SetSettings(gameSettings);
				Capture(device, world, output / "WorldRayGI.ppm", 960, 600);
				std::vector<float> rasterTimes, rayTimes;
				for (int iteration = 0; iteration < 8; iteration++)
				{
					gameSettings.RayTracedGI = false;
					world.SetSettings(gameSettings);
					rasterTimes.push_back(Capture(device, world, {}, 960, 600).Milliseconds);
					gameSettings.RayTracedGI = true;
					world.SetSettings(gameSettings);
					rayTimes.push_back(Capture(device, world, {}, 960, 600).Milliseconds);
				}
				auto statistics = world.GetRayStatistics();
				check(world.IsRayTracingAvailable() && world.GetRayTriangleCount() > 500000 && statistics.x > 0 &&
						  statistics.z == 0,
					  "Actual source-world triangle ray tracing completes within GPU traversal budget");
				std::sort(rasterTimes.begin(), rasterTimes.end());
				std::sort(rayTimes.begin(), rayTimes.end());
				report["WorldGPUTimeMedianMilliseconds"] = {{"Raster", rasterTimes[4]}, {"SoftwareRayGI", rayTimes[4]}};
				report["WorldTriangles"] = world.GetRayTriangleCount();
				report["WorldRayStatistics"] = {
					{"Rays", statistics.x}, {"NodeVisits", statistics.y}, {"BudgetExceeded", statistics.z}};
			}
		}
		context.Shutdown();
		check(context.GetValidationErrors() == 0,
			  "NVRHI validation clean through BVH replacement, dispatch, resize and teardown");
		report["Passed"] = passed;
		report["Failed"] = failed;
		AtomicWrite(output / "RayGI.json", report.dump(2));
		std::cout << "RAY_GI_GPU_TEST_COMPLETE " << passed << " passed, " << failed << " failed\n";
		return failed ? 1 : 0;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Ray GI GPU test error: " << exception.what() << '\n';
		return 1;
	}
}
