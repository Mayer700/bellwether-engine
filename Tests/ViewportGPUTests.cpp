#include "Bellwether/VulkanContext.h"
#include "Bellwether/WorldRenderer.h"
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace Bellwether;
int main(int argc, char** argv)
{
	try
	{
		if (argc != 2)
			throw std::invalid_argument("Expected model fixture directory");
		int passed = 0;
		auto check = [&](bool value, const char* text)
		{
			if (!value)
				throw std::runtime_error(text);
			++passed;
		};
		VulkanContext context(512, 320, "Viewport verification", true);
		{
			auto device = context.GetGraphicsDevice();
			WorldRenderer world(device);
			world.LoadModel(std::filesystem::path(argv[1]) / "Materials.glb");
			RenderSettings settings;
			settings.CameraTarget = {0, 0, 12};
			settings.CameraSize = 18;
			settings.AntiAliasing = false;
			settings.ColorGrading.FilmGrain = 0;
			world.SetSettings(settings);
			auto desc = nvrhi::TextureDesc()
							.setWidth(512)
							.setHeight(320)
							.setFormat(nvrhi::Format::RGBA8_UNORM)
							.setIsRenderTarget(true)
							.setInitialState(nvrhi::ResourceStates::CopySource)
							.setKeepInitialState(true);
			auto output = device->createTexture(desc);
			auto framebuffer = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(output));
			auto staging = device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
			auto commands = device->createCommandList();
			if (!output || !framebuffer || !staging || !commands)
				throw std::runtime_error("Cannot allocate viewport proof");
			commands->open();
			commands->clearTextureFloat(output, nvrhi::AllSubresources, nvrhi::Color(1, 0, 1, 1));
			world.Render(commands, framebuffer, 256, 160, 128, 80);
			commands->copyTexture(staging, nvrhi::TextureSlice(), output, nvrhi::TextureSlice());
			commands->close();
			device->executeCommandList(commands);
			if (!device->waitForIdle())
				throw std::runtime_error("Device lost in viewport proof");
			size_t pitch = 0;
			auto pixels = static_cast<const unsigned char*>(
				device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
			if (!pixels)
				throw std::runtime_error("Cannot map viewport proof");
			size_t borderErrors = 0, interiorChanges = 0;
			for (uint32_t y = 0; y < 320; ++y)
				for (uint32_t x = 0; x < 512; ++x)
				{
					auto p = pixels + size_t(y) * pitch + size_t(x) * 4;
					bool unchanged = p[0] == 255 && p[1] == 0 && p[2] == 255;
					if (x < 128 || x >= 384 || y < 80 || y >= 240)
						borderErrors += !unchanged;
					else
						interiorChanges += !unchanged;
				}
			device->unmapStagingTexture(staging);
			check(borderErrors == 0, "Viewport writes outside dock canvas");
			check(interiorChanges == 256 * 160, "Viewport does not fill dock canvas");
		}
		bool rejected = false;
		try
		{
			context.SetWorldViewport(0, 0, 0, 100);
		}
		catch (const std::invalid_argument&)
		{
			rejected = true;
		}
		check(rejected, "Zero viewport accepted");
		context.SetWorldViewport(30, 40, 200, 120);
		check(context.RenderFrame(), "Viewport frame failed");
		context.ClearWorldViewport();
		unsigned calls = 0;
		context.SetOverlayRenderer(
			[&](nvrhi::ICommandList*, nvrhi::IFramebuffer*, uint32_t width, uint32_t height)
			{
				++calls;
				if (width != 512 || height != 320)
					throw std::runtime_error("Wrong overlay dimensions");
				throw std::runtime_error("Injected overlay failure");
			});
		rejected = false;
		try
		{
			context.RenderFrame();
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		check(rejected && calls == 1, "Overlay failure was not reported");
		context.SetOverlayRenderer({});
		check(context.RenderFrame(), "Acquired frame not recovered after overlay failure");
		context.Shutdown();
		check(context.GetWindow() == nullptr && context.GetGraphicsDevice() == nullptr,
			  "Shutdown retains raw device pointers");
		check(context.GetValidationErrors() == 0, "Viewport/overlay lifecycle produced validation errors");
		std::cout << "VIEWPORT_GPU_TEST_COMPLETE " << passed << " passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << "Viewport GPU test error: " << error.what() << '\n';
		return 1;
	}
}
