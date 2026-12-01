#version 450
// Screen-space ambient occlusion (SSAO) shader
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_AO;

layout(set=0,binding=0) uniform texture2D u_Depth;
layout(set=0,binding=1) uniform texture2D u_Normal;
layout(set=0,binding=128) uniform sampler u_Sampler;

layout(set=0,binding=256,std140) uniform SSAOParams
{
    mat4 Projection;
    mat4 InverseProjection;
    vec4 Samples[64];
    vec4 Parameters; // x: radius, y: bias, z: intensity, w: sample count
} u_Params;

vec3 ReconstructPosition(vec2 uv, float depth)
{
    vec4 clipSpace = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 viewSpace = u_Params.InverseProjection * clipSpace;
    return viewSpace.xyz / viewSpace.w;
}

void main()
{
    float depth = texture(sampler2D(u_Depth, u_Sampler), v_TexCoord).r;
    if (depth >= 1.0)
    {
        o_AO = vec4(1.0);
        return;
    }

    vec3 normal = normalize(texture(sampler2D(u_Normal, u_Sampler), v_TexCoord).xyz * 2.0 - 1.0);
    vec3 position = ReconstructPosition(v_TexCoord, depth);

    // Create TBN matrix for hemisphere sampling
    vec3 randomVec = normalize(vec3(
        fract(sin(dot(v_TexCoord, vec2(12.9898, 78.233))) * 43758.5453),
        fract(sin(dot(v_TexCoord, vec2(93.9898, 67.345))) * 43758.5453),
        0.0
    ));
    vec3 tangent = normalize(randomVec - normal * dot(randomVec, normal));
    vec3 bitangent = cross(normal, tangent);
    mat3 TBN = mat3(tangent, bitangent, normal);

    float occlusion = 0.0;
    int sampleCount = int(u_Params.Parameters.w);
    float radius = u_Params.Parameters.x;
    float bias = u_Params.Parameters.y;

    for (int i = 0; i < sampleCount; i++)
    {
        vec3 samplePos = position + TBN * u_Params.Samples[i].xyz * radius;

        vec4 offset = u_Params.Projection * vec4(samplePos, 1.0);
        offset.xyz /= offset.w;
        offset.xy = offset.xy * 0.5 + 0.5;

        float sampleDepth = texture(sampler2D(u_Depth, u_Sampler), offset.xy).r;
        vec3 sampleWorldPos = ReconstructPosition(offset.xy, sampleDepth);

        float rangeCheck = smoothstep(0.0, 1.0, radius / abs(position.z - sampleWorldPos.z));
        occlusion += (sampleWorldPos.z >= samplePos.z + bias ? 1.0 : 0.0) * rangeCheck;
    }

    occlusion = 1.0 - (occlusion / float(sampleCount));
    occlusion = pow(occlusion, u_Params.Parameters.z);

    o_AO = vec4(vec3(occlusion), 1.0);
}
