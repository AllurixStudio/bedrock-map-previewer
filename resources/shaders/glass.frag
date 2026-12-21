#version 330 core
uniform sampler2D source;
uniform bool welcome;
uniform vec4 pane;
uniform vec2 size;
uniform float px;
uniform bool dark;
out vec4 result;
void main() {
    if (welcome) {
        vec2 p = gl_FragCoord.xy / size;
        vec3 c = mix(vec3(.88, .92, .98), vec3(.96, .97, 1.), p.y);
        c = mix(c, vec3(.49, .70, .97), .8 * exp(-5. * dot(p - vec2(.22, .7), p - vec2(.22, .7))));
        c = mix(c, vec3(.60, .89, .88), .85 * exp(-7. * dot(p - vec2(.89, .23), p - vec2(.89, .23))));
        c = mix(c, vec3(.83, .77, .98), .66 * exp(-8. * dot(p - vec2(.44, .02), p - vec2(.44, .02))));
        result = vec4(dark ? c * c * vec3(.16, .24, .30) : c, 1.);
        return;
    }
    vec2 p = vec2(gl_FragCoord.x, size.y - gl_FragCoord.y) - pane.xy;
    float r = min(17. * px, min(pane.z, pane.w) * .5);
    vec2 d = abs(p - .5 * pane.zw) - .5 * pane.zw + r;
    float a = length(max(d, 0.)) + min(0., max(d.x, d.y)) - r;
    if (a > 0.)
        discard;
    vec3 c = vec3(0.);
    for (int x = -2; x <= 2; x++)
        for (int y = -2; y <= 2; y++)
            c += textureLod(source, (gl_FragCoord.xy + vec2(x, y) * 6. * px) / size, 3.).rgb;
    c *= .04;
    vec3 glass = mix(c, dark ? vec3(.072, .09, .13) : vec3(.985, .990, 1.), dark ? .64 : .57);
    glass = mix(glass, vec3(1.), smoothstep(-1.2 * px, 0., a) * (dark ? .17 : .75));
    result = vec4(glass, clamp(-a, 0., 1.));
}
