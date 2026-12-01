#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace Bellwether
{

	// Linear RGB radiance. Panorama row zero points toward +Y; longitude zero
	// (the horizontal center) points toward +X. Values are never gamma decoded.
	struct EnvironmentImage
	{
		uint32_t Width = 0, Height = 0;
		std::vector<glm::vec3> Pixels;
		void Validate() const;
		glm::vec3 Sample(glm::vec3 direction) const;
		static EnvironmentImage Load(const std::filesystem::path& path);
	};

	struct EnvironmentCubeLevel
	{
		uint32_t Size = 0;
		// Vulkan cube order: +X, -X, +Y, -Y, +Z, -Z. Rows follow the
		// texture coordinate orientation specified by the Vulkan cube lookup.
		std::array<std::vector<glm::vec4>, 6> Faces;
	};

	struct EnvironmentBakeOptions
	{
		uint32_t SkySize = 128;
		uint32_t DiffuseSize = 16;
		uint32_t SpecularSize = 64;
		uint32_t BRDFSize = 64;
		uint32_t Samples = 256;
		void Validate() const;
	};

	struct EnvironmentLighting
	{
		EnvironmentCubeLevel Sky;
		// The cosine convolution includes 1/Pi: a constant environment C
		// produces diffuse radiance C for a white Lambertian surface.
		EnvironmentCubeLevel Diffuse;
		std::vector<EnvironmentCubeLevel> Specular;
		uint32_t BRDFSize = 0;
		std::vector<glm::vec2> BRDF;
		static EnvironmentLighting Bake(const EnvironmentImage& source, const EnvironmentBakeOptions& options = {});
	};

	glm::vec3 EnvironmentCubeDirection(uint32_t face, float u, float v);

} // namespace Bellwether
