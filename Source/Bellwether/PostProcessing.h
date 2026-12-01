#pragma once

#include "GraphicsSettings.h"
#include <nvrhi/nvrhi.h>

namespace Bellwether
{
	class PostProcessing
	{
	  public:
		explicit PostProcessing(nvrhi::IDevice* device);
		~PostProcessing() = default;

		void SetSettings(const PostProcessingSettings& settings);
		const PostProcessingSettings& GetSettings() const
		{
			return m_Settings;
		}

		void Process(nvrhi::ICommandList* commands, nvrhi::ITexture* hdrInput, nvrhi::ITexture* depthInput,
					 nvrhi::ITexture* normalInput, nvrhi::IFramebuffer* outputFramebuffer, uint32_t width,
					 uint32_t height);

		nvrhi::ITexture* GetSSAOTexture() const
		{
			return m_SSAO;
		}
		nvrhi::ITexture* GetBloomTexture() const
		{
			return m_BloomFinal;
		}

	  private:
		void RenderSSAO(nvrhi::ICommandList* commands, nvrhi::ITexture* depth, nvrhi::ITexture* normal, uint32_t width,
						uint32_t height);
		void RenderBloom(nvrhi::ICommandList* commands, nvrhi::ITexture* hdr, uint32_t width, uint32_t height);
		void Composite(nvrhi::ICommandList* commands, nvrhi::ITexture* hdr, nvrhi::IFramebuffer* output, uint32_t width,
					   uint32_t height);
		void ResizeTargets(uint32_t width, uint32_t height);
		void GenerateSSAOSamples();

		nvrhi::IDevice* m_Device;
		PostProcessingSettings m_Settings;

		// SSAO resources
		nvrhi::BufferHandle m_SSAOParams;
		nvrhi::TextureHandle m_SSAO, m_SSAOBlurred;
		nvrhi::FramebufferHandle m_SSAOFramebuffer, m_SSAOBlurFramebuffer;
		std::array<glm::vec4, 64> m_SSAOSamples;

		// Bloom resources
		nvrhi::TextureHandle m_BloomBright;
		std::vector<nvrhi::TextureHandle> m_BloomMips;
		nvrhi::FramebufferHandle m_BloomBrightFramebuffer;
		std::vector<nvrhi::FramebufferHandle> m_BloomMipFramebuffers;
		nvrhi::TextureHandle m_BloomFinal;

		// Composite resources
		nvrhi::BufferHandle m_CompositeParams;
		nvrhi::SamplerHandle m_LinearSampler;

		uint32_t m_Width = 0, m_Height = 0;
	};

} // namespace Bellwether
