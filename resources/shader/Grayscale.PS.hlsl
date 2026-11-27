#include "PostEffect.hlsli"

// gParams[0].x: 強さ（0 = 元の色、1 = 完全なグレースケール）
PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    float4 texColor = gTexture.Sample(gSampler, input.texcoord);

    // NTSC 加重平均による輝度
    float gray = dot(texColor.rgb, float3(0.299, 0.587, 0.114));
    output.color = float4(lerp(texColor.rgb, gray.xxx, gParams[0].x), texColor.a);

    return output;
}
