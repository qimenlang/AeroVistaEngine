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

layout(location = 0) out vec3 eyePos;
layout(location = 1) out vec3 viewDir;
layout(location = 2) out vec2 cardUv;
layout(location = 3) out vec3 viewObj;

out gl_PerVertex
{
    vec4 gl_Position;
};

void main()
{
    vec3 pivot = params.pivotAndSize.xyz;
    float cardSize = params.pivotAndSize.w;
    vec3 cameraObj = inverse(pc.modelView)[3].xyz;
    vec3 toCamera = cameraObj - pivot;
    float dist = length(toCamera);
    vec3 viewObjDir = dist > 1.0e-6 ? toCamera / dist : vec3(1.0, 0.0, 0.0);

    // 滚转锁在物体空间 +Z；视线贴近天向时改用 -Y，避免叉积退化。
    vec3 upRef = abs(dot(viewObjDir, vec3(0.0, 0.0, 1.0))) > 0.999 ? vec3(0.0, -1.0, 0.0) : vec3(0.0, 0.0, 1.0);
    vec3 right = normalize(cross(upRef, viewObjDir));
    vec3 up = cross(viewObjDir, right);

    vec3 objectPos = pivot + right * inPosition.x + up * inPosition.y;
    vec4 eye = pc.modelView * vec4(objectPos, 1.0);
    gl_Position = pc.projection * eye;
    eyePos = eye.xyz;
    viewDir = -eye.xyz;
    cardUv = vec2(inPosition.x / cardSize + 0.5, 0.5 - inPosition.y / cardSize);
    viewObj = viewObjDir;
}
