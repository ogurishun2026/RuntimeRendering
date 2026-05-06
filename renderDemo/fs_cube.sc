$input v_color0, v_normal, v_worldPos, v_tangent, v_texcoord0

#include <bgfx_shader.sh>

#define NUM_LIGHTS 3

uniform vec4 u_lightPos[NUM_LIGHTS];
uniform vec4 u_lightColor[NUM_LIGHTS];
uniform vec4 u_viewPos;
uniform vec4 u_sunDir;     // xyz = direction toward the sun; w unused
uniform vec4 u_sunColor;   // rgb = color, a = intensity
uniform vec4 u_material;   // x = ambient, y = specCoef→F0, z = shininessLog2→roughness, w = shadingModel
uniform vec4 u_cel;        // x = enabled (0/1), y = diffThr, z = diffSoft, w = diffNormalSmooth
uniform vec4 u_celSpec;    // x = applyToSpec (0/1), y = specThr, z = specSoft, w = unused
uniform vec4 u_skin;       // x = wrap, y = sssIntensity, zw 备用（仅 u_material.w >= 1.5 时生效）

SAMPLER2D(s_texColor,  0);
SAMPLER2D(s_texNormal, 1);
SAMPLER2D(s_texSpec,   2);

// ---- PBR BRDF helpers (M2) -------------------------------------------------
// GGX 微表面分布：α² 已平方过；分母带 ε 防 NaN。
float ggxD(float NdotH, float a2)
{
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (3.14159265 * denom * denom + 1e-5);
}
// Schlick Fresnel：F0 = 表面"垂直入射"反射率，cos→0 时升到 1。
vec3 schlickF(float VdotH, vec3 F0)
{
    float f = pow(max(1.0 - VdotH, 0.0), 5.0);
    return F0 + (vec3_splat(1.0) - F0) * f;
}
// Smith-Schlick 几何项：直接光照 k = (α+1)²/8。
float smithG(float NdotV, float NdotL, float k)
{
    float Gv = NdotV / (NdotV * (1.0 - k) + k);
    float Gl = NdotL / (NdotL * (1.0 - k) + k);
    return Gv * Gl;
}

