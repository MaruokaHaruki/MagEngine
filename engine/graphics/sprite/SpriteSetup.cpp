/*********************************************************************
 * \file   SpriteSetup.cpp
 * \brief  スプライト管理クラス実装 - スプライト描画システムの共通設定
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note   スプライト描画に必要なグラフィックスパイプラインを構築
 *********************************************************************/
#include "SpriteSetup.h"
#include "RootSignatureBuilder.h"
#include "Logger.h"
#include "engine/render/pipeline/PipelineBuilder.h"

using namespace Logger;

///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	///=============================================================================
	///                        初期化
	///=============================================================================

	///--------------------------------------------------------------
	///                         初期化
	void SpriteSetup::Initialize(DirectXCore *dxCore, TextureManager &textureManager) {
		// DirectXCoreを記録
		dxCore_ = dxCore;
		// テクスチャ管理はFrameworkが所有するため、描画側では非所有参照として扱う
		textureManager_ = &textureManager;

		// Sprite.PS.hlslのb1契約を満たすため、ライト無効Spriteでも有効なCBVを用意する
		CreateDirectionalLightBuffer();

		// グラフィックスパイプラインの生成
		CreateGraphicsPipeline();
	}

	///=============================================================================
	///                        描画設定
	///=============================================================================

	///--------------------------------------------------------------
	///                         共通描画設定
	void SpriteSetup::CommonDrawSetup(SpriteRenderMode renderMode) {
		// コマンドリストを取得（変数にキャッシュして効率化）
		auto commandList = dxCore_->GetCommandList();

		// ルートシグネチャを設定
		commandList->SetGraphicsRootSignature(rootSignature_.Get());

		// UIは深度を書かず、Worldは既存のDepthWrite契約を維持する
		commandList->SetPipelineState(renderMode == SpriteRenderMode::Ui ? uiPipelineState_.Get() : worldPipelineState_.Get());

		// プリミティブトポロジーを設定（三角形リスト）
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	///=============================================================================
	///                        内部処理
	///=============================================================================

	///--------------------------------------------------------------
	///                    ルートシグネチャの作成
	void SpriteSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。SpriteRootParameterBinding の値と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_PIXEL) // kMaterial: b0 マテリアル
			.AddCbv(0, D3D12_SHADER_VISIBILITY_VERTEX) // kTransformation: b0 変換行列
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL) // kTexture: t0 テクスチャ
			.AddCbv(1, D3D12_SHADER_VISIBILITY_PIXEL) // kDirectionalLight: b1 並行光源
			.AddStaticSampler(RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_WRAP))
			.Build(*dxCore_->GetDevice().Get());
		Log("Sprite root signature created successfully", LogLevel::Success);
	}

	PipelineRecipe SpriteSetup::CreateWorldPipelineRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Sprite.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Sprite.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
		};
		recipe.blendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		recipe.blendState.RenderTarget[0].BlendEnable = TRUE;
		recipe.blendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
		recipe.blendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
		recipe.blendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
		recipe.blendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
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

	PipelineRecipe SpriteSetup::CreateUiPipelineRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe = CreateWorldPipelineRecipe(rootSignature);
		// NOTE: UI Spriteは画面合成用のため、後続Overlay/Particleを深度で隠さない。
		recipe.depthStencilState.DepthEnable = false;
		recipe.depthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		return recipe;
	}

	PipelineRecipe SpriteSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		return CreateWorldPipelineRecipe(rootSignature);
	}

	PipelineRecipe SpriteSetup::CreateWorldRecipe() const {
		return CreateWorldPipelineRecipe(rootSignature_.Get());
	}

	PipelineRecipe SpriteSetup::CreateUiRecipe() const {
		return CreateUiPipelineRecipe(rootSignature_.Get());
	}

	///--------------------------------------------------------------
	///                    グラフィックスパイプラインの作成
	void SpriteSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Sprite固有設定はRecipeに残し、PSO生成の定型処理だけBuilderへ委譲する。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		worldPipelineState_ = builder.CreateGraphicsPipeline(CreateWorldRecipe());
		uiPipelineState_ = builder.CreateGraphicsPipeline(CreateUiRecipe());
		Log("Sprite graphics pipeline state created successfully", LogLevel::Success);
	}

	void SpriteSetup::CreateDirectionalLightBuffer() {
		const size_t bufferSize = (sizeof(MagMath::DirectionalLight) + 255) & ~255;
		directionalLightBuffer_ = dxCore_->CreateBufferResource(bufferSize);
		directionalLightBuffer_->Map(0, nullptr, reinterpret_cast<void **>(&directionalLightData_));

		MagMath::DirectionalLight defaultLight{};
		defaultLight.color = {1.0f, 1.0f, 1.0f, 1.0f};
		defaultLight.direction = {0.0f, 0.0f, 1.0f};
		defaultLight.intensity = 1.0f;
		SetDirectionalLight(defaultLight);
	}

	void SpriteSetup::SetDirectionalLight(const MagMath::DirectionalLight &directionalLight) {
		if (directionalLightData_) {
			*directionalLightData_ = directionalLight;
		}
	}
}
