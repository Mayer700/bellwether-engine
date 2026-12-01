#include "UIRenderer.h"
#include "Scene.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace Bellwether
{

	static std::vector<char> ReadUIShader(const char* filename)
	{
		auto path = GetExecutableDirectory() / "Shaders" / filename;
		std::ifstream input(path, std::ios::binary | std::ios::ate);
		if (!input || input.tellg() <= 0 || input.tellg() > 1024 * 1024)
			throw std::runtime_error("Missing or invalid UI shader: " + path.string());
		std::vector<char> bytes(static_cast<size_t>(input.tellg()));
		input.seekg(0);
		input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		if (!input)
			throw std::runtime_error("Truncated UI shader: " + path.string());
		return bytes;
	}

	UIRenderer::UIRenderer(nvrhi::IDevice* device) : m_Device(device)
	{
		if (!device || !ImGui::GetCurrentContext())
			throw std::invalid_argument("UI renderer requires a device and an ImGui context");
		auto vertex = ReadUIShader("UI.vert.spv"), pixel = ReadUIShader("UI.frag.spv");
		m_VertexShader = device->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Vertex),
											  vertex.data(), vertex.size());
		m_PixelShader = device->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel), pixel.data(),
											 pixel.size());
		if (!m_VertexShader || !m_PixelShader)
			throw std::runtime_error("Cannot create UI shaders");
		nvrhi::VertexAttributeDesc attributes[] = {nvrhi::VertexAttributeDesc()
													   .setName("POSITION")
													   .setFormat(nvrhi::Format::RG32_FLOAT)
													   .setOffset(offsetof(ImDrawVert, pos))
													   .setElementStride(sizeof(ImDrawVert)),
												   nvrhi::VertexAttributeDesc()
													   .setName("TEXCOORD")
													   .setFormat(nvrhi::Format::RG32_FLOAT)
													   .setOffset(offsetof(ImDrawVert, uv))
													   .setElementStride(sizeof(ImDrawVert)),
												   nvrhi::VertexAttributeDesc()
													   .setName("COLOR")
													   .setFormat(nvrhi::Format::RGBA8_UNORM)
													   .setOffset(offsetof(ImDrawVert, col))
													   .setElementStride(sizeof(ImDrawVert))};
		m_InputLayout = device->createInputLayout(attributes, 3, m_VertexShader);
		m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
												   .setVisibility(nvrhi::ShaderType::All)
												   .addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
												   .addItem(nvrhi::BindingLayoutItem::Sampler(0))
												   .addItem(nvrhi::BindingLayoutItem::PushConstants(0, 16)));
		m_Sampler = device->createSampler(
			nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
		unsigned char* pixels = nullptr;
		int width = 0, height = 0;
		ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		if (!pixels || width <= 0 || height <= 0 || width > 8192 || height > 8192)
			throw std::runtime_error("Invalid UI font atlas");
		m_Font = device->createTexture(nvrhi::TextureDesc()
										   .setWidth(static_cast<uint32_t>(width))
										   .setHeight(static_cast<uint32_t>(height))
										   .setFormat(nvrhi::Format::RGBA8_UNORM)
										   .setInitialState(nvrhi::ResourceStates::ShaderResource)
										   .setKeepInitialState(true)
										   .setDebugName("Editor font atlas"));
		if (!m_InputLayout || !m_Layout || !m_Sampler || !m_Font)
			throw std::runtime_error("Cannot allocate UI resources");
		m_Bindings = device->createBindingSet(nvrhi::BindingSetDesc()
												  .addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Font))
												  .addItem(nvrhi::BindingSetItem::Sampler(0, m_Sampler))
												  .addItem(nvrhi::BindingSetItem::PushConstants(0, 16)),
											  m_Layout);
		if (!m_Bindings)
			throw std::runtime_error("Cannot create UI font bindings");
		auto commands = device->createCommandList();
		if (!commands)
			throw std::runtime_error("Cannot create UI upload command list");
		commands->open();
		commands->writeTexture(m_Font, 0, 0, pixels, static_cast<size_t>(width) * 4);
		commands->close();
		device->executeCommandList(commands);
		if (!device->waitForIdle())
			throw std::runtime_error("GPU did not finish UI font upload");
		ImGui::GetIO().Fonts->SetTexID(1);
		ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
		ImGui::GetIO().BackendRendererName = "Bellwether_NVRHI";
	}

	UIRenderer::~UIRenderer()
	{
		if (m_Device)
			m_Device->waitForIdle();
		if (ImGui::GetCurrentContext())
		{
			ImGui::GetIO().Fonts->SetTexID(0);
			ImGui::GetIO().BackendFlags &= ~ImGuiBackendFlags_RendererHasVtxOffset;
			ImGui::GetIO().BackendRendererName = nullptr;
		}
	}

	void UIRenderer::Render(ImDrawData* data, nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer,
							uint32_t width, uint32_t height)
	{
		m_VertexCount = m_DrawCount = 0;
		if (!data || !commands || !framebuffer || !width || !height || data->TotalVtxCount == 0)
			return;
		if (data->TotalVtxCount < 0 || data->TotalVtxCount > 1000000 || data->TotalIdxCount < 0 ||
			data->TotalIdxCount > 3000000 || data->DisplaySize.x <= 0 || data->DisplaySize.y <= 0)
			throw std::runtime_error("UI geometry exceeds renderer budget");
		std::vector<ImDrawVert> vertices;
		std::vector<ImDrawIdx> indices;
		vertices.reserve(static_cast<size_t>(data->TotalVtxCount));
		indices.reserve(static_cast<size_t>(data->TotalIdxCount));
		for (const auto* list : data->CmdLists)
		{
			vertices.insert(vertices.end(), list->VtxBuffer.begin(), list->VtxBuffer.end());
			indices.insert(indices.end(), list->IdxBuffer.begin(), list->IdxBuffer.end());
		}
		auto vertexBuffer = m_Device->createBuffer(nvrhi::BufferDesc()
													   .setByteSize(vertices.size() * sizeof(ImDrawVert))
													   .setIsVertexBuffer(true)
													   .setInitialState(nvrhi::ResourceStates::VertexBuffer)
													   .setKeepInitialState(true));
		auto indexBuffer = m_Device->createBuffer(nvrhi::BufferDesc()
													  .setByteSize(indices.size() * sizeof(ImDrawIdx))
													  .setIsIndexBuffer(true)
													  .setInitialState(nvrhi::ResourceStates::IndexBuffer)
													  .setKeepInitialState(true));
		if (!vertexBuffer || !indexBuffer)
			throw std::runtime_error("Cannot allocate UI geometry buffers");
		commands->writeBuffer(vertexBuffer, vertices.data(), vertices.size() * sizeof(ImDrawVert));
		commands->writeBuffer(indexBuffer, indices.data(), indices.size() * sizeof(ImDrawIdx));
		const auto& info = framebuffer->getFramebufferInfo();
		auto key = std::make_pair(info.colorFormats.at(0), info.depthFormat);
		if (!m_Pipelines.contains(key))
		{
			nvrhi::GraphicsPipelineDesc description;
			description.setVertexShader(m_VertexShader)
				.setPixelShader(m_PixelShader)
				.setInputLayout(m_InputLayout)
				.addBindingLayout(m_Layout);
			description.renderState.depthStencilState.depthTestEnable = false;
			description.renderState.depthStencilState.depthWriteEnable = false;
			description.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
			description.renderState.rasterState.scissorEnable = true;
			description.renderState.blendState.targets[0]
				.setBlendEnable(true)
				.setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
				.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::One)
				.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
			auto pipeline =
				m_Device->createGraphicsPipeline(description, nvrhi::FramebufferInfoEx(framebuffer->getDesc()));
			if (!pipeline)
				throw std::runtime_error("Cannot create UI graphics pipeline");
			m_Pipelines.emplace(key, pipeline);
		}
		struct Projection
		{
			float Scale[2], Translation[2];
		} projection{{2.f / data->DisplaySize.x, -2.f / data->DisplaySize.y},
					 {-1.f - data->DisplayPos.x * 2.f / data->DisplaySize.x,
					  1.f + data->DisplayPos.y * 2.f / data->DisplaySize.y}};
		uint32_t vertexOffset = 0, indexOffset = 0;
		for (const auto* list : data->CmdLists)
		{
			for (const auto& draw : list->CmdBuffer)
			{
				if (draw.UserCallback)
				{
					if (draw.UserCallback != ImDrawCallback_ResetRenderState)
						throw std::runtime_error("Custom UI draw callbacks are unsupported");
					continue;
				}
				if (draw.GetTexID() != 1)
					throw std::runtime_error("UI draw references an unregistered texture");
				auto clip = draw.ClipRect;
				int left = static_cast<int>(std::clamp(
					std::floor((clip.x - data->DisplayPos.x) * data->FramebufferScale.x), 0.f, float(width)));
				int top = static_cast<int>(std::clamp(
					std::floor((clip.y - data->DisplayPos.y) * data->FramebufferScale.y), 0.f, float(height)));
				int right = static_cast<int>(
					std::clamp(std::ceil((clip.z - data->DisplayPos.x) * data->FramebufferScale.x), 0.f, float(width)));
				int bottom = static_cast<int>(std::clamp(
					std::ceil((clip.w - data->DisplayPos.y) * data->FramebufferScale.y), 0.f, float(height)));
				if (right <= left || bottom <= top || !draw.ElemCount)
					continue;
				nvrhi::GraphicsState state;
				state.setPipeline(m_Pipelines.at(key))
					.setFramebuffer(framebuffer)
					.addBindingSet(m_Bindings)
					.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(vertexBuffer).setSlot(0))
					.setIndexBuffer(
						nvrhi::IndexBufferBinding()
							.setBuffer(indexBuffer)
							.setFormat(sizeof(ImDrawIdx) == 2 ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT))
					.setViewport(nvrhi::ViewportState()
									 .addViewport(nvrhi::Viewport(float(width), float(height)))
									 .addScissorRect(nvrhi::Rect(left, right, top, bottom)));
				commands->setGraphicsState(state);
				commands->setPushConstants(&projection, sizeof(projection));
				commands->drawIndexed(nvrhi::DrawArguments()
										  .setVertexCount(draw.ElemCount)
										  .setStartIndexLocation(indexOffset + draw.IdxOffset)
										  .setStartVertexLocation(vertexOffset + draw.VtxOffset));
				m_DrawCount++;
			}
			vertexOffset += static_cast<uint32_t>(list->VtxBuffer.Size);
			indexOffset += static_cast<uint32_t>(list->IdxBuffer.Size);
		}
		m_VertexCount = vertices.size();
	}

	void UIRenderer::Capture(ImDrawData* data, const std::filesystem::path& path, uint32_t width, uint32_t height)
	{
		if (!width || !height || width > 4096 || height > 4096)
			throw std::invalid_argument("UI capture dimensions must be 1 to 4096");
		if (!path.parent_path().empty())
			std::filesystem::create_directories(path.parent_path());
		auto description = nvrhi::TextureDesc()
							   .setWidth(width)
							   .setHeight(height)
							   .setFormat(nvrhi::Format::RGBA8_UNORM)
							   .setIsRenderTarget(true)
							   .setInitialState(nvrhi::ResourceStates::CopySource)
							   .setKeepInitialState(true);
		auto texture = m_Device->createTexture(description);
		if (!texture)
			throw std::runtime_error("Cannot allocate UI capture texture");
		auto framebuffer = m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
		auto staging = m_Device->createStagingTexture(description, nvrhi::CpuAccessMode::Read);
		auto commands = m_Device->createCommandList();
		if (!texture || !framebuffer || !staging || !commands)
			throw std::runtime_error("Cannot allocate UI readback targets");
		commands->open();
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(.04f, .07f, .10f, 1));
		Render(data, commands, framebuffer, width, height);
		commands->copyTexture(staging, nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
		commands->close();
		m_Device->executeCommandList(commands);
		if (!m_Device->waitForIdle())
			throw std::runtime_error("GPU did not finish UI capture");
		size_t pitch = 0;
		auto* pixels = static_cast<const unsigned char*>(
			m_Device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
		if (!pixels)
			throw std::runtime_error("Cannot map UI readback texture");
		std::vector<unsigned char> copy(static_cast<size_t>(width) * height * 3);
		for (size_t y = 0; y < height; y++)
			for (size_t x = 0; x < width; x++)
				std::memcpy(copy.data() + (y * width + x) * 3, pixels + y * pitch + x * 4, 3);
		m_Device->unmapStagingTexture(staging);
		std::ofstream output(path, std::ios::binary);
		output << "P6\n" << width << ' ' << height << "\n255\n";
		output.write(reinterpret_cast<const char*>(copy.data()), static_cast<std::streamsize>(copy.size()));
		if (!output)
			throw std::runtime_error("Cannot write UI capture: " + path.string());
	}

	size_t UIRenderer::GetVertexCount() const
	{
		return m_VertexCount;
	}
	size_t UIRenderer::GetDrawCount() const
	{
		return m_DrawCount;
	}

} // namespace Bellwether
