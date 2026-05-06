$input  v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_texSrc, 0);

uniform vec4 u_bloom;  // x = threshold, y = bypassThreshold (0/1), zw 备用

// Bloom bright extract（也是 post 高斯模糊模式的入口）。
// y == 1 时 bypass 阈值，整个 source 直接 pass-through，pong 最终就是"整场景的高斯模糊版"，
// 给 composite 端做全屏软焦/Gaussian blur post 效果。
// y == 0 走标准选择性 bloom：阈值以下=0、以上按 (lum-thr)/lum 缩放保色相。
void main()
{
    vec3 c = texture2D(s_texSrc, v_texcoord0).rgb;
    if (u_bloom.y > 0.5)
    {
        gl_FragColor = vec4(c, 1.0);
        return;
    }
    float lum   = dot(c, vec3(0.299, 0.587, 0.114));
    float thr   = u_bloom.x;
    float scale = max(lum - thr, 0.0) / max(lum, 1e-4);
    gl_FragColor = vec4(c * scale, 1.0);
}
