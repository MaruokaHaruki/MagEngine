/*********************************************************************
 * \file   SkyboxSetup.cpp
 * \brief  スカイボックス共通設定クラス
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note
 *********************************************************************/
#include "SkyboxSetup.h"
#include "RootSignatureBuilder.h"
#include "Logger.h"
#include "engine/render/pipeline/PipelineBuilder.h"
using namespace Logger;
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	///=============================================================================
	///						初期化
	void SkyboxSetup::Initialize(DirectXCore *dxCore, TextureManager &textureManager) {
		/// ===引数でdxManagerを受取=== ///
		dxCore_ = dxCore;
		// テクスチャ管理器はFramework側の所有物として扱う
		textureManager_ = &textureManager;

		/// ===グラフィックスパイプラインの生成=== ///
		CreateGraphicsPipeline();
	}

	///=============================================================================
	///						 共通描画設定
	void SkyboxSetup::CommonDrawSetup() {
		// コマンドリストの取得
		auto commandList = dxCore_->GetCommandList();
		// ルートシグネイチャのセット
		commandList->SetGraphicsRootSignature(rootSignature_.Get());
		// グラフィックスパイプラインステートをセット
		commandList->SetPipelineState(graphicsPipelineState_.Get());
		// プリミティブトポロジーをセットする
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	///=============================================================================
	///						 ルートシグネチャーの作成
	void SkyboxSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。Skybox の描画側の番号と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_VERTEX) // 0: b0 変換行列
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL) // 1: t0 キューブマップ
			.AddCbv(1, D3D12_SHADER_VISIBILITY_PIXEL) // 2: b1 並行光源
			.AddCbv(2, D3D12_SHADER_VISIBILITY_PIXEL) // 3: b2 点光源
			.AddCbv(3, D3D12_SHADER_VISIBILITY_PIXEL) // 4: b3 スポットライト
			.AddStaticSampler(RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_WRAP))
			.Build(*dxCore_->GetDevice().Get());
		Log("Skybox Root signature created successfully :)", LogLevel::Success);
	}

	///=============================================================================
	///						 グラフィックスパイプラインの作成
	PipelineRecipe SkyboxSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Skybox.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Skybox.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
		};
		recipe.blendState.AlphaToCoverageEnable = FALSE;
		recipe.blendState.IndependentBlendEnable = FALSE;
		recipe.blendState.RenderTarget[0].BlendEnable = FALSE;
		recipe.blendState.RenderTarget[0].LogicOpEnable = FALSE;
		recipe.blendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		recipe.rasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		recipe.rasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		recipe.depthStencilState.DepthEnable = true;
		recipe.depthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		recipe.depthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		recipe.renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		recipe.depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		recipe.primitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		return recipe;
	}

	PipelineRecipe SkyboxSetup::CreatePipelineRecipe() const {
		return CreateDefaultRecipe(rootSignature_.Get());
	}

	void SkyboxSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Cubemap用Descriptor設定は変更せず、PSO生成の定型処理だけBuilderへ委譲する。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		graphicsPipelineState_ = builder.CreateGraphicsPipeline(CreatePipelineRecipe());
		Log("Skybox Graphics pipeline state created successfully :)", LogLevel::Success);
	}
}
