#version 450
// Atmospheric scattering shader for realistic sky and fog
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;

layout(set=0,binding=256,std140) uniform AtmosphereData
{
    mat4 InverseViewProjection;
    vec4 CameraPosition;
    vec4 SunDirection;
    vec4 SunColor; // rgb: color, a: intensity
    vec4 RayleighScattering; // rgb: coefficients, a: scale height
    vec4 MieScattering; // rgb: coefficient, a: scale height
    vec4 Parameters; // x: planet radius, y: atmosphere radius, z: mie g, w: sun disk size
} u_Atmosphere;

const int SAMPLE_COUNT = 16;
const float PI = 3.14159265359;

vec2 RaySphereIntersection(vec3 origin, vec3 direction, float radius)
{
    float b = dot(origin, direction);
    float c = dot(origin, origin) - radius * radius;
    float discriminant = b * b - c;

    if (discriminant < 0.0)
        return vec2(-1.0);

    float sqrtDisc = sqrt(discriminant);
    return vec2(-b - sqrtDisc, -b + sqrtDisc);
}

vec3 ComputeScattering(vec3 origin, vec3 direction, float maxDistance)
{
    float planetRadius = u_Atmosphere.Parameters.x;
    float atmosphereRadius = u_Atmosphere.Parameters.y;

    vec2 intersection = RaySphereIntersection(origin, direction, atmosphereRadius);
    if (intersection.x < 0.0)
        return vec3(0.0);

    float rayLength = min(intersection.y, maxDistance);
    if (rayLength <= 0.0)
        return vec3(0.0);

    float stepSize = rayLength / float(SAMPLE_COUNT);
    vec3 rayleighAccum = vec3(0.0);
    vec3 mieAccum = vec3(0.0);

    vec3 rayleighCoeff = u_Atmosphere.RayleighScattering.rgb;
    float mieCoeff = u_Atmosphere.MieScattering.r;

    float rayleighScaleHeight = u_Atmosphere.RayleighScattering.a;
    float mieScaleHeight = u_Atmosphere.MieScattering.a;

    vec3 sunDir = normalize(u_Atmosphere.SunDirection.xyz);

    for (int i = 0; i < SAMPLE_COUNT; i++)
    {
        float t = (float(i) + 0.5) * stepSize;
        vec3 samplePos = origin + direction * t;
        float height = length(samplePos) - planetRadius;

        if (height < 0.0)
            break;

        float rayleighDensity = exp(-height / rayleighScaleHeight);
        float mieDensity = exp(-height / mieScaleHeight);

        rayleighAccum += rayleighCoeff * rayleighDensity * stepSize;
        mieAccum += vec3(mieCoeff) * mieDensity * stepSize;
    }

    float mu = dot(direction, sunDir);

    // Rayleigh phase function
    float rayleighPhase = 3.0 / (16.0 * PI) * (1.0 + mu * mu);

    // Mie phase function (Henyey-Greenstein)
    float g = u_Atmosphere.Parameters.z;
    float miePhase = 3.0 / (8.0 * PI) * ((1.0 - g * g) * (1.0 + mu * mu)) /
                     ((2.0 + g * g) * pow(1.0 + g * g - 2.0 * g * mu, 1.5));

    vec3 sunIntensity = u_Atmosphere.SunColor.rgb * u_Atmosphere.SunColor.a;

    vec3 scattering = sunIntensity * (rayleighAccum * rayleighPhase + mieAccum * miePhase);

    // Add sun disk
    float sunDiskSize = u_Atmosphere.Parameters.w;
    float sunDisk = smoothstep(sunDiskSize, sunDiskSize * 0.95, acos(mu));
    scattering += sunIntensity * sunDisk;

    return scattering;
}

void main()
{
    vec2 clip = vec2(v_TexCoord.x * 2.0 - 1.0, 1.0 - v_TexCoord.y * 2.0);
    vec4 nearPoint = u_Atmosphere.InverseViewProjection * vec4(clip, 0.0, 1.0);
    vec4 farPoint = u_Atmosphere.InverseViewProjection * vec4(clip, 1.0, 1.0);

    vec3 rayOrigin = nearPoint.xyz / nearPoint.w;
    vec3 rayDirection = normalize(farPoint.xyz / farPoint.w - rayOrigin);

    vec3 scattering = ComputeScattering(u_Atmosphere.CameraPosition.xyz, rayDirection, 100000.0);

    o_Color = vec4(scattering, 1.0);
}
