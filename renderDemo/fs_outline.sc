$input  v_color0

#include <bgfx_shader.sh>

uniform vec4 u_outlineColor;  // rgb = color, a = opacity（先固定 1.0，预留 alpha 通道）

// fs 不需要顶点输入，但 shaderc 不喜欢空 $input；挂一个 v_color0 占位（不读）。
void main()
{
    gl_FragColor = vec4(u_outlineColor.rgb, 1.0);
}
