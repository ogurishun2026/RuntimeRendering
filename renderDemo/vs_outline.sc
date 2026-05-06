$input  a_position, a_normal
$output v_color0

#include <bgfx_shader.sh>

uniform vec4 u_outline;  // x = thickness (world units); yzw 暂留备用

// Inverted-hull outline 的 vs：先把顶点变到 world space，沿 world-space normal
// 外扩 thickness 单位。fs 端配合 BGFX_STATE_CULL_CCW 剔除正面留背面，背面外
// 壳就成了角色轮廓的"描边壳"。
void main()
{
    vec4 worldPos = mul(u_model[0], vec4(a_position, 1.0));
    vec3 worldN   = normalize(mul(u_model[0], vec4(a_normal, 0.0)).xyz);
    worldPos.xyz += worldN * u_outline.x;
    gl_Position   = mul(u_viewProj, worldPos);
    v_color0      = vec4(0.0);  // shaderc 需要 vs/fs varying 配对，挂一个占位
}
