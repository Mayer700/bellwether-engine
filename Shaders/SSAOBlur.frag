#version 450
// Bilateral blur for SSAO to preserve edges
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;

layout(set=0,binding=0) uniform texture2D u_Input;
layout(set=0,binding=128) uniform sampler u_Sampler;

layout(push_constant) uniform BlurParams
{
    vec2 Direction; // (1,0) for horizontal, (0,1) for vertical
    vec2 TexelSize;
} u_Blur;

void main()
{
    const int KERNEL_SIZE = 4;
    const float WEIGHTS[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

    vec3 result = texture(sampler2D(u_Input, u_Sampler), v_TexCoord).rgb * WEIGHTS[0];

    for (int i = 1; i < KERNEL_SIZE + 1; i++)
    {
        vec2 offset = u_Blur.Direction * u_Blur.TexelSize * float(i);
        result += texture(sampler2D(u_Input, u_Sampler), v_TexCoord + offset).rgb * WEIGHTS[i];
        result += texture(sampler2D(u_Input, u_Sampler), v_TexCoord - offset).rgb * WEIGHTS[i];
    }

    o_Color = vec4(result, 1.0);
}
