#version 450
layout(location=0) in vec3 v_WorldPosition;
layout(location=1) in vec3 v_Normal;
layout(location=2) in vec2 v_TexCoord;
layout(location=3) in vec4 v_Tangent;
layout(location=4) in vec4 v_Color;
layout(location=0) out vec4 o_Color;
layout(location=1) out vec4 o_Normal;
layout(location=2) out vec4 o_Albedo;
layout(location=3) out vec4 o_DiffuseAmbient;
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
layout(push_constant,std430) uniform ObjectData
{
    mat4 Transform;
    vec4 AlbedoRoughness;
    vec4 EmissionMetallic;
    vec4 Surface;
} u_Object;
layout(set=1,binding=256,std140) uniform MaterialData { vec4 Parameters; vec4 Coverage; } u_Material;
layout(set=1,binding=0) uniform texture2D u_BaseColor;
layout(set=1,binding=1) uniform texture2D u_MetalRough;
layout(set=1,binding=2) uniform texture2D u_NormalMap;
layout(set=1,binding=3) uniform texture2D u_Occlusion;
layout(set=1,binding=4) uniform texture2D u_Emissive;
layout(set=1,binding=128) uniform sampler u_BaseSampler;
layout(set=1,binding=129) uniform sampler u_MetalSampler;
layout(set=1,binding=130) uniform sampler u_NormalSampler;
layout(set=1,binding=131) uniform sampler u_OcclusionSampler;
layout(set=1,binding=132) uniform sampler u_EmissiveSampler;
const float Pi = 3.14159265359;
layout(set=0,binding=0) uniform texture2D u_ShadowNear;
layout(set=0,binding=1) uniform texture2D u_ShadowFar;
layout(set=0,binding=128) uniform sampler u_ShadowSampler;
layout(set=0,binding=2) uniform textureCube u_EnvironmentSky;
layout(set=0,binding=3) uniform textureCube u_EnvironmentDiffuse;
layout(set=0,binding=4) uniform textureCube u_EnvironmentSpecular;
layout(set=0,binding=5) uniform texture2D u_EnvironmentBRDF;
layout(set=0,binding=129) uniform sampler u_EnvironmentSampler;
vec3 EnvironmentDirection(vec3 direction)
{
    float c = u_Camera.EnvironmentParameters.z, s = u_Camera.EnvironmentParameters.w;
    direction.xz = mat2(c,-s,s,c)*direction.xz;
    return direction;
}
float CascadeVisibility(texture2D depthTexture,mat4 lightMatrix,vec3 position,vec3 normal)
{
    vec4 projected = lightMatrix * vec4(position+normal*.02,1.);
    vec3 clip = projected.xyz/projected.w;
    vec2 uv = vec2(clip.x*.5+.5,.5-clip.y*.5);
    if(any(lessThan(uv,vec2(0.))) || any(greaterThan(uv,vec2(1.))) || clip.z<0. || clip.z>1.)
        return 1.;
    vec2 texel = 1./vec2(textureSize(sampler2D(depthTexture,u_ShadowSampler),0));
    float bias = .00008+.00010*(1.-max(dot(normal,normalize(u_Camera.SunDirection.xyz)),0.));
    float visibility = 0.;
    for(int y=-2;y<=2;y++)
        for(int x=-2;x<=2;x++)
            visibility += clip.z-bias <= texture(sampler2D(depthTexture,u_ShadowSampler),uv+vec2(x,y)*texel).r ? 1. : 0.;
    return visibility/25.;
}
float ShadowMapContactVisibility(vec3 position, vec3 normal, vec3 lightDir)
{
    vec4 p0 = u_Camera.LightViewProjection[0] * vec4(position + normal * 0.015, 1.0);
    vec4 p1 = u_Camera.LightViewProjection[0] * vec4(position + normal * 0.015 + lightDir * 0.55, 1.0);
    vec3 c0 = p0.xyz / p0.w;
    vec3 c1 = p1.xyz / p1.w;
    vec3 rayStep = (c1 - c0) / 4.0;
    vec3 rayPos = c0 + rayStep * 0.5;
    float occluded = 0.0;
    for(int step = 0; step < 4; ++step)
    {
        vec2 uv = vec2(rayPos.x * 0.5 + 0.5, 0.5 - rayPos.y * 0.5);
        if(uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0 && rayPos.z >= 0.0 && rayPos.z <= 1.0)
        {
            float sampledDepth = texture(sampler2D(u_ShadowNear, u_ShadowSampler), uv).r;
            if(rayPos.z - 0.00015 > sampledDepth)
            {
                occluded += 1.0;
            }
        }
        rayPos += rayStep;
    }
    return 1.0 - (occluded / 4.0) * 0.65;
}
float SunVisibility(vec3 position,vec3 normal)
{
    if(u_Camera.RenderParameters.x<.5)
        return 1.;
    vec4 nearClip = u_Camera.LightViewProjection[0]*vec4(position,1.);
    float edge = max(abs(nearClip.x),abs(nearClip.y))/nearClip.w;
    float farVisibility = CascadeVisibility(u_ShadowFar,u_Camera.LightViewProjection[1],position,normal);
    float baseVisibility;
    if(edge>=.98)
        baseVisibility = farVisibility;
    else
        baseVisibility = mix(CascadeVisibility(u_ShadowNear,u_Camera.LightViewProjection[0],position,normal),farVisibility,smoothstep(.78,.98,edge));

    if(edge < .85 && u_Camera.RenderParameters.z > 0.)
    {
        baseVisibility *= mix(1.,ShadowMapContactVisibility(position, normal, normalize(u_Camera.SunDirection.xyz)),u_Camera.RenderParameters.z);
    }
    return baseVisibility;
}
void main()
{
    bool front = gl_FrontFacing != (determinant(mat3(u_Object.Transform)) < 0.);
    if(u_Material.Coverage.z < .5 && !front)
        discard;
    vec4 base = texture(sampler2D(u_BaseColor,u_BaseSampler),v_TexCoord)*v_Color;
    if(u_Material.Coverage.y > .5 && base.a*u_Material.Coverage.x < u_Material.Parameters.z)
        discard;
    vec3 factor = u_Material.Coverage.w > .5 ? pow(u_Object.AlbedoRoughness.rgb,vec3(2.2)) : u_Object.AlbedoRoughness.rgb;
    vec3 albedo = factor*base.rgb;
    vec3 normal = normalize(v_Normal);
    if(u_Material.Parameters.w > .5)
    {
        vec3 tangent = normalize(v_Tangent.xyz-normal*dot(normal,v_Tangent.xyz));
        vec3 bitangent = v_Tangent.w*cross(normal,tangent);
        vec3 mapped = texture(sampler2D(u_NormalMap,u_NormalSampler),v_TexCoord).xyz*2.-1.;
        mapped.xy *= u_Material.Parameters.x;
        normal = normalize(mat3(tangent,bitangent,normal)*mapped);
    }
    if(u_Material.Coverage.z > .5 && u_Material.Coverage.w < .5 && !front)
        normal = -normal;

    // Dual-Frequency Procedural Snow Micro-Normals
    if(u_Object.Surface.x > .5 && normal.y > 0.70)
    {
        vec2 driftCoord = v_WorldPosition.xz * 0.35;
        float drift = sin(driftCoord.x + driftCoord.y * 0.6) * 0.035;
        vec2 crustCoord = v_WorldPosition.xz * 3.2;
        float crust = (fract(sin(dot(floor(crustCoord), vec2(12.9898, 78.233))) * 43758.5453) - 0.5) * 0.055;
        normal = normalize(normal + vec3(drift + crust, 0.0, drift - crust));
    }

    // Procedural Slope-Based Cliff Rock & Strata Detailing (Breaks up flat snow)
    if(u_Object.Surface.x > .5)
    {
        float slope = clamp((0.84 - normal.y) * 4.5, 0.0, 1.0);
        if(slope > 0.001)
        {
            float strata = sin(v_WorldPosition.y * 1.6 + v_WorldPosition.x * 0.15) * 0.5 + 0.5;
            float rockNoise = fract(sin(dot(floor(v_WorldPosition.xz * 1.3), vec2(19.123, 71.554))) * 37452.12);
            vec3 rockColor = mix(vec3(0.22, 0.20, 0.19), vec3(0.35, 0.31, 0.27), strata * 0.5 + rockNoise * 0.3);
            vec3 dirtColor = vec3(0.38, 0.32, 0.25);
            float transition = smoothstep(0.0, 0.35, slope) * (1.0 - smoothstep(0.35, 0.75, slope));
            vec3 cliffMaterial = mix(rockColor, dirtColor, transition * 0.55);
            albedo = mix(albedo, cliffMaterial, slope);
        }
    }
    vec3 viewDirection = normalize(u_Camera.CameraPosition.xyz-v_WorldPosition);
    vec3 lightDirection = normalize(u_Camera.SunDirection.xyz);
    vec3 halfwayDirection = normalize(lightDirection+viewDirection);
    float normalLight = max(dot(normal,lightDirection),0.);
    float normalView = max(dot(normal,viewDirection),.001);
    float normalHalfway = max(dot(normal,halfwayDirection),0.);
    vec4 metalRough = texture(sampler2D(u_MetalRough,u_MetalSampler),v_TexCoord);
    float roughness = max(.045,u_Object.AlbedoRoughness.a*metalRough.g);
    float alphaSquared = pow(roughness,4.);
    float distribution = alphaSquared / (Pi*pow(normalHalfway*normalHalfway*(alphaSquared-1.)+1.,2.)+.00001);
    float geometryK = pow(roughness+1.,2.)/8.;
    float geometry = normalLight/(normalLight*(1.-geometryK)+geometryK)*normalView/(normalView*(1.-geometryK)+geometryK);
    float metallic = u_Object.EmissionMetallic.a*metalRough.b;
    vec3 reflection = mix(vec3(.04),albedo,metallic);
    vec3 fresnel = reflection+(1.-reflection)*pow(1.-max(dot(halfwayDirection,viewDirection),0.),5.);
    vec3 specular = distribution*geometry*fresnel/(4.*normalLight*normalView+.001);
    vec3 ambient = albedo*mix(vec3(.10,.15,.23),vec3(.32,.43,.59),normal.y*.5+.5);
    vec3 diffuseAmbient = ambient;
    vec3 diffuseTransfer = albedo;
    if(u_Camera.EnvironmentParameters.x>.5)
    {
        vec3 irradiance = textureLod(samplerCube(u_EnvironmentDiffuse,u_EnvironmentSampler),EnvironmentDirection(normal),0.).rgb;
        vec3 reflected = EnvironmentDirection(reflect(-viewDirection,normal));
        vec3 prefiltered = textureLod(samplerCube(u_EnvironmentSpecular,u_EnvironmentSampler),reflected,roughness*u_Camera.RenderParameters.w).rgb;
        vec2 brdf = textureLod(sampler2D(u_EnvironmentBRDF,u_EnvironmentSampler),vec2(normalView,roughness),0.).rg;
        vec3 indirectFresnel = reflection+(max(vec3(1.-roughness),reflection)-reflection)*pow(1.-normalView,5.);
        vec3 diffuse = (1.-indirectFresnel)*(1.-metallic)*albedo*irradiance;
        vec3 indirectSpecular = prefiltered*(reflection*brdf.x+brdf.y);
        ambient = (diffuse+indirectSpecular)*u_Camera.EnvironmentParameters.y;
        diffuseAmbient = diffuse*u_Camera.EnvironmentParameters.y;
        diffuseTransfer = (1.-indirectFresnel)*(1.-metallic)*albedo;
    }
    float materialAO = mix(1.,texture(sampler2D(u_Occlusion,u_OcclusionSampler),v_TexCoord).r,u_Material.Parameters.y);
    ambient *= materialAO;
    float sunVisibility = SunVisibility(v_WorldPosition,normal);
    vec3 color = ambient+((1.-fresnel)*(1.-metallic)*albedo/Pi+specular)*u_Camera.SunRadianceFog.rgb*normalLight*sunVisibility;

    // Multi-Point Light Evaluation (Village lanterns, campfires, torches)
    int pointLightCount = int(u_Camera.RenderParameters.y);
    for(int i = 0; i < pointLightCount; ++i)
    {
        vec3 lightPos = u_Camera.PointLightPosRange[i].xyz;
        float radius = u_Camera.PointLightPosRange[i].w;
        vec3 lightColor = u_Camera.PointLightColorIntensity[i].rgb;
        float intensity = u_Camera.PointLightColorIntensity[i].w;

        vec3 toLight = lightPos - v_WorldPosition;
        float dist = length(toLight);
        if (dist < radius && radius > 0.001)
        {
            vec3 pLightDir = toLight / dist;
            float atten = clamp(1.0 - (dist / radius), 0.0, 1.0);
            atten = (atten * atten) / (dist * dist + 1.0);

            vec3 pRadiance = lightColor * intensity * atten * 12.0;
            vec3 pHalfway = normalize(pLightDir + viewDirection);
            float pNormLight = max(dot(normal, pLightDir), 0.0);
            float pNormHalf = max(dot(normal, pHalfway), 0.0);

            float pDist = alphaSquared / (Pi * pow(pNormHalf * pNormHalf * (alphaSquared - 1.0) + 1.0, 2.0) + 0.00001);
            float pGeom = pNormLight / (pNormLight * (1.0 - geometryK) + geometryK) * normalView / (normalView * (1.0 - geometryK) + geometryK);
            vec3 pFresnel = reflection + (1.0 - reflection) * pow(1.0 - max(dot(pHalfway, viewDirection), 0.0), 5.0);
            vec3 pSpecular = pDist * pGeom * pFresnel / (4.0 * pNormLight * normalView + 0.001);

            vec3 pDiffuse = (1.0 - pFresnel) * (1.0 - metallic) * albedo / Pi;
            color += (pDiffuse + pSpecular) * pRadiance * pNormLight;
        }
    }

    // Ice and Wet Surface Fresnel Enhancement
    if(u_Object.Surface.x > .5 && (roughness < 0.60 || normal.y > 0.85))
    {
        float iceFresnel = pow(1.0 - normalView, 4.0) * 0.20;
        vec3 skyReflection = mix(vec3(0.55, 0.70, 0.88), vec3(0.85, 0.92, 1.0), normalView);
        color += skyReflection * iceFresnel * (1.0 - metallic);
    }

    // Snow crystalline sparkle under direct light
    vec2 crystalCoord = v_WorldPosition.xz * 14.0;
    float crystalFootprint = max(length(dFdx(crystalCoord)), length(dFdy(crystalCoord)));
    if (u_Object.Surface.x > .5 && normal.y > 0.45 && normalLight > 0.05 && sunVisibility > 0.0)
    {
        float resolved = 1.0 - smoothstep(0.20, 0.85, crystalFootprint);
        float crystalNoise = fract(sin(dot(floor(crystalCoord), vec2(12.9898, 78.233))) * 43758.5453);
        float sparseCrystals = smoothstep(0.985, 0.998, crystalNoise);
        float spot = 1.0 - smoothstep(0.06, 0.18, length(fract(crystalCoord) - 0.5));
        float glint = pow(max(dot(normal, halfwayDirection), 0.0), 160.0);
        color += albedo * u_Camera.SunRadianceFog.rgb * glint * sparseCrystals * spot * resolved * sunVisibility * 0.12;
    }

    color += u_Object.EmissionMetallic.rgb*texture(sampler2D(u_Emissive,u_EmissiveSampler),v_TexCoord).rgb;

    // Volumetric Atmospheric Inscattering & Winter Mountain Mist
    float distToCamera = length(u_Camera.CameraPosition.xyz - v_WorldPosition);
    float baseFog = 1.0 - exp(-distToCamera * u_Camera.SunRadianceFog.w);

    vec3 fogColor = vec3(0.25, 0.36, 0.50);
    if(u_Camera.EnvironmentParameters.x > 0.5)
        fogColor = textureLod(samplerCube(u_EnvironmentSky, u_EnvironmentSampler), EnvironmentDirection(-viewDirection), 0.0).rgb * u_Camera.EnvironmentParameters.y;

    // Atmospheric sun inscattering (Mie scattering forward peak)
    float sunScattering = pow(max(dot(-viewDirection, lightDirection), 0.0), 8.0);
    vec3 mistColor = mix(fogColor, u_Camera.SunRadianceFog.rgb * 0.4, sunScattering * 0.7);

    // Height fog settling into lower terrain / snow valleys
    float heightFog = exp(-max(v_WorldPosition.y - 2.0, 0.0) * 0.07);
    float finalFog = clamp(baseFog * (1.0 + heightFog * 0.85), 0.0, 1.0);

    color = mix(color, mistColor, finalFog);
    o_Color = vec4(min(color, vec3(65000.0)), 1.0);
    o_Normal = vec4(normal,1.);
    o_Albedo = vec4(diffuseTransfer*materialAO*(1.-finalFog),1.);
    o_DiffuseAmbient = vec4(diffuseAmbient*materialAO*(1.-finalFog),1.);
}
