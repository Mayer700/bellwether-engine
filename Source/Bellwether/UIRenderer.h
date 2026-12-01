#pragma once

#include <filesystem>
#include <map>
#include <nvrhi/nvrhi.h>

struct ImDrawData;

namespace Bellwether
{

	class UIRenderer
	{
	  public:
		explicit UIRenderer(nvrhi::IDevice* device);
		~UIRenderer();
		void Render(ImDrawData* data, nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width,
					uint32_t height);
		void Capture(ImDrawData* data, const std::filesystem::path& path, uint32_t width, uint32_t height);
		size_t GetVertexCount() const;
		size_t GetDrawCount() const;

	  private:
		nvrhi::IDevice* m_Device;
		nvrhi::ShaderHandle m_VertexShader, m_PixelShader;
		nvrhi::TextureHandle m_Font;
		nvrhi::SamplerHandle m_Sampler;
		nvrhi::BindingLayoutHandle m_Layout;
		nvrhi::BindingSetHandle m_Bindings;
		nvrhi::InputLayoutHandle m_InputLayout;
		std::map<std::pair<nvrhi::Format, nvrhi::Format>, nvrhi::GraphicsPipelineHandle> m_Pipelines;
		size_t m_VertexCount = 0, m_DrawCount = 0;
	};

} // namespace Bellwether
