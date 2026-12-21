#version 330 core
uniform sampler2D tex;
uniform bool grid;
in vec2 uv;
uniform vec4 pixelToClip;
flat in vec3 planeU;
flat in vec3 planeV;
flat in vec3 planeW;
flat in vec4 rect;
flat in vec4 tint;
flat in vec2 material;
flat in float shade;
in vec3 tile;
flat in float level;
out vec4 result;
void main() {
    // Derivatives require neighbouring fragments, including those discarded below.
    vec2 sampleUV = uv;
    if (pixelToClip.z > 0. && any(notEqual(planeW, vec3(0.)))) {
        vec3 pixel = vec3((gl_FragCoord.xy - pixelToClip.xy) * pixelToClip.zw, 1.);
        float w = dot(planeW, pixel);
        if (w != 0.)
            sampleUV = vec2(dot(planeU, pixel), dot(planeV, pixel)) / w;
    }
    vec2 gradient = fwidth(sampleUV) * rect.zw;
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
    vec2 address = (rect.xy + clamp(fract(sampleUV) * rect.zw, texel, rect.zw - texel)) / 4096.;
    vec4 src = textureLod(tex, address, lod);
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
