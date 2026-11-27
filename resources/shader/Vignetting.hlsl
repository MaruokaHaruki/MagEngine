#include "PostEffect.hlsli"

// gParams[0].x: 強さ（0〜1）
// gParams[1].x: 減衰の急さ（値が大きいほど中心近くから暗くなる）
// gParams[2].rgb: 周辺の色（a は未使用）
PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    float4 texColor = gTexture.Sample(gSampler, input.texcoord);

    // 画面中心からの距離
    float distance = length(input.texcoord - float2(0.5, 0.5));

    float vignette = 1.0 - smoothstep(0.3, 1.4, distance * gParams[1].x);
    vignette = lerp(1.0, vignette, gParams[0].x);

    output.color = float4(lerp(gParams[2].rgb, texColor.rgb, vignette), texColor.a);

    return output;
}
