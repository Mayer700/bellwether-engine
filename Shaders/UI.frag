#version 450
layout(set = 0, binding = 0) uniform texture2D Font;
layout(set = 0, binding = 128) uniform sampler FontSampler;
layout(location = 0) in vec2 FragmentUV;
layout(location = 1) in vec4 FragmentColor;
layout(location = 0) out vec4 OutputColor;
void main()
{
	OutputColor = FragmentColor * texture(sampler2D(Font, FontSampler), FragmentUV);
}
