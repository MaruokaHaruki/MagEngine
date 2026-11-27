/*********************************************************************
 * \file   ParticleSetup.cpp
 * \brief
 *
 * \author Harukichimaru
 * \date   December 2024
 * \note
 *********************************************************************/
#include "ParticleSetup.h"
#include "RootSignatureBuilder.h"
#include "engine/render/pipeline/PipelineBuilder.h"
 ///=============================================================================
 ///                        namespace MagEngine
namespace MagEngine {
///=============================================================================
///						初期化
	void ParticleSetup::Initialize(DirectXCore *dxCore, SrvSetup *srvSetup, TextureManager &textureManager) {
		//========================================
		// 引数でdxManagerを受取
		dxCore_ = dxCore;
		//========================================
		// SrvSetupの取得
		srvSetup_ = srvSetup;
		// テクスチャ管理器の所有権はFrameworkに固定し、Particle側は参照だけを保持する
		textureManager_ = &textureManager;
		//========================================
		// グラフィックスパイプラインの生成
		CreateGraphicsPipeline();
	}

	///=============================================================================
	///						共通化処理
	void ParticleSetup::CommonDrawSetup() {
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
	///						ルートシグネチャーの作成
	void ParticleSetup::CreateRootSignature() {
		// NOTE: 追加順がルートパラメーター番号。Particle::Draw の SetGraphicsRoot* の番号と一致させる。
		rootSignature_ = RootSignatureBuilder{}
			.AddCbv(0, D3D12_SHADER_VISIBILITY_PIXEL) // 0: b0 マテリアル
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_VERTEX) // 1: t0 インスタンスの StructuredBuffer
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL) // 2: t0 テクスチャ
			.AddStaticSampler(RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_WRAP))
			.Build(*dxCore_->GetDevice().Get());
		Logger::Log("Particle Root signature created successfully :)");
	}

	///=============================================================================
	///						グラフィックスパイプラインの作成
	PipelineRecipe ParticleSetup::CreateDefaultRecipe(ID3D12RootSignature *rootSignature) {
		PipelineRecipe recipe{};
		recipe.vertexShader = {L"resources/shader/Particle.VS.hlsl", L"main", L"vs_6_0"};
		recipe.pixelShader = {L"resources/shader/Particle.PS.hlsl", L"main", L"ps_6_0"};
		recipe.rootSignature = rootSignature;
		recipe.inputLayout = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
			{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
		};
		recipe.blendState.RenderTarget[0].BlendEnable = TRUE;
		recipe.blendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
		recipe.blendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
		recipe.blendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
		recipe.blendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
		recipe.blendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
		recipe.blendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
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

	PipelineRecipe ParticleSetup::CreateRecipe() const {
		return CreateDefaultRecipe(rootSignature_.Get());
	}

	void ParticleSetup::CreateGraphicsPipeline() {
		CreateRootSignature();
		// NOTE: Particle固有の加算BlendとDepth Write無効設定はRecipe側に閉じ込める。
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		graphicsPipelineState_ = builder.CreateGraphicsPipeline(CreateRecipe());
		Logger::Log("Particle Graphics pipeline state created successfully :)", Logger::LogLevel::Success);
	}
}
