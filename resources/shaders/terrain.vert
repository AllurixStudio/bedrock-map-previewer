#version 330 core
// Shared edges must rasterize identically across draw calls.
invariant gl_Position;
layout(location = 0) in uvec4 item;
uniform bool accelerated;
uniform samplerBuffer job;
uniform samplerBuffer models;
uniform mat4 view;
uniform vec3 origin;
uniform int cut;
uniform bool wet;
out vec2 uv;
uniform vec4 pixelToClip;
flat out vec3 planeU;
flat out vec3 planeV;
flat out vec3 planeW;
flat out vec4 rect;
flat out vec4 tint;
flat out vec2 material;
flat out float shade;
out vec3 tile;
flat out float level;
void main() {
    vec3 cell = vec3(uvec3(item.x, item.x >> 8u, item.x >> 16u) & 255u);
    // The first six vertices draw the full face. Later groups of six
    // reconstruct individual blocks from the same packed rectangle.
    int part = gl_VertexID / 6 - 1;
    int i = int(item.y) * 24 + (gl_VertexID % 6) * 4;
    vec4 pos = texelFetch(models, i), t = texelFetch(models, i + 1);
    tint = texelFetch(models, i + 2);
    rect = texelFetch(models, i + 3);
    int side = int(pos.w);
    uv = t.xy;
    material = t.zw;
    ivec2 code = ivec2(rect.zw) / 8192;
    rect.zw -= vec2(code) * 8192.;
    vec3 location = accelerated ? texelFetch(job, int(item.w) * 2).xyz : origin;
    planeU = planeV = planeW = vec3(0.);
    if (item.x >= 16777216u) {
        int a = side / 2, u = (a + 1) % 3, v = (a + 2) % 3;
        vec2 corner = vec2(pos[u], pos[v]);
        ivec2 repeats = ivec2((item.x >> 24u) & 15u, item.x >> 28u);
        vec2 expansion = corner * vec2(repeats);
        if (part >= 0) {
            int width = repeats.x + 1;
            if (part >= width * (repeats.y + 1)) {
                gl_Position = vec4(2., 2., 2., 1.);
                return;
            }
            expansion = vec2(part % width, part / width);
        }
        ivec2 du = ivec2(code.x % 3, code.x / 3) - 1, dv = ivec2(code.y % 3, code.y / 3) - 1;
        // On classic GL a large merged quad can interpolate to either side of a
        // texel boundary on successive frames. Project its two block axes once.
        // All corners of both triangles must produce the same three planes.
        if (pixelToClip.z > 0. && item.z == 0u) {
            vec3 base = location + cell;
            base[a] += pos[a];
            vec3 p = (view * vec4(base, 1.)).xyw;
            vec3 s = view[u].xyw, r = view[v].xyw;
            vec3 alongU = cross(r, p), alongV = cross(p, s);
            vec2 start = t.xy - vec2(du) * corner.x - vec2(dv) * corner.y;
            planeW = cross(s, r);
            planeU = start.x * planeW + float(du.x) * alongU + float(dv.x) * alongV;
            planeV = start.y * planeW + float(du.y) * alongU + float(dv.y) * alongV;
        }
        pos[u] += expansion.x;
        pos[v] += expansion.y;
        uv += vec2(du) * expansion.x + vec2(dv) * expansion.y;
    }
    if (item.z != 0u && pos.y > 0.) {
        int shift = (int(pos.x > 0.5) + 2 * int(pos.z > 0.5)) * 8;
        float h = float((item.z >> shift) & 255u) / 255.;
        if (side != 2 && side != 3)
            uv.y += pos.y - h;
        pos.y = h;
    }
    shade = side == 3   ? 1.0
            : side == 2 ? .53
            : side == 0 ? .83
            : side == 1 ? .72
            : side == 4 ? .68
            : side == 5 ? .9
                        : .95;
    vec3 v = pos.xyz + cell;
    // Subtract the same chunk origin at all vertices, before interpolation.
    // Keep the far edge at 16, not zero, even on a merged face.
    tile = vec3(pos.x + mod(cell.x, 16.), v.y, pos.z + mod(cell.z, 16.));
    level = float(cut) + 1.0001;
    gl_Position = (cell.y > float(cut) || (!wet && item.z != 0u)) ? vec4(2., 2., 2., 1.)
                                                                  : view * vec4(location + v, 1.);
}
