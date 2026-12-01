#version 450
layout(location = 0) in vec2 Position;
layout(location = 1) in vec2 UV;
layout(location = 2) in vec4 Color;
layout(location = 0) out vec2 FragmentUV;
layout(location = 1) out vec4 FragmentColor;
layout(push_constant) uniform Projection { vec2 Scale; vec2 Translation; } Push;
void main()
{
	gl_Position = vec4(Position * Push.Scale + Push.Translation, 0.0, 1.0);
	FragmentUV = UV;
	FragmentColor = Color;
}
