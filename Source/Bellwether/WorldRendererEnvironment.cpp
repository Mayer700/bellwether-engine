#include "WorldRenderer.h"

#include <glm/gtc/packing.hpp>
#include <cmath>
#include <stdexcept>

namespace Bellwether
{

	WorldRenderer::EnvironmentGPU WorldRenderer::UploadEnvironment(const EnvironmentLighting& lighting)
	{
		auto commands = m_Device->createCommandList(nvrhi::CommandListParameters().setEnableImmediateExecution(false));
		if (!commands)
			throw std::runtime_error("Cannot create HDR environment upload commands");
		commands->open();
		auto cube = [&](const std::vector<EnvironmentCubeLevel>& levels, const char* name)
		{
			auto texture = m_Device->createTexture(nvrhi::TextureDesc()
													   .setWidth(levels.at(0).Size)
													   .setHeight(levels.at(0).Size)
													   .setDimension(nvrhi::TextureDimension::TextureCube)
													   .setArraySize(6)
													   .setMipLevels(static_cast<uint32_t>(levels.size()))
													   .setFormat(nvrhi::Format::RGBA16_FLOAT)
													   .setInitialState(nvrhi::ResourceStates::ShaderResource)
													   .setKeepInitialState(true)
													   .setDebugName(name));
			if (!texture)
				throw std::runtime_error(std::string("Cannot allocate environment cube: ") + name);
			for (uint32_t mip = 0; mip < levels.size(); mip++)
			{
				const auto& level = levels[mip];
				for (uint32_t face = 0; face < 6; face++)
				{
					std::vector<uint16_t> half(level.Faces[face].size() * 4);
					for (size_t pixel = 0; pixel < level.Faces[face].size(); pixel++)
						for (int channel = 0; channel < 4; channel++)
							half[pixel * 4 + channel] = glm::packHalf1x16(level.Faces[face][pixel][channel]);
					commands->writeTexture(texture, face, mip, half.data(), level.Size * 8);
				}
			}
			return texture;
		};
		EnvironmentGPU result;
		result.Sky = cube({lighting.Sky}, "HDR environment sky");
		result.Diffuse = cube({lighting.Diffuse}, "Cosine diffuse environment");
		result.Specular = cube(lighting.Specular, "GGX prefiltered environment");
		result.SpecularLevels = static_cast<uint32_t>(lighting.Specular.size());
		result.BRDF = m_Device->createTexture(nvrhi::TextureDesc()
												  .setWidth(lighting.BRDFSize)
												  .setHeight(lighting.BRDFSize)
												  .setFormat(nvrhi::Format::RG16_FLOAT)
												  .setInitialState(nvrhi::ResourceStates::ShaderResource)
												  .setKeepInitialState(true)
												  .setDebugName("Split-sum BRDF integration"));
		if (!result.BRDF)
			throw std::runtime_error("Cannot allocate environment BRDF integration texture");
		std::vector<uint16_t> half(lighting.BRDF.size() * 2);
		for (size_t pixel = 0; pixel < lighting.BRDF.size(); pixel++)
			for (int channel = 0; channel < 2; channel++)
				half[pixel * 2 + channel] = glm::packHalf1x16(lighting.BRDF[pixel][channel]);
		commands->writeTexture(result.BRDF, 0, 0, half.data(), lighting.BRDFSize * 4);
		commands->close();
		m_Device->executeCommandList(commands);
		if (!m_Device->waitForIdle())
			throw std::runtime_error("Graphics device lost during HDR environment upload");
		return result;
	}

	nvrhi::BindingSetHandle WorldRenderer::BindEnvironment(const EnvironmentGPU& environment)
	{
		auto bindings =
			m_Device->createBindingSet(nvrhi::BindingSetDesc()
										   .addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Camera))
										   .addItem(nvrhi::BindingSetItem::PushConstants(1, 112))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_ShadowMaps[0]))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_ShadowMaps[1]))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(2, environment.Sky))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(3, environment.Diffuse))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(4, environment.Specular))
										   .addItem(nvrhi::BindingSetItem::Texture_SRV(5, environment.BRDF))
										   .addItem(nvrhi::BindingSetItem::Sampler(0, m_ShadowSampler))
										   .addItem(nvrhi::BindingSetItem::Sampler(1, m_LinearSampler)),
									   m_Layout);
		if (!bindings)
			throw std::runtime_error("Cannot bind HDR environment resources");
		return bindings;
	}

	void WorldRenderer::LoadEnvironment(const std::filesystem::path& path, float intensity, float yawRadians)
	{
		if (!std::isfinite(intensity) || intensity < 0 || intensity > 10 || !std::isfinite(yawRadians) ||
			std::abs(yawRadians) > 10000)
			throw std::invalid_argument("Environment intensity must be in [0,10] and yaw finite within [-10000,10000]");
		// Keep the old environment and its bindings until decoding, convolution,
		// upload and descriptor creation have all succeeded.
		auto lighting = EnvironmentLighting::Bake(EnvironmentImage::Load(path));
		auto candidate = UploadEnvironment(lighting);
		auto bindings = BindEnvironment(candidate);
		m_Environment = std::move(candidate);
		m_Bindings = std::move(bindings);
		m_EnvironmentIntensity = intensity;
		m_EnvironmentYaw = yawRadians;
		m_HasEnvironment = true;
	}

	void WorldRenderer::ClearEnvironment()
	{
		auto bindings = BindEnvironment(m_FallbackEnvironment);
		m_Environment = m_FallbackEnvironment;
		m_Bindings = std::move(bindings);
		m_HasEnvironment = false;
		m_EnvironmentIntensity = 1;
		m_EnvironmentYaw = 0;
	}

	void WorldRenderer::SetEnvironmentParameters(float intensity, float yawRadians)
	{
		if (!m_HasEnvironment)
			throw std::logic_error("Load an HDR environment before changing its parameters");
		if (!std::isfinite(intensity) || intensity < 0 || intensity > 10 || !std::isfinite(yawRadians) ||
			std::abs(yawRadians) > 10000)
			throw std::invalid_argument("Environment intensity must be in [0,10] and yaw finite within [-10000,10000]");
		m_EnvironmentIntensity = intensity;
		m_EnvironmentYaw = yawRadians;
	}

	bool WorldRenderer::HasEnvironment() const
	{
		return m_HasEnvironment;
	}
	nvrhi::ITexture* WorldRenderer::GetEnvironmentSkyTexture() const
	{
		return m_Environment.Sky;
	}
	nvrhi::ITexture* WorldRenderer::GetEnvironmentDiffuseTexture() const
	{
		return m_Environment.Diffuse;
	}
	nvrhi::ITexture* WorldRenderer::GetEnvironmentSpecularTexture() const
	{
		return m_Environment.Specular;
	}
	nvrhi::ITexture* WorldRenderer::GetEnvironmentBRDFTexture() const
	{
		return m_Environment.BRDF;
	}

} // namespace Bellwether
