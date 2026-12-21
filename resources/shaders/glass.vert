#version 330 core
uniform vec4 pane;
uniform vec2 size;
void main() {
    vec2 k = vec2(gl_VertexID % 2, gl_VertexID / 2);
    vec2 v = (pane.xy + k * pane.zw) / size;
    gl_Position = vec4(v.x * 2. - 1., 1. - v.y * 2., 0., 1.);
}
