$input  v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_texPost,  0);
SAMPLER2D(s_texBloom, 1);

uniform vec4 u_outline;       // x = enabled, y = widthPixels, z = alphaThreshold, w = pulseFactor
uniform vec4 u_outlineColor;  // rgb = outline color, a = base opacity
uniform vec4 u_bloomMix;      // x = intensity, y = enabled (0/1), zw 备用

// Composite pass:
// 1) 采主 offscreen color（含 character mask in alpha）
// 2) Outline = mask-based selection halo（character 像素直通；背景像素用 8-tap 邻居 alpha 决定描边）
// 3) Bloom = 加性叠加 blurred bright FBO（B-3..B-5 准备好的）
// 4) 最终输出到 backbuffer
void main()
{
    vec4 c = texture2D(s_texPost, v_texcoord0);
    vec3 baseColor = c.rgb;

    // ===== Outline (mask-based selection style) =====
    if (u_outline.x > 0.5)
    {
        float thr   = u_outline.z;
        float pulse = u_outline.w;

        if (c.a <= thr)
        {
            // 背景像素：环形 8-tap 取邻居 alpha
            vec2  texelSize = vec2(1.0 / u_viewRect.z, 1.0 / u_viewRect.w);
            float w  = u_outline.y;
            float wd = w * 0.7071;

            float sumA = 0.0;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2( w,  0.0) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2(-w,  0.0) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2( 0.0,  w) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2( 0.0, -w) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2( wd,  wd) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2( wd, -wd) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2(-wd,  wd) * texelSize).a;
            sumA += texture2D(s_texPost, v_texcoord0 + vec2(-wd, -wd) * texelSize).a;

            float outlineFactor = sumA * 0.125;
            outlineFactor = smoothstep(thr * 0.25, thr, outlineFactor);
            float strength = outlineFactor * u_outlineColor.a * pulse;
            baseColor = mix(baseColor, u_outlineColor.rgb, strength);
        }
        // character 像素 (c.a > thr)：直通 baseColor
    }

    // ===== Bloom additive =====
    // bilinear sampling 自动从半分辨率上采到全分辨率
    if (u_bloomMix.y > 0.5)
    {
        vec3 bloom = texture2D(s_texBloom, v_texcoord0).rgb * u_bloomMix.x;
        baseColor += bloom;
    }

    gl_FragColor = vec4(baseColor, 1.0);
}
