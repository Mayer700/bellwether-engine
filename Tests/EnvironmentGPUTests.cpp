#include "Bellwether/VulkanContext.h"
#include "Bellwether/WorldRenderer.h"

#include <glm/gtc/packing.hpp>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>

namespace
{
	using namespace Bellwether;
	struct Image
	{
		uint32_t Width = 0, Height = 0;
		std::vector<unsigned char> Bytes;
		std::vector<glm::vec4> Linear;
	};

	Image Capture(nvrhi::IDevice* device, WorldRenderer& world, const std::filesystem::path& path, uint32_t width = 640,
				  uint32_t height = 400)
	{
		auto descriptor = nvrhi::TextureDesc()
							  .setWidth(width)
							  .setHeight(height)
							  .setFormat(nvrhi::Format::RGBA8_UNORM)
							  .setIsRenderTarget(true)
							  .setInitialState(nvrhi::ResourceStates::CopySource)
							  .setKeepInitialState(true);
		auto color = device->createTexture(descriptor);
		if (!color)
			throw std::runtime_error("Cannot allocate environment output");
		auto framebuffer = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(color));
		auto staging = device->createStagingTexture(descriptor, nvrhi::CpuAccessMode::Read);
		auto commands = device->createCommandList();
		if (!framebuffer || !staging || !commands)
			throw std::runtime_error("Cannot create environment capture resources");
		commands->open();
		world.Render(commands, framebuffer, width, height);
		commands->copyTexture(staging, nvrhi::TextureSlice(), color, nvrhi::TextureSlice());
		auto hdr = world.GetHDRTexture();
		auto hdrStaging = device->createStagingTexture(hdr->getDesc(), nvrhi::CpuAccessMode::Read);
		if (!hdrStaging)
			throw std::runtime_error("Cannot allocate environment HDR staging");
		commands->copyTexture(hdrStaging, nvrhi::TextureSlice(), hdr, nvrhi::TextureSlice());
		commands->close();
		device->executeCommandList(commands);
		if (!device->waitForIdle())
			throw std::runtime_error("Device lost during environment capture");
		Image image;
		image.Width = width;
		image.Height = height;
		image.Bytes.resize(size_t(width) * height * 4);
		image.Linear.resize(size_t(width) * height);
		size_t pitch = 0;
		auto bytes = static_cast<const unsigned char*>(
			device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
		if (!bytes)
			throw std::runtime_error("Cannot map environment output");
		for (uint32_t row = 0; row < height; row++)
			std::memcpy(image.Bytes.data() + size_t(row) * width * 4, bytes + row * pitch, width * 4);
		device->unmapStagingTexture(staging);
		bytes = static_cast<const unsigned char*>(
			device->mapStagingTexture(hdrStaging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
		if (!bytes)
			throw std::runtime_error("Cannot map environment HDR output");
		bool valid = true;
		for (uint32_t row = 0; row < height; row++)
			for (uint32_t x = 0; x < width; x++)
				for (int channel = 0; channel < 4; channel++)
				{
					uint16_t half = 0;
					std::memcpy(&half, bytes + row * pitch + x * 8 + channel * 2, 2);
					float value = glm::unpackHalf1x16(half);
					image.Linear[size_t(row) * width + x][channel] = value;
					valid &= std::isfinite(value) && value >= 0 && value <= 65000;
				}
		device->unmapStagingTexture(hdrStaging);
		if (!valid)
			throw std::runtime_error("Environment produced invalid HDR radiance");
		if (!path.empty())
		{
			std::ofstream stream(path, std::ios::binary);
			stream << "P6\n" << width << " " << height << "\n255\n";
			for (size_t offset = 0; offset < image.Bytes.size(); offset += 4)
				stream.write(reinterpret_cast<const char*>(image.Bytes.data() + offset), 3);
			if (!stream)
				throw std::runtime_error("Cannot write environment capture");
		}
		return image;
	}

	glm::vec3 Sample(const Image& image, const RenderSettings& settings, glm::vec3 position)
	{
		auto clip = settings.GetViewProjection(float(image.Width) / image.Height) * glm::vec4(position, 1);
		int x = int((clip.x / clip.w * .5f + .5f) * image.Width), y = int((.5f - clip.y / clip.w * .5f) * image.Height);
		if (x < 0 || x >= int(image.Width) || y < 0 || y >= int(image.Height))
			throw std::runtime_error("Environment probe outside image");
		return glm::vec3(image.Linear[size_t(y) * image.Width + x]);
	}

	bool Near(glm::vec3 actual, glm::vec3 expected, float tolerance = .01f)
	{
		return glm::all(glm::lessThanEqual(glm::abs(actual - expected), glm::vec3(tolerance)));
	}
} // namespace

int main(int argumentCount, char** arguments)
{
	using namespace Bellwether;
	try
	{
		if (argumentCount != 3)
			throw std::invalid_argument("Environment GPU tests require fixture and evidence directories");
		auto root = std::filesystem::path(arguments[1]), output = std::filesystem::path(arguments[2]);
		if (ReadJson(root / "Fixture.json").value("Fixture", "") != "BellwetherEnvironment_v1")
			throw std::invalid_argument("Wrong environment fixture directory");
		std::filesystem::create_directories(output);
		Json report{{"Checks", Json::array()}};
		int passed = 0, failed = 0;
		auto check = [&](bool value, const char* name)
		{
			std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
			(value ? passed : failed)++;
			report["Checks"].push_back({{"Name", name}, {"Passed", value}});
		};
		VulkanContext context(320, 200, "Bellwether HDR environment verification", true);
		report["Device"] = context.GetDeviceName();
		{
			auto device = context.GetGraphicsDevice();
			WorldRenderer world(device);
			world.LoadModel(root / "Spheres.gltf");
			RenderSettings settings;
			settings.CameraTarget = {0, 1, 12};
			settings.CameraSize = 16;
			settings.SunRadiance = {0, 0, 0};
			settings.Shadows = false;
			settings.FogDensity = 0;
			world.SetSettings(settings);
			auto fallback = Capture(device, world, output / "Fallback.ppm");
			check(!world.HasEnvironment(), "Renderer begins with explicit hemisphere fallback");
			bool rejectedNoEnvironment = false;
			try
			{
				world.SetEnvironmentParameters(1, 0);
			}
			catch (const std::logic_error&)
			{
				rejectedNoEnvironment = true;
			}
			check(rejectedNoEnvironment, "Changing absent environment parameters reports an error");
			world.LoadEnvironment(root / "Constant.hdr");
			auto constant = Capture(device, world, output / "Constant.ppm");
			check(world.HasEnvironment() &&
					  world.GetEnvironmentSkyTexture()->getDesc().dimension == nvrhi::TextureDimension::TextureCube &&
					  world.GetEnvironmentSpecularTexture()->getDesc().mipLevels == 7 &&
					  world.GetEnvironmentBRDFTexture()->getDesc().format == nvrhi::Format::RG16_FLOAT,
				  "HDR sky, diffuse cube, seven GGX levels and BRDF LUT uploaded");
			check(Near(glm::vec3(constant.Linear[0]), {.5f, 1, 2}), "Visible sky retains source HDR radiance");
			check(constant.Bytes != fallback.Bytes, "IBL changes native rendered surface response");
			world.SetEnvironmentParameters(.5f, 0);
			auto half = Capture(device, world, {});
			bool linearIntensity = true;
			for (size_t pixel = 0; pixel < half.Linear.size(); pixel += 31)
				linearIntensity &= Near(glm::vec3(half.Linear[pixel]) * 2.f, glm::vec3(constant.Linear[pixel]), .003f);
			check(linearIntensity, "Environment intensity scales HDR sky and surface radiance linearly");
			world.SetEnvironmentParameters(0, 0);
			auto zero = Capture(device, world, {});
			bool zeroEnergy = true;
			for (auto pixel : zero.Linear)
				zeroEnergy &= glm::all(glm::lessThan(glm::vec3(pixel), glm::vec3(.0001f)));
			check(zeroEnergy, "Zero intensity supplies no hidden ambient or sky energy");
			world.SetEnvironmentParameters(1, 0);
			for (const char* name :
				 {"Missing.hdr", "Truncated.hdr", "TruncatedFlat.hdr", "NotHDR.hdr", "BadRatio.hdr", "Excessive.hdr"})
			{
				bool rejected = false;
				try
				{
					world.LoadEnvironment(root / name);
				}
				catch (const std::exception&)
				{
					rejected = true;
				}
				check(rejected && Capture(device, world, {}).Bytes == constant.Bytes,
					  (std::string("Invalid HDR preserves previous GPU environment: ") + name).c_str());
			}
			bool rejectedParameter = false;
			try
			{
				world.SetEnvironmentParameters(std::numeric_limits<float>::quiet_NaN(), 0);
			}
			catch (const std::invalid_argument&)
			{
				rejectedParameter = true;
			}
			check(rejectedParameter && Capture(device, world, {}).Bytes == constant.Bytes,
				  "Invalid environment parameters preserve rendered result");
			world.LoadEnvironment(root / "Directional.hdr");
			auto directional = Capture(device, world, output / "Directional.ppm");
			auto view = glm::normalize(settings.CameraTarget - settings.GetCameraPosition());
			auto source = EnvironmentImage::Load(root / "Directional.hdr");
			check(Near(glm::vec3(directional.Linear[0]), source.Sample(view), .015f),
				  "GPU cube sky orientation agrees with analytical panorama lookup");
			world.SetEnvironmentParameters(1, 3.14159265358979323846f);
			auto rotated = Capture(device, world, output / "Rotated.ppm");
			check(Near(glm::vec3(rotated.Linear[0]), source.Sample({-view.x, view.y, -view.z}), .015f) &&
					  directional.Bytes != rotated.Bytes,
				  "Environment yaw rotates visible sky and material reflections together");
			world.LoadEnvironment(root / "WinterSky.hdr");
			auto winter = Capture(device, world, output / "WinterSky.ppm");
			bool materialResponse = true;
			for (int metal = 0; metal < 2; metal++)
			{
				auto smooth = Sample(winter, settings, {-5.6f, 1, metal * 3.5f + 10});
				auto rough = Sample(winter, settings, {5.6f, 1, metal * 3.5f + 10});
				materialResponse &= glm::length(smooth - rough) > .01f;
			}
			check(materialResponse, "Roughness changes reflected IBL for dielectrics and metals");
			auto resized = Capture(device, world, output / "Resized.ppm", 800, 450);
			check(resized.Linear.size() == 800 * 450 && world.GetHDRTexture()->getDesc().width == 800,
				  "HDR environment survives target resize");
			world.ClearEnvironment();
			check(!world.HasEnvironment() && Capture(device, world, output / "Restored.ppm").Bytes == fallback.Bytes,
				  "Clearing HDR environment exactly restores previous fallback rendering");
		}
		context.Shutdown();
		check(context.GetValidationErrors() == 0,
			  "NVRHI validation remains clean through environment replacement and teardown");
		report["Passed"] = passed;
		report["Failed"] = failed;
		AtomicWrite(output / "Environment.json", report.dump(2));
		std::cout << "ENVIRONMENT_GPU_TEST_COMPLETE " << passed << " passed, " << failed << " failed\n";
		return failed ? 1 : 0;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Environment GPU test error: " << exception.what() << '\n';
		return 1;
	}
}
