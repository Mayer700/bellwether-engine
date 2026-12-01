#version 450
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;
layout(set=0,binding=256,std140) uniform CameraData
{
    mat4 ViewProjection;
    mat4 LightViewProjection[2];
    vec4 CameraPosition;
    vec4 SunDirection;
    vec4 SunRadianceFog;
    vec4 RenderParameters;
    vec4 EnvironmentParameters;
    mat4 InverseViewProjection;
    vec4 PointLightPosRange[4];
    vec4 PointLightColorIntensity[4];
} u_Camera;
layout(set=0,binding=2) uniform textureCube u_EnvironmentSky;
layout(set=0,binding=129) uniform sampler u_EnvironmentSampler;
void main()
{
    vec2 clip = vec2(v_TexCoord.x*2.-1.,1.-v_TexCoord.y*2.);
    vec4 nearPoint = u_Camera.InverseViewProjection*vec4(clip,0.,1.);
    vec4 farPoint = u_Camera.InverseViewProjection*vec4(clip,1.,1.);
    vec3 direction = normalize(farPoint.xyz/farPoint.w-nearPoint.xyz/nearPoint.w);
    float c = u_Camera.EnvironmentParameters.z, s = u_Camera.EnvironmentParameters.w;
    direction.xz = mat2(c,-s,s,c)*direction.xz;
    vec3 radiance = textureLod(samplerCube(u_EnvironmentSky,u_EnvironmentSampler),direction,0.).rgb;
    o_Color = vec4(min(radiance*u_Camera.EnvironmentParameters.y,vec3(65000.)),1.);
}
