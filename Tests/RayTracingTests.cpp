#include "Bellwether/RayTracing.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace
{
	int s_Passed = 0, s_Failed = 0;
	void Check(bool value, const char* name)
	{
		std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
		(value ? s_Passed : s_Failed)++;
	}
	template <typename Operation> void Reject(Operation&& operation, const char* name)
	{
		bool rejected = false;
		try
		{
			operation();
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		Check(rejected, name);
	}
	Bellwether::RayTriangle TriangleAt(float z)
	{
		Bellwether::RayTriangle result;
		result.A = {-1, -1, z, 1};
		result.B = {1, -1, z, 1};
		result.C = {0, 1, z, 1};
		return result;
	}
} // namespace

int main()
{
	using namespace Bellwether;
	try
	{
		auto scene = RayScene::Build({TriangleAt(2), TriangleAt(4)});
		auto hit = scene.Trace({0, 0, 0}, {0, 0, 1}, .001f, 10);
		Check(hit.Hit && std::abs(hit.Distance - 2) < 1e-6f, "Nearest actual triangle intersection");
		Check(glm::length(hit.Barycentric - glm::vec3(.25f, .25f, .5f)) < 1e-6f, "Triangle barycentrics are correct");
		Check(!scene.Trace({3, 0, 0}, {0, 0, 1}, .001f, 10).Hit, "Parallel-axis slab rejection outside bounds");
		Check(!scene.Trace({0, 0, 0}, {1, 0, 0}, .001f, 10).Hit, "Ray parallel to triangle misses");
		Check(!scene.Trace({0, 0, 0}, {0, 0, 1}, .001f, 1).Hit, "Finite ray distance excludes farther triangles");
		Check(scene.Trace({0, 0, 6}, {0, 0, -1}, .001f, 10).Distance == 2,
			  "Backface triangles remain conservative occluders");
		Check(scene.Trace({0, 0, 2}, {0, 0, 1}, .01f, 10).Distance == 2,
			  "Minimum ray distance prevents surface self-hit");
		Check(!RayScene::Build({}).Trace({0, 0, 0}, {0, 1, 0}, .001f, 10).Hit,
			  "Empty acceleration structure safely misses");
		auto degenerate = TriangleAt(2);
		degenerate.B = degenerate.A;
		Check(RayScene::Build({degenerate}).GetTriangles().empty(),
			  "Degenerate triangles are excluded before BVH build");
		auto invalid = TriangleAt(2);
		invalid.A.x = std::numeric_limits<float>::quiet_NaN();
		Reject([&] { RayScene::Build({invalid}); }, "Reject nonfinite triangle positions");
		invalid = TriangleAt(2);
		invalid.Emission.x = -1;
		Reject([&] { RayScene::Build({invalid}); }, "Reject invalid secondary-bounce material");
		invalid = TriangleAt(2);
		invalid.Albedo.w = std::numeric_limits<float>::quiet_NaN();
		Reject([&] { RayScene::Build({invalid}); }, "Reject nonfinite metallic factor");
		invalid.Albedo.w = 1.1f;
		Reject([&] { RayScene::Build({invalid}); }, "Reject metallic factor outside physical range");
		Reject([&] { scene.Trace({0, 0, 0}, {0, 0, 2}, .001f, 10); }, "Reject non-unit ray direction");
		Reject([&] { scene.Trace({0, 0, 0}, {0, 0, 0}, .001f, 10); }, "Reject zero ray direction");
		Reject([&] { scene.Trace({0, 0, 0}, {0, 0, 1}, 4, 2); }, "Reject reversed ray interval");
		Reject([&] { scene.Trace({0, 0, 0}, {0, 0, 1}, 0, std::numeric_limits<float>::infinity()); },
			   "Reject unbounded ray interval");
		std::vector<RayTriangle> grid;
		for (int y = -15; y <= 15; y++)
			for (int x = -15; x <= 15; x++)
			{
				auto triangle = TriangleAt(8 + float((x + y + 30) % 7));
				for (auto* vertex : {&triangle.A, &triangle.B, &triangle.C})
				{
					vertex->x += x * 3.f;
					vertex->y += y * 3.f;
				}
				grid.push_back(triangle);
			}
		auto large = RayScene::Build(grid);
		bool agreement = true;
		std::mt19937 random(1987);
		std::uniform_real_distribution<float> position(-46, 46);
		for (int trial = 0; trial < 500; trial++)
		{
			glm::vec3 origin(position(random), position(random), 0);
			auto actual = large.Trace(origin, {0, 0, 1}, .001f, 50);
			float expected = 50;
			bool found = false;
			for (const auto& triangle : grid)
			{
				// Independent 2D inclusion for this axis-aligned planar fixture.
				float cx = triangle.C.x, cy = triangle.C.y - 1;
				float localX = origin.x - cx, localY = origin.y - cy;
				if (localY >= -1 && localY <= 1 && std::abs(localX) <= (1 - localY) * .5f)
				{
					expected = std::min(expected, triangle.A.z);
					found = true;
				}
			}
			agreement &= actual.Hit == found && (!found || std::abs(actual.Distance - expected) < 1e-5f);
		}
		Check(agreement, "BVH agrees with independent planar geometry across 500 deterministic rays");
		bool escapes = true;
		for (size_t index = 0; index < large.GetNodes().size(); index++)
		{
			const auto& node = large.GetNodes()[index];
			escapes &= node.Data.z > index && node.Data.z <= large.GetNodes().size() && node.Data.y <= 4;
		}
		Check(escapes, "Stackless BVH escape links advance within bounded node array");
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Unhandled ray test: " << exception.what() << '\n';
		++s_Failed;
	}
	std::cout << "RAY_TRACING_TEST_COMPLETE " << s_Passed << " passed, " << s_Failed << " failed\n";
	return s_Failed ? 1 : 0;
}
