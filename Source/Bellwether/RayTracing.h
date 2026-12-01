#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace Bellwether
{
	// GPU/CPU shared std430 records. Software BVH traversal uses actual world
	// triangles, including geometry outside the raster camera frustum.
	struct RayTriangle
	{
		glm::vec4 A{0}, B{0}, C{0};
		glm::vec4 Albedo{1};
		glm::vec4 Emission{0};
	};
	struct RayBVHNode
	{
		glm::vec4 Minimum{0}, Maximum{0};
		// first triangle, triangle count (zero for branch), escape node, reserved
		glm::uvec4 Data{0};
	};
	struct RayHit
	{
		bool Hit = false;
		float Distance = 0;
		uint32_t Triangle = 0;
		glm::vec3 Barycentric{0};
	};
	class RayScene
	{
	  public:
		static RayScene Build(std::vector<RayTriangle> triangles);
		RayHit Trace(glm::vec3 origin, glm::vec3 direction, float minimumDistance, float maximumDistance) const;
		const std::vector<RayTriangle>& GetTriangles() const
		{
			return m_Triangles;
		}
		const std::vector<RayBVHNode>& GetNodes() const
		{
			return m_Nodes;
		}

	  private:
		std::vector<RayTriangle> m_Triangles;
		std::vector<RayBVHNode> m_Nodes;
	};
} // namespace Bellwether
