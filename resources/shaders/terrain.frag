#version 330 core
uniform sampler2D tex;
uniform bool grid;
in vec2 uv;
uniform bool stablePlanes;
uniform ivec3 rayBase, rayDx, rayDy;
uniform ivec3 momentBase, momentDx, momentDy;
uniform vec3 eyeFraction;
flat in ivec4 facePlane;
flat in vec2 textureStart;
flat in vec4 rect;
flat in vec4 tint;
flat in vec2 material;
flat in float shade;
in vec3 tile;
flat in float level;
out vec4 result;
// Intersect a pixel ray with a repeating axis-aligned face. Direction and
// eye x direction are affine in pixel coordinates. Keep the quotient's
// remainder in integers: clipping and shader optimization cannot flip texels.
void planeMapping(inout vec2 sampleUV, inout vec2 footprint) {
    int a = facePlane.x - 1, u = (a + 1) % 3, v = (a + 2) % 3;
    int plane = facePlane.y;
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec3 ray = rayBase + pixel.x * rayDx + pixel.y * rayDy;
    ivec3 moment = momentBase + pixel.x * momentDx + pixel.y * momentDy;
    // Scale both terms equally so the integer plane product stays in range.
    int divisor = 1 + abs(plane) / 4;
    ivec3 d = ray / divisor, m = moment / divisor;
    if (d[a] == 0)
        return;
    ivec2 hit = plane * ivec2(d[u], d[v]) + ivec2(-m[v], m[u]);
    int denominator = abs(d[a]);
    // GLSL 3.30 leaves the sign of a negative remainder unspecified.
    ivec2 remainder = abs(hit) % denominator;
    if ((hit.x < 0) != (d[a] < 0) && remainder.x != 0)
        remainder.x = denominator - remainder.x;
    if ((hit.y < 0) != (d[a] < 0) && remainder.y != 0)
        remainder.y = denominator - remainder.y;
    vec2 du = vec2(facePlane.z % 3, facePlane.z / 3) - 1.;
    vec2 dv = vec2(facePlane.w % 3, facePlane.w / 3) - 1.;
    vec2 local = vec2(remainder) / float(denominator);
    sampleUV = textureStart + du * local.x + dv * local.y;
    vec2 slope = vec2(ray[u], ray[v]) / float(ray[a]);
    vec2 dx = vec2(rayDx[u], rayDx[v]) - slope * float(rayDx[a]);
    vec2 dy = vec2(rayDy[u], rayDy[v]) - slope * float(rayDy[a]);
    vec2 extent = (abs(dx) + abs(dy)) * abs((float(plane) - eyeFraction[a]) / float(ray[a]));
    footprint = abs(du) * extent.x + abs(dv) * extent.y;
}

void main() {
    // Derivatives require neighbouring fragments, including those discarded below.
    vec2 sampleUV = uv;
    vec2 footprint = fwidth(uv);
    if (stablePlanes && facePlane.x != 0)
        planeMapping(sampleUV, footprint);
    vec2 gradient = footprint * rect.zw;
    bool onGrid = false;
    if (grid) {
        // Measure perpendicular pixel distance. The sum of absolute derivatives
        // makes diagonal lines wider and sensitive to interpolation rounding.
        vec2 dx = dFdx(tile.xz), dy = dFdy(tile.xz);
        vec2 spanSquared = max(dx * dx + dy * dy, vec2(1e-8));
        vec2 offset = tile.xz - 16. * round(tile.xz / 16.);
        const float halfWidth = .85;
        onGrid = any(lessThan(offset * offset, spanSquared * (halfWidth * halfWidth)));
    }
    if (tile.y > level)
        discard;
    float lod = clamp(log2(max(max(gradient.x, gradient.y), 1.)) - .35, 0.,
                      min(4., floor(log2(min(rect.z, rect.w)))));
    vec2 texel = exp2(ceil(lod)) * vec2(.5);
    vec2 address = rect.xy + clamp(fract(sampleUV) * rect.zw, texel, rect.zw - texel);
    vec4 src;
    if (stablePlanes) {
        // Match NEAREST_MIPMAP_LINEAR without rounding normalized atlas coordinates.
        int fine = int(floor(lod)), coarse = int(ceil(lod));
        ivec2 pixel = ivec2(address);
        vec4 a = texelFetch(tex, pixel >> fine, fine);
        vec4 b = texelFetch(tex, pixel >> coarse, coarse);
        src = mix(a, b, fract(lod));
    } else {
        src = textureLod(tex, address / 4096., lod);
    }
    float alpha = src.a * tint.a;
    if (material.x == 1. && alpha < .5)
        discard;
    if (material.x == 2. && alpha < .002)
        discard;
    vec3 c = src.rgb * (material.y > 0. ? mix(vec3(1.), tint.rgb, src.a) : tint.rgb) * shade;
    if (onGrid)
        c = mix(c, vec3(.86, .94, 1.), .6);
    c = clamp(pow(c, vec3(.88)) * 1.085, 0., 1.);
    result = vec4(c, material.x == 2. ? alpha : 1.);
}
