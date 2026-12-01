#include "WorldRenderer.h"

#include <fstream>
#include <cstring>
#include <cmath>
#include <stdexcept>

namespace Bellwether
{
	RayScene WorldRenderer::BuildRayGeometry(const std::vector<Mesh>& meshes, const std::vector<Instance>& instances,
											 const std::vector<Material>& materials) const
	{
		size_t count = 0;
		for (const auto& instance : instances)
			count += meshes.at(instance.MeshIndex).LocalRayTriangles.size();
		if (count > 1600000)
			throw std::invalid_argument("Scene exceeds software ray tracing limit of 1,600,000 triangles");
		std::vector<RayTriangle> triangles;
		triangles.reserve(count);
		for (const auto& instance : instances)
		{
			const auto& material = materials.at(instance.MaterialIndex);
			auto albedo = glm::vec3(instance.AlbedoRoughness);
			if (material.LegacyColors)
				albedo = glm::pow(albedo, glm::vec3(2.2f));
			for (auto triangle : meshes.at(instance.MeshIndex).LocalRayTriangles)
			{
				triangle.A = instance.Transform * glm::vec4(glm::vec3(triangle.A), 1);
				triangle.B = instance.Transform * glm::vec4(glm::vec3(triangle.B), 1);
				triangle.C = instance.Transform * glm::vec4(glm::vec3(triangle.C), 1);
				triangle.Albedo = glm::vec4(glm::vec3(triangle.Albedo) * albedo * material.RayAlbedoTexture,
											instance.EmissionMetallic.w);
				triangle.Emission = glm::vec4(glm::vec3(instance.EmissionMetallic) * material.RayEmissionTexture, 0);
				triangles.push_back(triangle);
			}
		}
		return RayScene::Build(std::move(triangles));
	}

	WorldRenderer::RayGeometryGPU WorldRenderer::UploadRayGeometry(nvrhi::ICommandList* commands, const RayScene& scene)
	{
		RayGeometryGPU result;
		result.NodeCount = static_cast<uint32_t>(scene.GetNodes().size());
		result.TriangleCount = static_cast<uint32_t>(scene.GetTriangles().size());
		auto create = [&](size_t count, size_t stride, const char* name)
		{
			auto buffer = m_Device->createBuffer(nvrhi::BufferDesc()
													 .setByteSize(std::max(size_t(1), count) * stride)
													 .setStructStride(static_cast<uint32_t>(stride))
													 .setInitialState(nvrhi::ResourceStates::ShaderResource)
													 .setKeepInitialState(true)
													 .setDebugName(name));
			if (!buffer)
				throw std::runtime_error(std::string("Cannot allocate ") + name);
			return buffer;
		};
		result.Nodes = create(scene.GetNodes().size(), sizeof(RayBVHNode), "Software BVH nodes");
		result.Triangles = create(scene.GetTriangles().size(), sizeof(RayTriangle), "Software ray triangles");
		RayBVHNode emptyNode;
		RayTriangle emptyTriangle;
		commands->writeBuffer(result.Nodes, result.NodeCount ? scene.GetNodes().data() : &emptyNode,
							  std::max(size_t(1), scene.GetNodes().size()) * sizeof(RayBVHNode));
		commands->writeBuffer(result.Triangles, result.TriangleCount ? scene.GetTriangles().data() : &emptyTriangle,
							  std::max(size_t(1), scene.GetTriangles().size()) * sizeof(RayTriangle));
		return result;
	}

