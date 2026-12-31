#version 450
#extension GL_ARB_separate_shader_objects : enable

#define VIEW_DESCRIPTOR_SET 0
#define MATERIAL_DESCRIPTOR_SET 1

const float PI = 3.14159265359;
const float RECIPROCAL_PI = 0.31830988618;

layout(set = MATERIAL_DESCRIPTOR_SET, binding = 0) uniform sampler2D baseColorMap;
layout(set = MATERIAL_DESCRIPTOR_SET, binding = 1) uniform sampler2D normalMap;
layout(set = MATERIAL_DESCRIPTOR_SET, binding = 2) uniform ImpostorParams
{
    vec4 pivotAndSize;
    vec4 material;
    vec4 extra;
} params;

layout(constant_id = 3) const int lightDataSize = 256;
layout(set = VIEW_DESCRIPTOR_SET, binding = 0) uniform LightData
{
    vec4 values[lightDataSize];
} lightData;

layout(location = 0) in vec3 eyePos;
layout(location = 1) in vec3 viewDir;
layout(location = 2) in vec2 cardUv;
layout(location = 3) in vec3 viewObj;
layout(location = 4) in vec4 instanceRotation;

layout(location = 0) out vec4 outColor;

layout(push_constant) uniform PushConstants
{
    mat4 projection;
    mat4 modelView;
} pc;

vec3 rotate(vec4 q, vec3 v)
{
    vec3 qvec = vec3(q[0], q[1], q[2]);
    vec3 uv = cross(qvec, v);
    vec3 uuv = cross(qvec, uv);
    uv *= (2.0 * q[3]);
    uuv *= 2.0;
    return v + uv + uuv;
}

vec2 hemiOctEncode(vec3 direction)
{
    vec3 n = normalize(direction);
    n.z = max(n.z, 0.0);
    n.xy /= max(abs(n.x) + abs(n.y) + abs(n.z), 1.0e-8);
    return vec2(n.x + n.y, n.x - n.y) * 0.5 + 0.5;
}

vec2 frameUv(vec2 frameIndex, vec2 localUv, float framesXY)
{
    float pad = 0.5 / params.extra.y;
    vec2 clamped = clamp(localUv, vec2(pad), vec2(1.0 - pad));
    return (frameIndex + clamped) / framesXY;
}

void pickFrames(vec3 viewDirection, float framesXY, out vec2 frame0, out vec2 frame1, out vec2 frame2, out vec3 weights)
{
    vec2 grid = hemiOctEncode(viewDirection) * (framesXY - 1.0);
    vec2 base = min(floor(grid), vec2(framesXY - 2.0));
    vec2 fracPart = grid - base;
    if (fracPart.x + fracPart.y < 1.0)
    {
        frame0 = base;
        frame1 = base + vec2(1.0, 0.0);
        frame2 = base + vec2(0.0, 1.0);
        weights = vec3(1.0 - fracPart.x - fracPart.y, fracPart.x, fracPart.y);
    }
    else
    {
        frame0 = base + vec2(1.0, 1.0);
        frame1 = base + vec2(1.0, 0.0);
        frame2 = base + vec2(0.0, 1.0);
        weights = vec3(fracPart.x + fracPart.y - 1.0, 1.0 - fracPart.y, 1.0 - fracPart.x);
    }
}

vec4 sampleBlended(sampler2D atlas, vec2 frame0, vec2 frame1, vec2 frame2, vec3 weights, vec2 localUv, float framesXY)
{
    vec4 c0 = texture(atlas, frameUv(frame0, localUv, framesXY));
    vec4 c1 = texture(atlas, frameUv(frame1, localUv, framesXY));
    vec4 c2 = texture(atlas, frameUv(frame2, localUv, framesXY));
    return c0 * weights.x + c1 * weights.y + c2 * weights.z;
}

float specularReflection(float reflectance0, float reflectance90, float VdotH)
{
    return reflectance0 + (reflectance90 - reflectance90 * reflectance0) * exp2((-5.55473 * VdotH - 6.98316) * VdotH);
}

