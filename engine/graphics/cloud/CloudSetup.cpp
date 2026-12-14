/*********************************************************************
 * \file   CloudSetup.cpp
 * \brief  雲描画のセットアップクラス実装
 *
 * \author Harukichimaru
 * \date   December 2024
 * \note
 *********************************************************************/
#include "CloudSetup.h"
#include "RootSignatureBuilder.h"
#include "DirectXCore.h"
#include "Logger.h"
#include "engine/render/pipeline/PipelineBuilder.h"
#include <stdexcept>
using namespace Logger;
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
	///=============================================================================
	///						初期化
	void CloudSetup::Initialize(DirectXCore *dxCore) {
		/// ===引数でdxCoreを受取=== ///
		dxCore_ = dxCore;

		/// ===グラフィックスパイプラインの生成=== ///
		CreateGraphicsPipeline();
	}

	///=============================================================================
	///						 共通描画設定
	void CloudSetup::CommonDrawSetup() {
		// COMMENT: コマンドリストを複数回取得するのは非効率的（フレーム毎に1回キャッシュすること）
		auto commandList = dxCore_->GetCommandList();
		// ルートシグネイチャのセット
		commandList->SetGraphicsRootSignature(rootSignature_.Get());
		// COMMENT: パイプラインステート（PSO）キャッシング - 複数フレーム間で再利用可能
		commandList->SetPipelineState(pipelineState_.Get());
		// プリミティブトポロジーをセット（三角形リスト）
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	///=============================================================================
	///						 ルートシグネイチャーの作成
	void CloudSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。Cloud の描画側の番号と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_ALL) // 0: b0 カメラ
			.AddCbv(1, D3D12_SHADER_VISIBILITY_PIXEL) // 1: b1 雲の描画パラメーター
			.AddCbv(2, D3D12_SHADER_VISIBILITY_PIXEL) // 2: b2 弾痕
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL) // 3: t0 ウェザーマップ
			.AddCbv(3, D3D12_SHADER_VISIBILITY_PIXEL) // 4: b3 並行光源
			.AddCbv(4, D3D12_SHADER_VISIBILITY_PIXEL) // 5: b4 点光源
			.AddCbv(5, D3D12_SHADER_VISIBILITY_PIXEL) // 6: b5 スポットライト
			.AddStaticSampler([] {
				// NOTE: 雲・軌跡は移行前の記述どおり MaxAnisotropy = 1 を保つ（ルートシグネチャのバイト一致を確認済み）。
				auto sampler = RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
				sampler.MaxAnisotropy = 1;
				return sampler;
			}())
			.Build(*dxCore_->GetDevice().Get());
		Log("Cloud root signature created.", LogLevel::Success);
	}

	///=============================================================================
	///						 グラフィックスパイプラインの作成
	PipelineRecipe CloudSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Cloud.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Cloud.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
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

	PipelineRecipe CloudSetup::CreatePipelineRecipe() const {
		return CreateDefaultRecipe(rootSignature_.Get());
	}

	void CloudSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Noise/SDF/Descriptor処理は描画データ側に残し、PSO生成の定型処理だけBuilderへ委譲する。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		pipelineState_ = builder.CreateGraphicsPipeline(CreatePipelineRecipe());
		Log("Cloud graphics pipeline created.", LogLevel::Success);
	}
}
