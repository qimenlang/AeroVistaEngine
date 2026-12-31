#version 450
#extension GL_ARB_separate_shader_objects : enable

layout(push_constant) uniform PushConstants
{
    mat4 projection;
    mat4 modelView;
} pc;

layout(set = 1, binding = 2) uniform ImpostorParams
{
    vec4 pivotAndSize;
    vec4 material;
    vec4 extra;
} params;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inTranslation;
layout(location = 2) in vec4 inRotation;
layout(location = 3) in vec3 inScale;

layout(location = 0) out vec3 eyePos;
layout(location = 1) out vec3 viewDir;
layout(location = 2) out vec2 cardUv;
layout(location = 3) out vec3 viewObj;
layout(location = 4) out vec4 instanceRotation;

out gl_PerVertex
{
    vec4 gl_Position;
};

vec3 rotate(vec4 q, vec3 v)
{
    vec3 qvec = vec3(q[0], q[1], q[2]);
    vec3 uv = cross(qvec, v);
    vec3 uuv = cross(qvec, uv);
    uv *= (2.0 * q[3]);
    uuv *= 2.0;
    return v + uv + uuv;
}

vec3 reciprocalScale(vec3 scale)
{
    return vec3(abs(scale.x) > 1.0e-8 ? 1.0 / scale.x : 1.0, abs(scale.y) > 1.0e-8 ? 1.0 / scale.y : 1.0,
                abs(scale.z) > 1.0e-8 ? 1.0 / scale.z : 1.0);
}

void main()
{
    vec3 pivot = params.pivotAndSize.xyz;
    float cardSize = params.pivotAndSize.w;
    vec3 cameraAnchor = inverse(pc.modelView)[3].xyz;
    // 实例先平移、旋转、缩放。视线变到该株物体空间后再做卡片朝向。
    vec3 cameraLocal = rotate(vec4(-inRotation.xyz, inRotation.w), cameraAnchor - inTranslation) * reciprocalScale(inScale);
    vec3 toCamera = cameraLocal - pivot;
    float dist = length(toCamera);
    vec3 viewObjDir = dist > 1.0e-6 ? toCamera / dist : vec3(1.0, 0.0, 0.0);

    // 滚转锁在物体空间 +Z；视线贴近天向时改用 -Y，避免叉积退化。
    vec3 upRef = abs(dot(viewObjDir, vec3(0.0, 0.0, 1.0))) > 0.999 ? vec3(0.0, -1.0, 0.0) : vec3(0.0, 0.0, 1.0);
    vec3 right = normalize(cross(upRef, viewObjDir));
    vec3 up = cross(viewObjDir, right);

    vec3 objectPos = pivot + right * inPosition.x + up * inPosition.y;
    objectPos = inTranslation + rotate(inRotation, objectPos * inScale);
    vec4 eye = pc.modelView * vec4(objectPos, 1.0);
    gl_Position = pc.projection * eye;
    eyePos = eye.xyz;
    viewDir = -eye.xyz;
    cardUv = vec2(inPosition.x / cardSize + 0.5, 0.5 - inPosition.y / cardSize);
    viewObj = viewObjDir;
    instanceRotation = inRotation;
}
