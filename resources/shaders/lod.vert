#version 330 core

layout(location = 0) in vec4 proxyMin;
layout(location = 1) in vec4 proxyMax;
layout(location = 2) in vec4 proxyColor;

uniform mat4 view;

out vec4 color;

void main() {
    const int corners[36] = int[](
        0, 1, 2, 0, 2, 3,
        4, 6, 5, 4, 7, 6,
        0, 4, 5, 0, 5, 1,
        2, 6, 7, 2, 7, 3,
        0, 3, 7, 0, 7, 4,
        1, 5, 6, 1, 6, 2
    );
    int index = corners[gl_VertexID];
    vec3 low = proxyMin.xyz;
    vec3 high = proxyMax.xyz;
    vec3 position = vec3(
        (index & 1) != 0 ? high.x : low.x,
        (index & 2) != 0 ? high.y : low.y,
        (index & 4) != 0 ? high.z : low.z
    );
    gl_Position = view * vec4(position, 1.0);
    color = proxyColor;
}
