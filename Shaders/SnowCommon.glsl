#ifndef SNOW_COMMON_GLSL
#define SNOW_COMMON_GLSL

// Snow Material Physical Constants
const float SnowIOR = 1.31;               // Index of refraction for ice crystals
const float SnowScatterDistance = 0.25;   // Subsurface scattering penetration depth (meters)
const vec3 SnowScatterColor = vec3(0.92, 0.95, 1.0); // Slight blue tint from subsurface
const float SnowRoughness = 0.35;         // Base roughness for fresh snow

// Subsurface Scattering Approximation (Wrap Lighting + Translucency)
vec3 SnowSubsurface(vec3 normal, vec3 lightDir, vec3 viewDir, vec3 albedo, float thickness)
{
	// Wrap lighting simulates light penetrating and wrapping around surface
	float wrap = 0.5;
	float NdotL = dot(normal, lightDir);
	float scatterWrap = max(0.0, (NdotL + wrap) / ((1.0 + wrap) * (1.0 + wrap)));

	// Back-scattering: light penetrating through thin snow
	float backScatter = max(0.0, dot(-normal, lightDir));
	float viewScatter = max(0.0, dot(viewDir, -lightDir));
	float translucency = backScatter * viewScatter;

	// Thickness attenuates scattering
	float distanceAtten = exp(-thickness / SnowScatterDistance);

	// Combine forward wrap and translucent back-scatter
	vec3 scatter = SnowScatterColor * albedo * (scatterWrap * 0.6 + translucency * distanceAtten * 0.4);
	return scatter;
}

// Anisotropic Snow Crystal Sparkle (Directional GGX with crystal orientation)
float SnowAnisotropicSpecular(vec3 normal, vec3 tangent, vec3 bitangent, vec3 halfVec,
                               float roughnessX, float roughnessY)
{
	vec3 H = normalize(halfVec);
	float NdotH = max(dot(normal, H), 0.0);
	float TdotH = dot(tangent, H);
	float BdotH = dot(bitangent, H);

	float ax = roughnessX * roughnessX;
	float ay = roughnessY * roughnessY;

	float denom = TdotH * TdotH / (ax * ax) + BdotH * BdotH / (ay * ay) + NdotH * NdotH;
	float D = 1.0 / (3.14159265 * ax * ay * denom * denom + 0.00001);

	return D;
}

// Multi-Octave Procedural Snow Surface Detail
vec3 SnowProceduralNormal(vec3 worldPos, vec3 baseNormal, float detailStrength)
{
	// Large drifts (low frequency)
	vec2 driftCoord = worldPos.xz * 0.18;
	float drift = sin(driftCoord.x * 1.4 + driftCoord.y * 0.9) * 0.5 +
	              cos(driftCoord.x * 0.7 - driftCoord.y * 1.2) * 0.5;
	drift *= 0.045 * detailStrength;

	// Medium granular crust
	vec2 crustCoord = worldPos.xz * 2.8;
	float crustNoise = fract(sin(dot(floor(crustCoord), vec2(12.9898, 78.233))) * 43758.5453);
	float crust = (crustNoise - 0.5) * 0.065 * detailStrength;

	// Fine crystal structure
	vec2 crystalCoord = worldPos.xz * 8.5;
	float fineNoise = fract(sin(dot(floor(crystalCoord), vec2(41.234, 19.876))) * 27364.1234);
	float fine = (fineNoise - 0.5) * 0.025 * detailStrength;

	// Combine octaves into normal perturbation
	vec3 perturbation = vec3(drift + crust + fine, 0.0, -drift + crust - fine);
	return normalize(baseNormal + perturbation);
}

// Snow Depth-Based Shadowing (Ambient Occlusion from granules)
float SnowMicroOcclusion(vec3 worldPos, vec3 normal)
{
	// Sample multiple nearby points for depth variation
	vec2 aoCoord = worldPos.xz * 4.2;
	float ao = 0.0;

	const vec2 samples[8] = vec2[](
		vec2(0.3, 0.2), vec2(-0.3, 0.2), vec2(0.2, -0.3), vec2(-0.2, -0.3),
		vec2(0.4, 0.0), vec2(-0.4, 0.0), vec2(0.0, 0.4), vec2(0.0, -0.4)
	);

	for (int i = 0; i < 8; i++)
	{
		vec2 offset = samples[i] * 0.12;
		float height = fract(sin(dot(floor(aoCoord + offset), vec2(12.9898, 78.233))) * 43758.5453);
		ao += height;
	}

	ao /= 8.0;

	// Depressions are darker, peaks brighter
	float occlusion = mix(0.75, 1.0, ao);

	// Less occlusion on steep slopes
	occlusion = mix(occlusion, 1.0, 1.0 - normal.y);

	return occlusion;
}

// Enhanced Crystal Glint with Anisotropy
float SnowCrystalGlint(vec3 worldPos, vec3 normal, vec3 halfVec, vec3 tangent, vec3 bitangent,
                       float viewDist, float sunVisibility)
{
	vec2 crystalCoord = worldPos.xz * 16.0;

	// Screen-space derivative footprint for LOD
	float footprint = max(length(dFdx(crystalCoord)), length(dFdy(crystalCoord)));
	float resolved = 1.0 - smoothstep(0.15, 0.75, footprint);

	// Sparse crystal distribution
	float noise = fract(sin(dot(floor(crystalCoord), vec2(12.9898, 78.233))) * 43758.5453);
	float sparse = smoothstep(0.982, 0.997, noise);

	// Soft spot falloff
	float spot = 1.0 - smoothstep(0.05, 0.15, length(fract(crystalCoord) - 0.5));

	// Anisotropic highlight (elongated crystal sparkle)
	float roughnessX = 0.02;  // Sharp along one axis
	float roughnessY = 0.12;  // Softer perpendicular
	float anisoSpec = SnowAnisotropicSpecular(normal, tangent, bitangent, halfVec, roughnessX, roughnessY);
	float glint = pow(max(anisoSpec, 0.0), 0.5) * 0.35;

	// Distance fade
	float distFade = exp(-viewDist * 0.015);

	return glint * sparse * spot * resolved * sunVisibility * distFade;
}

#endif // SNOW_COMMON_GLSL
