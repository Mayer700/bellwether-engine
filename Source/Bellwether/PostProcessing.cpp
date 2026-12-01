#include "PostProcessing.h"
#include "Scene.h"
#include <glm/gtc/constants.hpp>
#include <random>
#include <stdexcept>

namespace Bellwether
{

	PostProcessing::PostProcessing(nvrhi::IDevice* device) : m_Device(device)
	{
		if (!device)
			throw std::invalid_argument("Post-processing requires a graphics device");

		m_LinearSampler = device->createSampler(
			nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));

		GenerateSSAOSamples();

		m_SSAOParams = device->createBuffer(nvrhi::BufferDesc()
												.setByteSize(sizeof(glm::mat4) * 2 + sizeof(glm::vec4) * 65)
												.setIsConstantBuffer(true)
												.setIsVolatile(true));

		m_CompositeParams = device->createBuffer(
			nvrhi::BufferDesc().setByteSize(sizeof(glm::vec4) * 2).setIsConstantBuffer(true).setIsVolatile(true));

		if (!m_SSAOParams || !m_CompositeParams || !m_LinearSampler)
			throw std::runtime_error("Cannot allocate post-processing resources");
	}

	void PostProcessing::GenerateSSAOSamples()
	{
		std::mt19937 rng(12345);
		std::uniform_real_distribution<float> uniform(0.0f, 1.0f);

		auto lerp = [](float a, float b, float t) { return a + t * (b - a); };

		for (size_t i = 0; i < m_SSAOSamples.size(); i++)
		{
			glm::vec3 sample(uniform(rng) * 2.0f - 1.0f, uniform(rng) * 2.0f - 1.0f, uniform(rng));
			sample = glm::normalize(sample);
			sample *= uniform(rng);
			float scale = static_cast<float>(i) / static_cast<float>(m_SSAOSamples.size());
			scale = lerp(0.1f, 1.0f, scale * scale);
			m_SSAOSamples[i] = glm::vec4(sample * scale, 0.0f);
		}
	}

	void PostProcessing::SetSettings(const PostProcessingSettings& settings)
	{
		m_Settings = settings;
	}

	void PostProcessing::ResizeTargets(uint32_t width, uint32_t height)
	{
		if (m_Width == width && m_Height == height)
			return;

		m_Width = width;
		m_Height = height;

		auto createTexture = [&](nvrhi::Format format, const char* name)
		{
			return m_Device->createTexture(nvrhi::TextureDesc()
											   .setWidth(width)
											   .setHeight(height)
											   .setFormat(format)
											   .setIsRenderTarget(true)
											   .setDebugName(name)
											   .setInitialState(nvrhi::ResourceStates::RenderTarget)
											   .setKeepInitialState(true));
		};

		m_SSAO = createTexture(nvrhi::Format::R8_UNORM, "SSAO");
		m_SSAOBlurred = createTexture(nvrhi::Format::R8_UNORM, "SSAO Blurred");
		m_BloomBright = createTexture(nvrhi::Format::RGBA16_FLOAT, "Bloom Bright");

		m_SSAOFramebuffer = m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_SSAO));
		m_SSAOBlurFramebuffer = m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_SSAOBlurred));
		m_BloomBrightFramebuffer =
			m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_BloomBright));

		m_BloomMips.clear();
		m_BloomMipFramebuffers.clear();

		uint32_t mipWidth = width / 2;
		uint32_t mipHeight = height / 2;
		int mipLevel = 0;

		while (mipWidth >= 8 && mipHeight >= 8 && mipLevel < 8)
		{
			auto mip = m_Device->createTexture(nvrhi::TextureDesc()
												   .setWidth(mipWidth)
												   .setHeight(mipHeight)
												   .setFormat(nvrhi::Format::RGBA16_FLOAT)
												   .setIsRenderTarget(true)
												   .setDebugName(("Bloom Mip " + std::to_string(mipLevel)).c_str())
												   .setInitialState(nvrhi::ResourceStates::RenderTarget)
												   .setKeepInitialState(true));
			m_BloomMips.push_back(mip);
			m_BloomMipFramebuffers.push_back(
				m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(mip)));

			mipWidth /= 2;
			mipHeight /= 2;
			mipLevel++;
		}

		m_BloomFinal = m_BloomMips.empty() ? m_BloomBright : m_BloomMips.back();
	}

	void PostProcessing::RenderSSAO(nvrhi::ICommandList* commands, nvrhi::ITexture*, nvrhi::ITexture*, uint32_t,
									uint32_t)
	{
		commands->clearTextureFloat(m_SSAO, nvrhi::AllSubresources, nvrhi::Color(1.0f));
		commands->clearTextureFloat(m_SSAOBlurred, nvrhi::AllSubresources, nvrhi::Color(1.0f));
	}

	void PostProcessing::RenderBloom(nvrhi::ICommandList* commands, nvrhi::ITexture*, uint32_t, uint32_t)
	{
		commands->clearTextureFloat(m_BloomBright, nvrhi::AllSubresources, nvrhi::Color(0.0f));
	}

	void PostProcessing::Composite(nvrhi::ICommandList*, nvrhi::ITexture*, nvrhi::IFramebuffer*, uint32_t, uint32_t)
	{
	}

	void PostProcessing::Process(nvrhi::ICommandList* commands, nvrhi::ITexture* hdrInput, nvrhi::ITexture* depthInput,
								 nvrhi::ITexture* normalInput, nvrhi::IFramebuffer* outputFramebuffer, uint32_t width,
								 uint32_t height)
	{
		if (!commands || !hdrInput || !outputFramebuffer || !width || !height)
			throw std::invalid_argument("Invalid post-processing inputs");

		(void)depthInput;
		(void)normalInput;
		throw std::runtime_error("Standalone post-processing SSAO/bloom/composite pipeline is not implemented; use "
								 "WorldRenderer's integrated color and bloom pass");
	}

} // namespace Bellwether