	void WorldRenderer::InitializeRayTracing()
	{
		auto shader = [&](const char* name, nvrhi::ShaderType type)
		{
			auto path = GetExecutableDirectory() / "Shaders" / name;
			std::ifstream stream(path, std::ios::binary | std::ios::ate);
			if (!stream || stream.tellg() <= 0 || stream.tellg() > 4 * 1024 * 1024)
				throw std::runtime_error("Missing ray GI shader: " + path.string());
			std::vector<char> bytes(static_cast<size_t>(stream.tellg()));
			stream.seekg(0);
			stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
			if (!stream)
				throw std::runtime_error("Truncated ray GI shader");
			auto result = m_Device->createShader(nvrhi::ShaderDesc().setShaderType(type).setDebugName(name),
												 bytes.data(), bytes.size());
			if (!result)
				throw std::runtime_error("Cannot create ray GI shader");
			return result;
		};
		m_RayGIShader = shader("RayGI.comp.spv", nvrhi::ShaderType::Compute);
		m_RayCompositeShader = shader("RayGIComposite.frag.spv", nvrhi::ShaderType::Pixel);
		auto layout = nvrhi::BindingLayoutDesc()
						  .setRegisterSpaceAndDescriptorSet(0)
						  .setVisibility(nvrhi::ShaderType::Compute)
						  .addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0))
						  .addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1))
						  .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
						  .addItem(nvrhi::BindingLayoutItem::PushConstants(1, 32))
						  .addItem(nvrhi::BindingLayoutItem::Sampler(0))
						  .addItem(nvrhi::BindingLayoutItem::Texture_UAV(0))
						  .addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));
		for (uint32_t slot = 2; slot <= 7; slot++)
			layout.addItem(nvrhi::BindingLayoutItem::Texture_SRV(slot));
		m_RayLayout = m_Device->createBindingLayout(layout);
		m_RayCompositeLayout =
			m_Device->createBindingLayout(nvrhi::BindingLayoutDesc()
											  .setRegisterSpaceAndDescriptorSet(0)
											  .setVisibility(nvrhi::ShaderType::All)
											  .addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
											  .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
											  .addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
											  .addItem(nvrhi::BindingLayoutItem::Texture_SRV(3))
											  .addItem(nvrhi::BindingLayoutItem::Sampler(0))
											  .addItem(nvrhi::BindingLayoutItem::PushConstants(0, 16)));
		if (!m_RayLayout || !m_RayCompositeLayout)
			throw std::runtime_error("Cannot create ray GI layouts");
		m_RayPipeline = m_Device->createComputePipeline(
			nvrhi::ComputePipelineDesc().setComputeShader(m_RayGIShader).addBindingLayout(m_RayLayout));
		if (!m_RayPipeline)
			throw std::runtime_error("Cannot create software ray GI compute pipeline");
		m_RayStatistics = m_Device->createBuffer(nvrhi::BufferDesc()
													 .setByteSize(16)
													 .setStructStride(16)
													 .setCanHaveUAVs(true)
													 .setInitialState(nvrhi::ResourceStates::UnorderedAccess)
													 .setKeepInitialState(true)
													 .setDebugName("Software ray traversal counters"));
		if (!m_RayStatistics)
			throw std::runtime_error("Cannot create software ray traversal counters");
		auto commands = m_Device->createCommandList(nvrhi::CommandListParameters().setEnableImmediateExecution(false));
		if (!commands)
			throw std::runtime_error("Cannot initialize empty ray scene");
		commands->open();
		commands->clearBufferUInt(m_RayStatistics, 0);
		m_RayGeometry = UploadRayGeometry(commands, RayScene{});
		commands->close();
		m_Device->executeCommandList(commands);
		if (!m_Device->waitForIdle())
			throw std::runtime_error("Device lost initializing ray GI");
	}

	void WorldRenderer::ResizeRayTargets(uint32_t width, uint32_t height)
	{
		if (m_RayWidth == width && m_RayHeight == height)
			return;
		auto descriptor = nvrhi::TextureDesc()
							  .setWidth((width + 3) / 4)
							  .setHeight((height + 3) / 4)
							  .setFormat(nvrhi::Format::RGBA16_FLOAT)
							  .setIsUAV(true)
							  .setInitialState(nvrhi::ResourceStates::ShaderResource)
							  .setKeepInitialState(true)
							  .setDebugName("Quarter-resolution triangle-ray GI");
		auto raw = m_Device->createTexture(descriptor);
		descriptor.setWidth(width).setHeight(height).setIsUAV(false).setIsRenderTarget(true).setDebugName(
			"Ray GI composite HDR");
		auto color = m_Device->createTexture(descriptor);
		if (!raw || !color)
			throw std::runtime_error("Cannot allocate ray GI targets");
		auto framebuffer = m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(color));
		if (!framebuffer)
			throw std::runtime_error("Cannot create ray GI composite framebuffer");
		auto pipeline = m_RayCompositePipeline;
		if (!pipeline)
		{
			auto description = nvrhi::GraphicsPipelineDesc()
								   .setVertexShader(m_FullscreenShader)
								   .setPixelShader(m_RayCompositeShader)
								   .addBindingLayout(m_RayCompositeLayout);
			description.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None);
			description.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
			pipeline = m_Device->createGraphicsPipeline(description, framebuffer->getFramebufferInfo());
			if (!pipeline)
				throw std::runtime_error("Cannot create ray GI composition pipeline");
		}
		auto postBindings = m_Device->createBindingSet(nvrhi::BindingSetDesc()
														   .addItem(nvrhi::BindingSetItem::Texture_SRV(0, color))
														   .addItem(nvrhi::BindingSetItem::Sampler(0, m_LinearSampler))
														   .addItem(nvrhi::BindingSetItem::PushConstants(0, 96)),
													   m_PostLayout);
		if (!postBindings)
			throw std::runtime_error("Cannot bind ray GI HDR output");
		m_RayGI = raw;
		m_RayComposite = color;
		m_RayCompositeFramebuffer = framebuffer;
		m_RayCompositePipeline = pipeline;
		m_RayPostBindings = postBindings;
		m_RayWidth = width;
		m_RayHeight = height;
	}

	void WorldRenderer::RenderRayGI(nvrhi::ICommandList* commands)
	{
		ResizeRayTargets(m_Width, m_Height);
		commands->clearBufferUInt(m_RayStatistics, 0);
		auto bindings = m_Device->createBindingSet(
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_RayGeometry.Nodes))
				.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_RayGeometry.Triangles))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_HDRDepth))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Normal))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(4, m_Albedo))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(5, m_Environment.Sky))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(6, m_Environment.Diffuse))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(7, m_DiffuseAmbient))
				.addItem(nvrhi::BindingSetItem::Sampler(0, m_LinearSampler))
				.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Camera))
				.addItem(nvrhi::BindingSetItem::PushConstants(1, 32))
				.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_RayGI))
				.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_RayStatistics)),
			m_RayLayout);
		if (!bindings)
			throw std::runtime_error("Cannot bind software ray GI scene");
		commands->setComputeState(nvrhi::ComputeState().setPipeline(m_RayPipeline).addBindingSet(bindings));
		struct Push
		{
			glm::vec4 Dimensions;
			glm::uvec4 Scene;
		} push{{float(m_Width), float(m_Height), m_Settings.GIRange, m_Settings.GIIntensity},
			   {m_RayGeometry.NodeCount, m_RayGeometry.TriangleCount, static_cast<uint32_t>(m_Settings.GIRays), 0}};
		commands->setPushConstants(&push, sizeof(push));
		commands->dispatch((m_RayGI->getDesc().width + 7) / 8, (m_RayGI->getDesc().height + 7) / 8);
		auto composite = m_Device->createBindingSet(nvrhi::BindingSetDesc()
														.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_HDR))
														.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_RayGI))
														.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_HDRDepth))
														.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Normal))
														.addItem(nvrhi::BindingSetItem::Sampler(0, m_LinearSampler))
														.addItem(nvrhi::BindingSetItem::PushConstants(0, 16)),
													m_RayCompositeLayout);
		if (!composite)
			throw std::runtime_error("Cannot bind ray GI bilateral composition");
		commands->setGraphicsState(nvrhi::GraphicsState()
									   .setPipeline(m_RayCompositePipeline)
									   .setFramebuffer(m_RayCompositeFramebuffer)
									   .addBindingSet(composite)
									   .setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
										   nvrhi::Viewport(float(m_Width), float(m_Height)))));
		glm::vec4 parameters(m_Settings.GIIntensity, 0, 0, 0);
		commands->setPushConstants(&parameters, sizeof(parameters));
		commands->draw(nvrhi::DrawArguments().setVertexCount(3));
	}

	nvrhi::ITexture* WorldRenderer::GetRayGITexture() const
	{
		return m_RayGI;
	}
	size_t WorldRenderer::GetRayTriangleCount() const
	{
		return m_RayGeometry.TriangleCount;
	}

	bool WorldRenderer::IsRayTracingAvailable() const
	{
		return m_RayGeometry.UnavailableReason.empty();
	}
	std::string WorldRenderer::GetRayTracingUnavailableReason() const
	{
		return m_RayGeometry.UnavailableReason;
	}

	WorldRenderer::RayGeometryGPU WorldRenderer::BuildAndUploadRayGeometry(nvrhi::ICommandList* commands,
																		   const std::vector<Mesh>& meshes,
																		   const std::vector<Instance>& instances,
																		   const std::vector<Material>& materials)
	{
		size_t count = 0;
		for (const auto& instance : instances)
			count += meshes.at(instance.MeshIndex).IndexCount / 3;
		if (count > 1600000)
		{
			auto empty = UploadRayGeometry(commands, RayScene{});
			empty.UnavailableReason = "Software ray GI unavailable: scene exceeds 1,600,000 triangles (portable 128 "
									  "MiB storage-buffer budget). Raster rendering remains available.";
			return empty;
		}
		RayScene scene;
		try
		{
			scene = BuildRayGeometry(meshes, instances, materials);
		}
		catch (const std::invalid_argument& exception)
		{
			// A valid raster asset can exceed the tighter numerical bounds used
			// by software ray traversal after its instance transforms compose.
			auto empty = UploadRayGeometry(commands, RayScene{});
			empty.UnavailableReason = std::string("Software ray GI unavailable: ") + exception.what() +
									  ". Raster rendering remains available.";
			return empty;
		}
		return UploadRayGeometry(commands, scene);
	}

	glm::uvec4 WorldRenderer::GetRayStatistics() const
	{
		if (!m_RayStatistics || !m_Settings.RayTracedGI)
			return glm::uvec4(0);
		auto staging = m_Device->createBuffer(nvrhi::BufferDesc()
												  .setByteSize(16)
												  .setCpuAccess(nvrhi::CpuAccessMode::Read)
												  .setDebugName("Ray tracing statistics readback"));
		auto commands = m_Device->createCommandList();
		if (!staging || !commands)
			throw std::runtime_error("Cannot allocate ray statistics readback");
		commands->open();
		commands->copyBuffer(staging, 0, m_RayStatistics, 0, 16);
		commands->close();
		m_Device->executeCommandList(commands);
		if (!m_Device->waitForIdle())
			throw std::runtime_error("Device lost reading ray statistics");
		auto data = m_Device->mapBuffer(staging, nvrhi::CpuAccessMode::Read);
		if (!data)
			throw std::runtime_error("Cannot map ray tracing statistics");
		glm::uvec4 result;
		std::memcpy(&result, data, 16);
		m_Device->unmapBuffer(staging);
		return result;
	}
} // namespace Bellwether