vec3 shadePbr(vec3 albedo, vec3 n, vec3 v, vec3 l, float roughness, float metallic, float specular)
{
    vec3 h = normalize(l + v);
    float NdotL = clamp(dot(n, l), 0.001, 1.0);
    float NdotV = clamp(abs(dot(n, v)), 0.001, 1.0);
    float NdotH = clamp(dot(n, h), 0.0, 1.0);
    float VdotH = clamp(dot(v, h), 0.0, 1.0);

    float alpha = roughness * roughness;
    float alphaSq = alpha * alpha;
    float denom = (NdotH * alphaSq - NdotH) * NdotH + 1.0;
    float D = alphaSq / (PI * denom * denom);

    float r = alphaSq;
    float attenuationL = 2.0 * NdotL / (NdotL + sqrt(r + (1.0 - r) * (NdotL * NdotL)));
    float attenuationV = 2.0 * NdotV / (NdotV + sqrt(r + (1.0 - r) * (NdotV * NdotV)));
    float G = attenuationL * attenuationV;

    vec3 F0 = mix(vec3(specular), albedo, metallic);
    float reflectance = max(max(F0.r, F0.g), F0.b);
    float reflectance90 = clamp(reflectance * 25.0, 0.0, 1.0);
    float F = specularReflection(reflectance, reflectance90, VdotH);
    vec3 fresnel = mix(F0, vec3(1.0), F);

    vec3 diffuseColor = albedo * (1.0 - specular) * (1.0 - metallic);
    float fd90 = 0.5 + 2.0 * VdotH * VdotH * roughness;
    float lightScatter = 1.0 + (fd90 - 1.0) * pow(1.0 - NdotL, 5.0);
    float viewScatter = 1.0 + (fd90 - 1.0) * pow(1.0 - NdotV, 5.0);
    vec3 diffuse = diffuseColor * RECIPROCAL_PI * lightScatter * viewScatter;
    vec3 spec = fresnel * G * D / (4.0 * NdotL * NdotV);
    return NdotL * (diffuse + spec);
}

void main()
{
    float framesXY = params.material.x;
    float cutoff = params.material.y;
    float metallic = params.material.z;
    float roughness = params.material.w;
    float specular = params.extra.x;

    vec2 frame0;
    vec2 frame1;
    vec2 frame2;
    vec3 weights;
    // 图集在 Unreal 左手 Z-up 空间烘焙。高模进引擎后 Y 已取反，选帧前把视线变回烘焙空间。
    vec3 bakeView = vec3(viewObj.x, -viewObj.y, viewObj.z);
    pickFrames(bakeView, framesXY, frame0, frame1, frame2, weights);

    vec4 baseColor = sampleBlended(baseColorMap, frame0, frame1, frame2, weights, cardUv, framesXY);
    if (baseColor.a < cutoff)
        discard;

    vec4 normalSample = sampleBlended(normalMap, frame0, frame1, frame2, weights, cardUv, framesXY);
    vec3 normalObj = normalize(normalSample.xyz * 2.0 - 1.0);
    vec3 n = normalize(mat3(pc.modelView) * rotate(instanceRotation, normalObj));
    if (!gl_FrontFacing)
        n = -n;

    vec3 v = normalize(viewDir);
    vec3 color = vec3(0.0);
    vec4 lightNums = lightData.values[0];
    int numAmbientLights = int(lightNums[0]);
    int numDirectionalLights = int(lightNums[1]);
    int numPointLights = int(lightNums[2]);
    int numSpotLights = int(lightNums[3]);
    int lightDataIndex = 1;

    for (int i = 0; i < numAmbientLights; ++i)
    {
        vec4 ambient = lightData.values[lightDataIndex++];
        color += baseColor.rgb * ambient.rgb * ambient.a;
    }

    for (int i = 0; i < numDirectionalLights; ++i)
    {
        vec4 lightColor = lightData.values[lightDataIndex++];
        vec3 direction = -lightData.values[lightDataIndex++].xyz;
        int shadowMapCount = int(lightData.values[lightDataIndex].r);
        lightDataIndex += shadowMapCount > 0 ? 1 + 8 * shadowMapCount : 1;
        color += lightColor.rgb * lightColor.a * shadePbr(baseColor.rgb, n, v, direction, roughness, metallic, specular);
    }

    for (int i = 0; i < numPointLights; ++i)
    {
        vec4 lightColor = lightData.values[lightDataIndex++];
        vec3 position = lightData.values[lightDataIndex++].xyz;
        vec3 delta = position - eyePos;
        float distance2 = max(dot(delta, delta), 1.0e-6);
        vec3 l = delta / sqrt(distance2);
        color += lightColor.rgb * (lightColor.a / distance2) * shadePbr(baseColor.rgb, n, v, l, roughness, metallic, specular);
    }

    for (int i = 0; i < numSpotLights; ++i)
    {
        lightDataIndex += 3;
        int shadowMapCount = int(lightData.values[lightDataIndex].r);
        lightDataIndex += shadowMapCount > 0 ? 1 + 8 * shadowMapCount : 1;
    }

    outColor = vec4(color, 1.0);
}
