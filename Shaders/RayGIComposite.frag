#version 450
layout(location=0) in vec2 v_TexCoord;
layout(location=0) out vec4 o_Color;
layout(set=0,binding=0) uniform texture2D u_HDR;
layout(set=0,binding=1) uniform texture2D u_GI;
layout(set=0,binding=2) uniform texture2D u_Depth;
layout(set=0,binding=3) uniform texture2D u_Normal;
layout(set=0,binding=128) uniform sampler u_Sampler;
layout(push_constant,std430) uniform Parameters { vec4 Settings; } u_Parameters;
void main()
{
    ivec2 fullSize=textureSize(sampler2D(u_HDR,u_Sampler),0);
    ivec2 fullPixel=clamp(ivec2(v_TexCoord*vec2(fullSize)),ivec2(0),fullSize-1);
    vec3 color=texelFetch(sampler2D(u_HDR,u_Sampler),fullPixel,0).rgb;
    vec4 normal=texelFetch(sampler2D(u_Normal,u_Sampler),fullPixel,0);
    float depth=texelFetch(sampler2D(u_Depth,u_Sampler),fullPixel,0).r;
    vec3 correction=vec3(0); float weight=0.;
    if(normal.w>.5 && depth<1.)
    {
        ivec2 lowSize=textureSize(sampler2D(u_GI,u_Sampler),0),center=fullPixel/4;
        for(int y=-2;y<=2;y++) for(int x=-2;x<=2;x++)
        {
            ivec2 samplePixel=clamp(center+ivec2(x,y),ivec2(0),lowSize-1);
            ivec2 fullSample=min(samplePixel*4+ivec2(2),fullSize-1);
            vec4 sampleNormal=texelFetch(sampler2D(u_Normal,u_Sampler),fullSample,0);
            float sampleDepth=texelFetch(sampler2D(u_Depth,u_Sampler),fullSample,0).r;
            vec4 gi=texelFetch(sampler2D(u_GI,u_Sampler),samplePixel,0);
            float w=exp(-float(x*x+y*y)*.25)*pow(max(dot(normal.xyz,sampleNormal.xyz),0.),32.)*
                exp(-abs(depth-sampleDepth)*1200.)*sampleNormal.w*gi.a;
            correction+=gi.rgb*w; weight+=w;
        }
    }
    if(weight>1e-5) color+=correction/weight*u_Parameters.Settings.x;
    o_Color=vec4(clamp(color,vec3(0),vec3(65000.)),1.);
}
