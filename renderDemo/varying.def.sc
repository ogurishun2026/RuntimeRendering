vec4 v_color0    : COLOR0;
vec3 v_normal    : TEXCOORD0;
vec3 v_worldPos  : TEXCOORD1;
vec2 v_texcoord0 : TEXCOORD2;
vec4 v_tangent   : TEXCOORD3;  // xyz = tangent (world-space, 未归一化), w = bitangent handedness sign

vec3 a_position  : POSITION;
vec4 a_color0    : COLOR0;
vec3 a_normal    : NORMAL;
vec4 a_tangent   : TANGENT;
vec2 a_texcoord0 : TEXCOORD0;
