/*********************************************************************
 * \file   TrailEffectSetup.cpp
 * \brief  トレイルエフェクトセットアップクラス実装
 *
 * \author MagEngine
 * \date   March 2026
 * \note
 *********************************************************************/
#include "TrailEffectSetup.h"
#include "RootSignatureBuilder.h"
#include "DirectXCore.h"
#include "Logger.h"
#include "SrvSetup.h"
#include "engine/render/pipeline/PipelineBuilder.h"
#include <stdexcept>

using namespace Logger;

///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	///=============================================================================
	///						初期化
	void TrailEffectSetup::Initialize(DirectXCore *dxCore) {
		//========================================
		// 引数でdxCoreを受取
		dxCore_ = dxCore;

		//========================================
		// グラフィックスパイプラインの生成
		CreateGraphicsPipeline();

		Log("TrailEffectSetup initialized.", LogLevel::Success);
	}

	///=============================================================================
	///						 共通描画設定
	void TrailEffectSetup::CommonDrawSetup() {
		// コマンドリストの取得
		auto commandList = dxCore_->GetCommandList();

		// ルートシグネイチャのセット
		commandList->SetGraphicsRootSignature(rootSignature_.Get());

		// グラフィックスパイプラインステートをセット
		commandList->SetPipelineState(pipelineState_.Get());

		// プリミティブトポロジーをセット（三角形リスト）
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		//========================================
		// テクスチャはColorのグラデーションで表現される
		// ポイントのageに応じてStartColorからEndColorへ補間される
	}

	///=============================================================================
	///						 ルートシグネイチャーの作成
	void TrailEffectSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。TrailEffect の描画側の番号と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_ALL) // 0: b0 軌跡のパラメーター
			.AddCbv(1, D3D12_SHADER_VISIBILITY_VERTEX) // 1: b1 カメラ
			.AddStaticSampler([] {
				// NOTE: 雲・軌跡は移行前の記述どおり MaxAnisotropy = 1 を保つ（ルートシグネチャのバイト一致を確認済み）。
				auto sampler = RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
				sampler.MaxAnisotropy = 1;
				return sampler;
			}())
			.Build(*dxCore_->GetDevice().Get());
		Log("Trail root signature created.", LogLevel::Success);
	}

	///=============================================================================
	///						 グラフィックスパイプラインの作成
	PipelineRecipe TrailEffectSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Trail.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Trail.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
		};
		recipe.blendState.AlphaToCoverageEnable = FALSE;
		recipe.blendState.IndependentBlendEnable = FALSE;
		recipe.blendState.RenderTarget[0].BlendEnable = TRUE;
		recipe.blendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
		recipe.blendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
		recipe.blendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
		recipe.blendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		recipe.rasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		recipe.rasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		recipe.depthStencilState.DepthEnable = true;
		recipe.depthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		recipe.depthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		recipe.renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		recipe.depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		recipe.primitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		return recipe;
	}

	PipelineRecipe TrailEffectSetup::CreatePipelineRecipe() const {
		return CreateDefaultRecipe(rootSignature_.Get());
	}

	void TrailEffectSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Trail頂点生成やBuffer更新は描画データ側に残し、PSO生成の定型処理だけBuilderへ委譲する。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		pipelineState_ = builder.CreateGraphicsPipeline(CreatePipelineRecipe());
		Log("Trail graphics pipeline created.", LogLevel::Success);
	}
}
