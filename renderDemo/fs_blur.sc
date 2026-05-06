$input  v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_texSrc, 0);

uniform vec4 u_blurDir;  // xy = direction step in UV (1/texSize), z = radius multiplier, w 备用

// 9-tap separable Gaussian。横向 pass：u_blurDir = (1/w, 0, R, 0)，纵向 (0, 1/h, R, 0)。
// 权重 binomial-ish (sigma ~1.4) 归一化。每 tap 偏移 = u_blurDir.xy * radius * tap_offset，
// 拉大 radius 直接拓宽 blur lobe（代价：太大会出现 banding，因为 9 tap 不够密）。
void main()
{
    vec2 step = u_blurDir.xy * u_blurDir.z;
    vec3 r    = vec3_splat(0.0);
    r += texture2D(s_texSrc, v_texcoord0                ).rgb * 0.227027;
    r += texture2D(s_texSrc, v_texcoord0 + step * 1.0   ).rgb * 0.1945946;
    r += texture2D(s_texSrc, v_texcoord0 - step * 1.0   ).rgb * 0.1945946;
    r += texture2D(s_texSrc, v_texcoord0 + step * 2.0   ).rgb * 0.1216216;
    r += texture2D(s_texSrc, v_texcoord0 - step * 2.0   ).rgb * 0.1216216;
    r += texture2D(s_texSrc, v_texcoord0 + step * 3.0   ).rgb * 0.054054;
    r += texture2D(s_texSrc, v_texcoord0 - step * 3.0   ).rgb * 0.054054;
    r += texture2D(s_texSrc, v_texcoord0 + step * 4.0   ).rgb * 0.016216;
    r += texture2D(s_texSrc, v_texcoord0 - step * 4.0   ).rgb * 0.016216;
    gl_FragColor = vec4(r, 1.0);
}
