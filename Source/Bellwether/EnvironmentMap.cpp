#include "EnvironmentMap.h"

#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace Bellwether
{

	static constexpr float s_Pi = 3.14159265358979323846f;

	struct EncodedHDRLayout
	{
		size_t PixelOffset;
		bool RunLengthEncoded;
	};
	static EncodedHDRLayout ValidateEncodedHDR(const std::vector<unsigned char>& bytes, int width, int height)
	{
		// stb's flat RGBE decoder does not check the return value of every
		// source read. Validate encoded packet boundaries before giving it data.
		size_t cursor = 0;
		auto line = [&]()
		{
			std::string result;
			while (cursor < bytes.size() && bytes[cursor] != '\n')
			{
				if (result.size() >= 1023 || cursor >= 16384)
					throw std::runtime_error("HDR environment header exceeds supported bounds");
				result += static_cast<char>(bytes[cursor++]);
			}
			if (cursor >= bytes.size())
				throw std::runtime_error("Truncated HDR environment header");
			cursor++;
			if (!result.empty() && result.back() == '\r')
				result.pop_back();
			return result;
		};
		auto signature = line();
		if (signature != "#?RADIANCE" && signature != "#?RGBE")
			throw std::runtime_error("Unsupported HDR environment signature");
		while (!line().empty())
		{
		}
		std::istringstream dimensions(line());
		std::string yAxis, xAxis, extra;
		int encodedHeight = 0, encodedWidth = 0;
		if (!(dimensions >> yAxis >> encodedHeight >> xAxis >> encodedWidth) || dimensions >> extra || yAxis != "-Y" ||
			xAxis != "+X" || encodedWidth != width || encodedHeight != height)
			throw std::runtime_error("HDR environment requires the supported -Y +X panorama orientation");
		auto need = [&](size_t count)
		{
			if (count > bytes.size() - cursor)
				throw std::runtime_error("Truncated HDR environment pixel data");
		};
		need(4);
		bool rle = width >= 8 && bytes[cursor] == 2 && bytes[cursor + 1] == 2 && !(bytes[cursor + 2] & 128);
		EncodedHDRLayout layout{cursor, rle};
		if (!rle)
		{
			need(size_t(width) * height * 4);
			cursor += size_t(width) * height * 4;
		}
		else
			for (int row = 0; row < height; row++)
			{
				need(4);
				if (bytes[cursor] != 2 || bytes[cursor + 1] != 2 ||
					(int(bytes[cursor + 2]) << 8 | bytes[cursor + 3]) != width)
					throw std::runtime_error("Invalid HDR environment scanline marker");
				cursor += 4;
				for (int channel = 0; channel < 4; channel++)
				{
					int decoded = 0;
					while (decoded < width)
					{
						need(1);
						int packet = bytes[cursor++], count = packet > 128 ? packet - 128 : packet;
						if (!count || count > width - decoded)
							throw std::runtime_error("Invalid HDR environment RLE packet length");
						size_t stored = packet > 128 ? 1 : size_t(count);
						need(stored);
						cursor += stored;
						decoded += count;
					}
				}
			}
		if (cursor != bytes.size())
			throw std::runtime_error("HDR environment has unexpected trailing pixel data");
		return layout;
	}

	void EnvironmentImage::Validate() const
	{
		if (Width < 2 || Height < 1 || Width > 4096 || Height > 2048 || Width != Height * 2 ||
			Pixels.size() != size_t(Width) * Height)
			throw std::invalid_argument("HDR environment must be a 2:1 panorama, at most 4096x2048 pixels");
		for (auto value : Pixels)
			for (int channel = 0; channel < 3; channel++)
				if (!std::isfinite(value[channel]) || value[channel] < 0 || value[channel] > 10000)
					throw std::invalid_argument("HDR environment radiance must be finite and within [0,10000]");
	}

	EnvironmentImage EnvironmentImage::Load(const std::filesystem::path& path)
	{
		std::ifstream stream(path, std::ios::binary | std::ios::ate);
		if (!stream || stream.tellg() <= 0 || stream.tellg() > 64 * 1024 * 1024)
			throw std::runtime_error("Cannot read HDR environment or file exceeds 64 MiB: " + path.string());
		std::vector<unsigned char> bytes(static_cast<size_t>(stream.tellg()));
		stream.seekg(0);
		stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		if (!stream)
			throw std::runtime_error("Truncated HDR environment: " + path.string());
		int width = 0, height = 0, channels = 0;
		if (!stbi_is_hdr_from_memory(bytes.data(), int(bytes.size())) ||
			!stbi_info_from_memory(bytes.data(), int(bytes.size()), &width, &height, &channels) || width < 2 ||
			height < 1 || width > 4096 || height > 2048 || width != height * 2)
			throw std::runtime_error("Environment requires a valid 2:1 Radiance HDR panorama up to 4096x2048");
		auto layout = ValidateEncodedHDR(bytes, width, height);
		if (!layout.RunLengthEncoded)
		{
			// Decode checked flat packets directly. This path also avoids relying
			// on stb's unchecked flat-packet read and cross-scope RLE fallback.
			EnvironmentImage result;
			result.Width = static_cast<uint32_t>(width);
			result.Height = static_cast<uint32_t>(height);
			result.Pixels.resize(size_t(width) * height);
			for (size_t index = 0; index < result.Pixels.size(); index++)
			{
				const auto* rgbe = bytes.data() + layout.PixelOffset + index * 4;
				float scale = rgbe[3] ? std::ldexp(1.f, int(rgbe[3]) - 136) : 0.f;
				result.Pixels[index] = glm::vec3(rgbe[0], rgbe[1], rgbe[2]) * scale;
			}
			result.Validate();
			return result;
		}
		auto* decoded = stbi_loadf_from_memory(bytes.data(), int(bytes.size()), &width, &height, &channels, 3);
		std::unique_ptr<float, decltype(&stbi_image_free)> owned(decoded, stbi_image_free);
		if (!decoded)
			throw std::runtime_error("Cannot decode Radiance HDR environment: " + path.string());
		EnvironmentImage result;
		result.Width = static_cast<uint32_t>(width);
		result.Height = static_cast<uint32_t>(height);
		result.Pixels.resize(size_t(width) * height);
		for (size_t index = 0; index < result.Pixels.size(); index++)
			result.Pixels[index] = {decoded[index * 3], decoded[index * 3 + 1], decoded[index * 3 + 2]};
		result.Validate();
		return result;
	}

	glm::vec3 EnvironmentImage::Sample(glm::vec3 direction) const
	{
		// Bake validates once before sampling. The public sampler still rejects
		// invalid handles/directions without rescanning every panorama pixel.
		float lengthSquared = glm::dot(direction, direction);
		if (!Width || !Height || Pixels.size() != size_t(Width) * Height || !std::isfinite(lengthSquared) ||
			lengthSquared < 1e-12f)
			throw std::invalid_argument("Environment lookup requires an image and a finite nonzero direction");
		direction /= std::sqrt(lengthSquared);
		float x = (std::atan2(direction.z, direction.x) / (2 * s_Pi) + .5f) * Width - .5f;
		float y = std::acos(std::clamp(direction.y, -1.f, 1.f)) / s_Pi * Height - .5f;
		int left = int(std::floor(x)), top = int(std::floor(y));
		float fx = x - std::floor(x), fy = y - std::floor(y);
		auto pixel = [&](int px, int py)
		{
			px = (px % int(Width) + int(Width)) % int(Width);
			py = std::clamp(py, 0, int(Height) - 1);
			return Pixels[size_t(py) * Width + px];
		};
		return glm::mix(glm::mix(pixel(left, top), pixel(left + 1, top), fx),
						glm::mix(pixel(left, top + 1), pixel(left + 1, top + 1), fx), fy);
	}

	void EnvironmentBakeOptions::Validate() const
	{
		auto powerOfTwo = [](uint32_t value) { return value && !(value & (value - 1)); };
		if (!powerOfTwo(SkySize) || SkySize < 8 || SkySize > 512 || !powerOfTwo(DiffuseSize) || DiffuseSize < 2 ||
			DiffuseSize > 64 || !powerOfTwo(SpecularSize) || SpecularSize < 8 || SpecularSize > 256 ||
			!powerOfTwo(BRDFSize) || BRDFSize < 8 || BRDFSize > 256 || Samples < 32 || Samples > 1024)
			throw std::invalid_argument(
				"Environment bake sizes must be bounded powers of two and samples in [32,1024]");
	}

	glm::vec3 EnvironmentCubeDirection(uint32_t face, float u, float v)
	{
		if (face >= 6 || !std::isfinite(u) || !std::isfinite(v) || std::abs(u) > 1 || std::abs(v) > 1)
			throw std::invalid_argument("Cube direction requires face [0,5] and coordinates [-1,1]");
		switch (face)
		{
		case 0:
			return glm::normalize(glm::vec3(1, -v, -u));
		case 1:
			return glm::normalize(glm::vec3(-1, -v, u));
		case 2:
			return glm::normalize(glm::vec3(u, 1, v));
		case 3:
			return glm::normalize(glm::vec3(u, -1, -v));
		case 4:
			return glm::normalize(glm::vec3(u, -v, 1));
		default:
			return glm::normalize(glm::vec3(-u, -v, -1));
		}
	}

	static glm::vec2 Hammersley(uint32_t index, uint32_t count)
	{
		uint32_t bits = index;
		bits = (bits << 16u) | (bits >> 16u);
		bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
		bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
		bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
		bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
		return {float(index) / count, float(bits) * 2.3283064365386963e-10f};
	}

	static glm::vec3 ToWorld(glm::vec3 normal, glm::vec3 local)
	{
		auto up = std::abs(normal.z) < .999f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0);
		auto tangent = glm::normalize(glm::cross(up, normal));
		return tangent * local.x + glm::cross(normal, tangent) * local.y + normal * local.z;
	}

	static glm::vec3 GGXSample(glm::vec2 xi, float roughness)
	{
		float alpha = roughness * roughness;
		float cosine = std::sqrt((1 - xi.y) / (1 + (alpha * alpha - 1) * xi.y));
		float sine = std::sqrt(std::max(0.f, 1 - cosine * cosine));
		return {std::cos(2 * s_Pi * xi.x) * sine, std::sin(2 * s_Pi * xi.x) * sine, cosine};
	}

	template <typename Sampler> static EnvironmentCubeLevel MakeCube(uint32_t size, Sampler&& sample)
	{
		EnvironmentCubeLevel result;
		result.Size = size;
		for (uint32_t face = 0; face < 6; face++)
		{
			result.Faces[face].resize(size_t(size) * size);
			for (uint32_t y = 0; y < size; y++)
				for (uint32_t x = 0; x < size; x++)
				{
					auto normal = EnvironmentCubeDirection(face, (float(x) + .5f) * 2 / size - 1,
														   (float(y) + .5f) * 2 / size - 1);
					result.Faces[face][size_t(y) * size + x] = glm::vec4(sample(normal), 1);
				}
		}
		return result;
	}

	EnvironmentLighting EnvironmentLighting::Bake(const EnvironmentImage& source, const EnvironmentBakeOptions& options)
	{
		source.Validate();
		options.Validate();
		std::vector<glm::vec2> sequence;
		for (uint32_t index = 0; index < options.Samples; index++)
			sequence.push_back(Hammersley(index, options.Samples));
		EnvironmentLighting result;
		result.Sky = MakeCube(options.SkySize, [&](glm::vec3 normal) { return source.Sample(normal); });
		result.Diffuse =
			MakeCube(options.DiffuseSize,
					 [&](glm::vec3 normal)
					 {
						 glm::vec3 sum(0);
						 for (auto xi : sequence)
						 {
							 float radius = std::sqrt(xi.y), phi = 2 * s_Pi * xi.x;
							 sum += source.Sample(ToWorld(
								 normal, {radius * std::cos(phi), radius * std::sin(phi), std::sqrt(1 - xi.y)}));
						 }
						 return sum / float(options.Samples);
					 });
		uint32_t levels = 1;
		for (uint32_t size = options.SpecularSize; size > 1; size >>= 1)
			levels++;
		for (uint32_t mip = 0; mip < levels; mip++)
		{
			float roughness = float(mip) / (levels - 1);
			result.Specular.push_back(MakeCube(options.SpecularSize >> mip,
											   [&](glm::vec3 normal)
											   {
												   if (!mip)
													   return source.Sample(normal);
												   glm::vec3 sum(0);
												   float weight = 0;
												   for (auto xi : sequence)
												   {
													   auto halfway = ToWorld(normal, GGXSample(xi, roughness));
													   auto light = 2.f * glm::dot(normal, halfway) * halfway - normal;
													   float normalLight = std::max(glm::dot(normal, light), 0.f);
													   if (normalLight > 0)
													   {
														   sum += source.Sample(light) * normalLight;
														   weight += normalLight;
													   }
												   }
												   return weight > 0 ? sum / weight : glm::vec3(0);
											   }));
		}
		result.BRDFSize = options.BRDFSize;
		result.BRDF.resize(size_t(options.BRDFSize) * options.BRDFSize);
		for (uint32_t y = 0; y < options.BRDFSize; y++)
			for (uint32_t x = 0; x < options.BRDFSize; x++)
			{
				float roughness = (float(y) + .5f) / options.BRDFSize;
				float normalView = (float(x) + .5f) / options.BRDFSize;
				glm::vec3 view(std::sqrt(1 - normalView * normalView), 0, normalView);
				glm::vec2 integrated(0);
				for (auto xi : sequence)
				{
					auto halfway = GGXSample(xi, roughness);
					float viewHalf = std::max(glm::dot(view, halfway), 0.f);
					auto light = 2.f * viewHalf * halfway - view;
					float normalLight = std::max(light.z, 0.f), normalHalf = std::max(halfway.z, 0.f);
					if (normalLight <= 0 || normalHalf <= 0)
						continue;
					// Smith-GGX masking-shadowing, matching the GGX distribution.
					float a2 = std::pow(roughness, 4.f);
					auto masking = [&](float cosine)
					{ return 2 * cosine / (cosine + std::sqrt(a2 + (1 - a2) * cosine * cosine)); };
					float visibility =
						masking(normalView) * masking(normalLight) * viewHalf / (normalHalf * normalView);
					float fresnel = std::pow(1 - viewHalf, 5.f);
					integrated += glm::vec2(1 - fresnel, fresnel) * visibility;
				}
				result.BRDF[size_t(y) * options.BRDFSize + x] = integrated / float(options.Samples);
			}
		return result;
	}

} // namespace Bellwether
