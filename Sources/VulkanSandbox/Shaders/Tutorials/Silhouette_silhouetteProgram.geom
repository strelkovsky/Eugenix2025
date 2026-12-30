#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
};


layout(triangles_adjacency) in;
layout(line_strip, max_vertices = 6) out;
layout(location=0) in vec3 worldPosition[];

void edge(int a, int b, int opposite) {
    vec3 n = cross(worldPosition[a] - worldPosition[b],
                   worldPosition[opposite] - worldPosition[b]);
    if (dot(n, lightPosition - worldPosition[b]) <= 0.0) {
        gl_Position = gl_in[a].gl_Position; gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
        gl_Position = gl_in[b].gl_Position; gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
        EndPrimitive();
    }
}
void main() {
    vec3 n = cross(worldPosition[2] - worldPosition[0],
                   worldPosition[4] - worldPosition[0]);
    if (dot(n, lightPosition - worldPosition[0]) > 0.00001) {
        edge(0, 2, 1);
        edge(2, 4, 3);
        edge(4, 0, 5);
    }
}
