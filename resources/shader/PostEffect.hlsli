// 画面効果の共通入力。PostEffectManager の共通ルートシグネチャ（t0, b0, s0）と対応する。
#include "FullScreen.hlsli"

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

// 調整項目 1 つ＝float4 1 スロット。並びは PostEffectDescriptor::params の順。
// C++ 側の PostEffectParamBlock（kMaxPostEffectParams = 8）と同じ大きさにする。
cbuffer PostEffectParams : register(b0)
{
    float4 gParams[8];
};

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};
