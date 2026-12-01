#include "RayTracing.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>

namespace Bellwether
{
	static bool Finite(glm::vec3 value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	RayScene RayScene::Build(std::vector<RayTriangle> triangles)
	{
		static_assert(sizeof(RayTriangle) == 80 && sizeof(RayBVHNode) == 48);
		if (triangles.size() > 1600000)
			throw std::invalid_argument("Software ray tracing supports at most 1,600,000 world triangles");
		for (const auto& triangle : triangles)
		{
			for (auto point : {glm::vec3(triangle.A), glm::vec3(triangle.B), glm::vec3(triangle.C)})
				if (!Finite(point) || glm::any(glm::greaterThan(glm::abs(point), glm::vec3(1000000))))
					throw std::invalid_argument("Ray triangle positions must be finite and within world bounds");
			for (auto material : {glm::vec3(triangle.Albedo), glm::vec3(triangle.Emission)})
				if (!Finite(material) || glm::any(glm::lessThan(material, glm::vec3(0))) ||
					glm::any(glm::greaterThan(material, glm::vec3(10000))))
					throw std::invalid_argument("Ray triangle material must be finite and within [0,10000]");
			if (!std::isfinite(triangle.Albedo.w) || triangle.Albedo.w < 0 || triangle.Albedo.w > 1)
				throw std::invalid_argument("Ray triangle metallic factor must be finite and within [0,1]");
		}
		// Degenerate triangles do not intersect and cannot define useful bounds.
		triangles.erase(std::remove_if(triangles.begin(), triangles.end(),
									   [](const auto& triangle)
									   {
										   auto cross = glm::cross(glm::vec3(triangle.B - triangle.A),
																   glm::vec3(triangle.C - triangle.A));
										   return glm::dot(cross, cross) < 1e-16f;
									   }),
						triangles.end());
		RayScene result;
		result.m_Triangles = std::move(triangles);
		if (result.m_Triangles.empty())
			return result;
		result.m_Nodes.reserve(result.m_Triangles.size());
		auto center = [](const RayTriangle& triangle) { return glm::vec3(triangle.A + triangle.B + triangle.C) / 3.f; };
		std::function<void(uint32_t, uint32_t)> build = [&](uint32_t first, uint32_t count)
		{
			uint32_t nodeIndex = static_cast<uint32_t>(result.m_Nodes.size());
			result.m_Nodes.emplace_back();
			glm::vec3 minimum(std::numeric_limits<float>::max()), maximum(-std::numeric_limits<float>::max());
			glm::vec3 centerMin = minimum, centerMax = maximum;
			for (uint32_t index = first; index < first + count; index++)
			{
				const auto& triangle = result.m_Triangles[index];
				minimum = glm::min(
					minimum, glm::min(glm::vec3(triangle.A), glm::min(glm::vec3(triangle.B), glm::vec3(triangle.C))));
				maximum = glm::max(
					maximum, glm::max(glm::vec3(triangle.A), glm::max(glm::vec3(triangle.B), glm::vec3(triangle.C))));
				centerMin = glm::min(centerMin, center(triangle));
				centerMax = glm::max(centerMax, center(triangle));
			}
			result.m_Nodes[nodeIndex].Minimum = glm::vec4(minimum, 0);
			result.m_Nodes[nodeIndex].Maximum = glm::vec4(maximum, 0);
			if (count <= 4)
				result.m_Nodes[nodeIndex].Data = {first, count, nodeIndex + 1, 0};
			else
			{
				auto extent = centerMax - centerMin;
				int axis = extent.y > extent.x ? 1 : 0;
				if (extent.z > extent[axis])
					axis = 2;
				uint32_t middle = first + count / 2;
				std::nth_element(result.m_Triangles.begin() + first, result.m_Triangles.begin() + middle,
								 result.m_Triangles.begin() + first + count,
								 [&](const auto& a, const auto& b) { return center(a)[axis] < center(b)[axis]; });
				build(first, middle - first);
				build(middle, first + count - middle);
				result.m_Nodes[nodeIndex].Data = {0, 0, static_cast<uint32_t>(result.m_Nodes.size()), 0};
			}
		};
		build(0, static_cast<uint32_t>(result.m_Triangles.size()));
		return result;
	}

	RayHit RayScene::Trace(glm::vec3 origin, glm::vec3 direction, float minimumDistance, float maximumDistance) const
	{
		float length = glm::length(direction);
		if (!Finite(origin) || !Finite(direction) || !std::isfinite(length) || std::abs(length - 1) > .001f ||
			!std::isfinite(minimumDistance) || !std::isfinite(maximumDistance) || minimumDistance < 0 ||
			maximumDistance <= minimumDistance)
			throw std::invalid_argument(
				"Ray requires finite origin, unit direction and valid bounded distance interval");
		RayHit result;
		result.Distance = maximumDistance;
		for (uint32_t node = 0; node < m_Nodes.size();)
		{
			const auto& current = m_Nodes[node];
			float nearDistance = minimumDistance, farDistance = result.Distance;
			for (int axis = 0; axis < 3; axis++)
			{
				if (std::abs(direction[axis]) < 1e-12f)
				{
					if (origin[axis] < current.Minimum[axis] || origin[axis] > current.Maximum[axis])
						farDistance = -1;
					continue;
				}
				float a = (current.Minimum[axis] - origin[axis]) / direction[axis],
					  b = (current.Maximum[axis] - origin[axis]) / direction[axis];
				nearDistance = std::max(nearDistance, std::min(a, b));
				farDistance = std::min(farDistance, std::max(a, b));
			}
			if (nearDistance > farDistance)
			{
				node = current.Data.z;
				continue;
			}
			if (!current.Data.y)
			{
				node++;
				continue;
			}
			for (uint32_t index = current.Data.x; index < current.Data.x + current.Data.y; index++)
			{
				const auto& triangle = m_Triangles[index];
				auto edgeA = glm::vec3(triangle.B - triangle.A), edgeB = glm::vec3(triangle.C - triangle.A);
				auto cross = glm::cross(direction, edgeB);
				float determinant = glm::dot(edgeA, cross);
				if (std::abs(determinant) < 1e-8f)
					continue;
				auto delta = origin - glm::vec3(triangle.A);
				float u = glm::dot(delta, cross) / determinant;
				auto q = glm::cross(delta, edgeA);
				float v = glm::dot(direction, q) / determinant, distance = glm::dot(edgeB, q) / determinant;
				if (u < 0 || v < 0 || u + v > 1 || distance < minimumDistance || distance >= result.Distance)
					continue;
				result = {true, distance, index, {1 - u - v, u, v}};
			}
			node = current.Data.z;
		}
		return result;
	}
} // namespace Bellwether
