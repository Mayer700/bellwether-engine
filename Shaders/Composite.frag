#version 450
// Final composition shader combining HDR, bloom, SSAO and tone mapping
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;

layout(set=0,binding=0) uniform texture2D u_HDR;
layout(set=0,binding=1) uniform texture2D u_Bloom;
layout(set=0,binding=2) uniform texture2D u_SSAO;
layout(set=0,binding=128) uniform sampler u_Sampler;

layout(set=0,binding=256,std140) uniform CompositeParams
{
    vec4 Parameters; // x: exposure, y: bloomIntensity, z: ssaoStrength, w: contrast
    vec4 ColorGrade; // x: saturation, y: temperature, z: tint, w: vignette
} u_Composite;

vec3 ACESFilm(vec3 x)
{
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 ApplyColorGrading(vec3 color)
{
    // Saturation
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(luma), color, u_Composite.ColorGrade.x);

    // Temperature (warm/cool)
    float temp = u_Composite.ColorGrade.y;
    color.r = mix(color.r, color.r * (1.0 + temp * 0.3), abs(temp));
    color.b = mix(color.b, color.b * (1.0 - temp * 0.3), abs(temp));

    // Tint (green/magenta)
    float tint = u_Composite.ColorGrade.z;
    color.g = mix(color.g, color.g * (1.0 + tint * 0.2), abs(tint));

    return color;
}

float Vignette(vec2 uv)
{
    vec2 centered = uv * 2.0 - 1.0;
    float dist = length(centered);
    float strength = u_Composite.ColorGrade.w;
    return (1.0 - smoothstep(1.0 - max(strength, 0.0001), 1.0, dist));
}

void main()
{
    vec3 hdrColor = texture(sampler2D(u_HDR, u_Sampler), v_TexCoord).rgb;
    vec3 bloomColor = texture(sampler2D(u_Bloom, u_Sampler), v_TexCoord).rgb;
    float ao = texture(sampler2D(u_SSAO, u_Sampler), v_TexCoord).r;

    // Apply ambient occlusion
    float ssaoStrength = u_Composite.Parameters.z;
    ao = mix(1.0, ao, ssaoStrength);
    hdrColor *= ao;

    // Add bloom
    float bloomIntensity = u_Composite.Parameters.y;
    hdrColor += bloomColor * bloomIntensity;

    // Exposure
    hdrColor *= u_Composite.Parameters.x;

    // Tone mapping (ACES)
    vec3 toneMapped = ACESFilm(hdrColor);

    // Color grading
    toneMapped = ApplyColorGrading(toneMapped);

    // Contrast
    float contrast = u_Composite.Parameters.w;
    toneMapped = (toneMapped - 0.5) * contrast + 0.5;
    toneMapped = clamp(toneMapped, 0.0, 1.0);

    // Vignette
    float vignette = Vignette(v_TexCoord);
    toneMapped *= vignette;

    // Gamma correction
    toneMapped = pow(toneMapped, vec3(1.0 / 2.2));

    o_Color = vec4(toneMapped, 1.0);
}
