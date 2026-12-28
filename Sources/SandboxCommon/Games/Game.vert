#version 460
struct Box { vec4 center, extent, tint; };
layout(std140, binding=0) uniform Scene {
    mat4 vp;
    vec4 eye, flash;
    Box boxes[224];
};
layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 localPos;
layout(location=2) flat out vec3 normal;
layout(location=3) flat out vec4 surface;
layout(location=4) flat out vec4 camera;
layout(location=5) flat out vec4 impact;
layout(location=6) flat out float age;

void main()
{
#ifdef VULKAN
    int v = gl_VertexIndex;
    Box box = boxes[gl_InstanceIndex];
#else
    int v = gl_VertexID;
    Box box = boxes[gl_InstanceID];
#endif
    const vec2 quad[] = vec2[](vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,-1),vec2(1,1),vec2(-1,1));
    int axis = v / 12;
    float signZ = (v / 6) % 2 == 0 ? 1.0 : -1.0;
    vec2 uv = quad[v%6];
    normal = vec3(0);
    normal[axis] = signZ;
    localPos = normal;
    localPos[(axis+1)%3] = uv.x * signZ;
    localPos[(axis+2)%3] = uv.y;
    worldPos = box.center.xyz + localPos * box.extent.xyz;
    surface = vec4(box.tint.rgb,box.center.w);
    camera = eye;
    impact = flash;
    age = box.extent.w;
    gl_Position = vp * vec4(worldPos,1);
#ifdef VULKAN
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
#endif
}
