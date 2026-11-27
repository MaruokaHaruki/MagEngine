/*********************************************************************
 * \file   Object3dSetup.cpp
 * \brief
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note
 *********************************************************************/
#include "Object3dSetup.h"
#include "RootSignatureBuilder.h"
#include "Logger.h"
#include "engine/render/pipeline/PipelineBuilder.h"
using namespace Logger;
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
///=============================================================================
///						初期化
	void Object3dSetup::Initialize(DirectXCore *dxCore) {
		/// ===引数でdxManagerを受取=== ///
		dxCore_ = dxCore;

		/// ===グラフィックスパイプラインの生成=== ///
		CreateGraphicsPipeline();
	}

	///=============================================================================
	///						 共通描画設定
	void Object3dSetup::CommonDrawSetup() {
		// コマンドリストの取得
		//  NOTE:Getを複数回呼び出すのは非効率的なので、変数に保持しておく
		auto commandList = dxCore_->GetCommandList();
		// ルートシグネイチャのセット
		commandList->SetGraphicsRootSignature(rootSignature_.Get());
		// グラフィックスパイプラインステートをセット
		commandList->SetPipelineState(graphicsPipelineState_.Get());
		// プリミティブトポロジーをセットする
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	///=============================================================================
	///						 ルートシグネイチャーの作成
	void Object3dSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。Object3d::Draw の SetGraphicsRoot* の番号と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_PIXEL) // 0: b0 マテリアル
			.AddCbv(0, D3D12_SHADER_VISIBILITY_VERTEX) // 1: b0 変換行列
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL) // 2: t0 テクスチャ
			.AddCbv(1, D3D12_SHADER_VISIBILITY_PIXEL) // 3: b1 並行光源
			.AddCbv(2, D3D12_SHADER_VISIBILITY_PIXEL) // 4: b2 カメラ
			.AddCbv(3, D3D12_SHADER_VISIBILITY_PIXEL) // 5: b3 点光源
			.AddCbv(4, D3D12_SHADER_VISIBILITY_PIXEL) // 6: b4 スポットライト
			.AddSrvTable(1, D3D12_SHADER_VISIBILITY_PIXEL) // 7: t1 環境マップ
			.AddStaticSampler(RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_WRAP))
			.Build(*dxCore_->GetDevice().Get());
		Log("Object3d Root signature created successfully :)", LogLevel::Success);
	}

	///=============================================================================
	///						 グラフィックスパイプラインの作成
	PipelineRecipe Object3dSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Object3d.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Object3d.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
		};
		recipe.blendState.AlphaToCoverageEnable = FALSE;
		recipe.blendState.IndependentBlendEnable = FALSE;
		recipe.blendState.RenderTarget[0].BlendEnable = FALSE;
		recipe.blendState.RenderTarget[0].LogicOpEnable = FALSE;
		recipe.blendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		recipe.rasterizerState.CullMode = D3D12_CULL_MODE_BACK;
		recipe.rasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		recipe.depthStencilState.DepthEnable = true;
		recipe.depthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		recipe.depthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		recipe.renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		recipe.depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		recipe.primitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		return recipe;
	}

	PipelineRecipe Object3dSetup::CreatePipelineRecipe() const {
		return CreateDefaultRecipe(rootSignature_.Get());
	}

	void Object3dSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Object3D固有設定はRecipeに残し、PSO生成の定型処理だけBuilderへ委譲する。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		graphicsPipelineState_ = builder.CreateGraphicsPipeline(CreatePipelineRecipe());
		Log("Object3d Graphics pipeline state created successfully :)", LogLevel::Success);
	}
}
