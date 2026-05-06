$input  a_position, a_texcoord0
$output v_texcoord0

#include <bgfx_shader.sh>

// Fullscreen triangle 已经在 NDC：a_position.xy ∈ {(-1,-1),(3,-1),(-1,3)}，
// 直接写 gl_Position，不走任何 transform。z=0 让它落在 depth 中段——view 1
// 端用 DEPTH_TEST=ALWAYS 不参与 depth，所以 z 取啥都不影响。
void main()
{
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
    v_texcoord0 = a_texcoord0;
}
