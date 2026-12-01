#version 450
// Bloom extraction and blur shader
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;

layout(set=0,binding=0) uniform texture2D u_Input;
layout(set=0,binding=128) uniform sampler u_Sampler;

layout(push_constant) uniform BloomParams
{
    vec4 Parameters; // x: threshold, y: knee, z: intensity, w: mode (0=extract, 1=blur)
    vec2 TexelSize;
} u_Bloom;

vec3 ExtractBrightness(vec3 color)
{
    float threshold = u_Bloom.Parameters.x;
    float knee = u_Bloom.Parameters.y;

    float brightness = max(color.r, max(color.g, color.b));
    float soft = brightness - threshold + knee;
    soft = clamp(soft, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 0.00001);

    float contribution = max(soft, brightness - threshold);
    contribution /= max(brightness, 0.00001);

    return color * contribution;
}

vec3 BlurSample(vec2 uv, vec2 offset, float weight)
{
    return texture(sampler2D(u_Input, u_Sampler), uv + offset * u_Bloom.TexelSize).rgb * weight;
}

vec3 Blur13Tap()
{
    vec3 result = texture(sampler2D(u_Input, u_Sampler), v_TexCoord).rgb * 0.1964825;

    result += BlurSample(v_TexCoord, vec2(1.41176, 0.0), 0.2969069);
    result += BlurSample(v_TexCoord, vec2(-1.41176, 0.0), 0.2969069);
    result += BlurSample(v_TexCoord, vec2(0.0, 1.41176), 0.2969069);
    result += BlurSample(v_TexCoord, vec2(0.0, -1.41176), 0.2969069);

    result += BlurSample(v_TexCoord, vec2(3.29412, 0.0), 0.0944369);
    result += BlurSample(v_TexCoord, vec2(-3.29412, 0.0), 0.0944369);
    result += BlurSample(v_TexCoord, vec2(0.0, 3.29412), 0.0944369);
    result += BlurSample(v_TexCoord, vec2(0.0, -3.29412), 0.0944369);

    result += BlurSample(v_TexCoord, vec2(5.17647, 0.0), 0.0104822);
    result += BlurSample(v_TexCoord, vec2(-5.17647, 0.0), 0.0104822);
    result += BlurSample(v_TexCoord, vec2(0.0, 5.17647), 0.0104822);
    result += BlurSample(v_TexCoord, vec2(0.0, -5.17647), 0.0104822);

    return result;
}

void main()
{
    int mode = int(u_Bloom.Parameters.w);

    if (mode == 0)
    {
        // Brightness extraction
        vec3 color = texture(sampler2D(u_Input, u_Sampler), v_TexCoord).rgb;
        o_Color = vec4(ExtractBrightness(color), 1.0);
    }
    else
    {
        // 13-tap Kawase blur
        o_Color = vec4(Blur13Tap(), 1.0);
    }
}