void main()
{
    // ---- TBN：法线贴图解码到 world space -----------------------------------
    vec3 Ngeom  = normalize(v_normal);
    vec3 Tw     = normalize(v_tangent.xyz - Ngeom * dot(Ngeom, v_tangent.xyz));
    vec3 Bw     = cross(Ngeom, Tw) * v_tangent.w;
    vec3 nMap   = texture2D(s_texNormal, v_texcoord0).xyz * 2.0 - 1.0;
    vec3 N      = normalize(Tw * nMap.x + Bw * nMap.y + Ngeom * nMap.z);
    vec3 N_diff = normalize(mix(N, Ngeom, u_cel.w));
    vec3 V      = normalize(u_viewPos.xyz - v_worldPos);
    float NdotV = max(dot(N, V), 0.0);

    // ---- PBR 派生量 -------------------------------------------------------
    float shininess = exp2(u_material.z);
    float roughness = sqrt(2.0 / (shininess + 2.0));   // Blinn-Phong shin → GGX α 转换
    float alpha     = roughness;
    float a2        = alpha * alpha;
    float k         = (alpha + 1.0) * (alpha + 1.0) * 0.125;

    // F0 = specCoef * spec map（spec map 给 per-pixel reflectance mask）。
    vec3 F0 = vec3_splat(u_material.y) * texture2D(s_texSpec, v_texcoord0).rgb;

    // ---- shadingModel 分流 ------------------------------------------------
    float isHair = step(0.5, u_material.w) - step(1.5, u_material.w);
    float isSkin = step(1.5, u_material.w);

    // ---- Cel 参数（共用） -------------------------------------------------
    float celOn     = u_cel.x;
    float diffThr   = u_cel.y;
    float diffSoft  = u_cel.z;
    float specCelOn = celOn * u_celSpec.x;
    float specThr   = u_celSpec.y;
    float specSoft  = u_celSpec.z;

    float skinWrap = u_skin.x;
    float skinSss  = u_skin.y;

    vec3 totalDiffuse  = vec3_splat(0.0);
    vec3 totalSpecular = vec3_splat(0.0);
    vec3 totalSss      = vec3_splat(0.0);

    // ---------------- Point lights -----------------------------------------
    for (int i = 0; i < NUM_LIGHTS; ++i)
    {
        vec3  lightVec = u_lightPos[i].xyz - v_worldPos;
        float dist     = length(lightVec);
        vec3  L        = lightVec / max(dist, 0.0001);

        float range = u_lightPos[i].w;
        float att   = max(0.0, 1.0 - dist / range);
        att = att * att;

        // === Diffuse 部分：保持现有 stylized 模型（half-Lambert² / wrap²）======
        float NL_diff     = dot(N_diff, L);
        float halfLambert = NL_diff * 0.5 + 0.5;
        float wrappedNL   = max((NL_diff + skinWrap) / (1.0 + skinWrap), 0.0);
        float diffSkin    = wrappedNL * wrappedNL;
        float diffStd     = halfLambert * halfLambert;
        float diffSmooth  = mix(diffStd, diffSkin, isSkin);
        float diffCel     = smoothstep(diffThr - diffSoft, diffThr + diffSoft, halfLambert);
        float diffuse     = mix(diffSmooth, diffCel, celOn);

        // === Spec 部分：PBR Cook-Torrance for std/skin，Kajiya-Kay 形 for hair =
        float NdotL = max(dot(N, L), 0.0);
        vec3  H     = normalize(L + V);
        float NdotH = max(dot(N, H), 0.0);
        float VdotH = max(dot(V, H), 0.0);

        float D    = ggxD(NdotH, a2);
        // Hair：D 项替成 Kajiya-Kay 沿 tangent 方向的拉条形状
        float TdotH    = dot(Tw, H);
        float sinTH    = sqrt(max(1.0 - TdotH * TdotH, 0.0));
        float D_hair   = pow(sinTH, shininess);
        D = mix(D, D_hair, isHair);

        vec3  F = schlickF(VdotH, F0);
        float G = smithG(NdotV, NdotL, k);

        vec3 specBRDF = (D * G / (4.0 * NdotV * NdotL + 1e-4)) * F;

        // Cel-spec：max-channel 幅度做 gate，gate 命中输出纯 F 色调
        float specMag    = max(max(specBRDF.r, specBRDF.g), specBRDF.b);
        float specCelGate = smoothstep(specThr - specSoft, specThr + specSoft, clamp(specMag, 0.0, 1.0));
        vec3  spec       = mix(specBRDF, vec3_splat(specCelGate) * F, specCelOn);

        // === SSS warm bleed（仅 isSkin） ====================================
        float termGlow = exp(-pow(NL_diff / 0.3, 2.0));
        vec3  sssWarm  = vec3(1.0, 0.4, 0.3) * termGlow * skinSss * isSkin;

        // === 能量守恒：(1-F) 当 kd 调制 diffuse =============================
        vec3 kd = vec3_splat(1.0) - F;

        float weight = att * u_lightColor[i].a;
        totalDiffuse  += u_lightColor[i].rgb * diffuse * weight * kd;
        totalSpecular += u_lightColor[i].rgb * NdotL * spec * weight;
        totalSss      += u_lightColor[i].rgb * sssWarm * weight;
    }

    // ---------------- Sun (directional) ------------------------------------
    {
        vec3  L           = normalize(u_sunDir.xyz);

        float NL_diff     = dot(N_diff, L);
        float halfLambert = NL_diff * 0.5 + 0.5;
        float wrappedNL   = max((NL_diff + skinWrap) / (1.0 + skinWrap), 0.0);
        float diffSkin    = wrappedNL * wrappedNL;
        float diffStd     = halfLambert * halfLambert;
        float diffSmooth  = mix(diffStd, diffSkin, isSkin);
        float diffCel     = smoothstep(diffThr - diffSoft, diffThr + diffSoft, halfLambert);
        float diffuse     = mix(diffSmooth, diffCel, celOn);

        float NdotL = max(dot(N, L), 0.0);
        vec3  H     = normalize(L + V);
        float NdotH = max(dot(N, H), 0.0);
        float VdotH = max(dot(V, H), 0.0);

        float D     = ggxD(NdotH, a2);
        float TdotH = dot(Tw, H);
        float sinTH = sqrt(max(1.0 - TdotH * TdotH, 0.0));
        float D_hair = pow(sinTH, shininess);
        D = mix(D, D_hair, isHair);

        vec3  F = schlickF(VdotH, F0);
        float G = smithG(NdotV, NdotL, k);

        vec3 specBRDF = (D * G / (4.0 * NdotV * NdotL + 1e-4)) * F;

        float specMag    = max(max(specBRDF.r, specBRDF.g), specBRDF.b);
        float specCelGate = smoothstep(specThr - specSoft, specThr + specSoft, clamp(specMag, 0.0, 1.0));
        vec3  spec       = mix(specBRDF, vec3_splat(specCelGate) * F, specCelOn);

        float termGlow = exp(-pow(NL_diff / 0.3, 2.0));
        vec3  sssWarm  = vec3(1.0, 0.4, 0.3) * termGlow * skinSss * isSkin;

        vec3 kd = vec3_splat(1.0) - F;

        float weight = u_sunColor.a;
        totalDiffuse  += u_sunColor.rgb * diffuse * weight * kd;
        totalSpecular += u_sunColor.rgb * NdotL * spec * weight;
        totalSss      += u_sunColor.rgb * sssWarm * weight;
    }

    // ---- 最终合成 ----------------------------------------------------------
    vec3  albedoSrgb = texture2D(s_texColor, v_texcoord0).rgb;
    vec3  albedo     = pow(albedoSrgb, vec3_splat(2.2));  // sRGB -> linear
    float ambient    = u_material.x;
    // F0 / spec map 都已 baked 进 totalSpecular（在 BRDF 里），不再需要末尾乘 specCoef。
    // SSS bleed 跟 diffuse 一起被 albedo 调色（光从皮下钻过来本来就带 skin tint）。
    vec3  finalColor = albedo * (ambient + totalDiffuse + totalSss) + totalSpecular;

    finalColor = pow(finalColor, vec3_splat(1.0 / 2.2));  // linear -> sRGB

    // alpha = 1：character pixel 标记，post pass 拿来当 selection outline mask。
    gl_FragColor = vec4(finalColor, 1.0);
}
