/*********************************************************************
 * \file   PostEffectManager.cpp
 * \brief  画面効果の登録・適用リストの実行・中間画像の状態遷移を管理する
 *********************************************************************/
#include "PostEffectManager.h"
#include "DirectXCore.h"
#include "Logger.h"
#include "PostEffectParameterSet.h"
#include "TextureManager.h"
#include "engine/render/graph/RenderBarrierRecorder.h"
#include "engine/render/pipeline/PipelineBuilder.h"
#include "engine/render/pipeline/RootSignatureBuilder.h"
#include <cstring>
#include <stdexcept>

namespace MagEngine {
	namespace {
		// 共通ルートシグネチャの並び。RootSignatureBuilder への追加順と一致させる。
		constexpr PostEffectBindingLayout kBindingLayout{0, 1};
		constexpr const wchar_t *kFullscreenVertexShader = L"resources/shader/FullScreen.VS.hlsl";

		/// @brief 全画面三角形を描く共通の描画条件。頂点は SV_VertexID から作るため入力レイアウトは空
		PipelineRecipe CreateRecipe(ID3D12RootSignature *rootSignature, const std::filesystem::path &pixelShader) {
			PipelineRecipe recipe{};
			recipe.vertexShader = {kFullscreenVertexShader, L"main", L"vs_6_0"};
			recipe.pixelShader = {pixelShader, L"main", L"ps_6_0"};
			recipe.rootSignature = rootSignature;
			recipe.blendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
			recipe.rasterizerState.CullMode = D3D12_CULL_MODE_NONE;
			recipe.rasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
			recipe.depthStencilState.DepthEnable = false;
			// NOTE: 中間 RT と BackBuffer の RTV はどちらも SRGB 形式（DirectXCore::rtvDesc_）。
			recipe.renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
			recipe.depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
			recipe.primitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
			return recipe;
		}
	}

	///=============================================================================
	/// 初期化と登録
	void PostEffectManager::Initialize(DirectXCore *dxCore) {
		if (!dxCore) { throw std::invalid_argument("PostEffectManager::Initialize: DirectXCore is null"); }
		dxCore_ = dxCore;

		//========================================
		// 共通ルートシグネチャ
		rootSignature_ = RootSignatureBuilder{}
			.AddSrvTable(0, D3D12_SHADER_VISIBILITY_PIXEL)
			.AddCbv(0, D3D12_SHADER_VISIBILITY_PIXEL)
			.AddStaticSampler(RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE_WRAP))
			.Build(*dxCore_->GetDevice().Get());

		//========================================
		// 調整値の定数バッファ（全段分を 1 本で確保し、永続マップする）
		paramBuffer_ = dxCore_->CreateBufferResource(kParamStride * kMaxPostEffectStack);
		if (!paramBuffer_) { throw std::runtime_error("PostEffectManager: cannot create parameter buffer"); }
		void *mapped = nullptr;
		const HRESULT hr = paramBuffer_->Map(0, nullptr, &mapped);
		if (FAILED(hr) || !mapped) { throw std::runtime_error("PostEffectManager: cannot map parameter buffer"); }
		mappedParams_ = static_cast<uint8_t *>(mapped);
		std::memset(mappedParams_, 0, kParamStride * kMaxPostEffectStack);
		active_.reserve(kMaxPostEffectStack);

		//========================================
		// 同梱の効果
		for (auto &descriptor : BuiltinPostEffects()) {
			std::string error;
			if (!Register(std::move(descriptor), error)) {
				Logger::Log("PostEffect: 同梱の画面効果を登録できません: " + error, Logger::LogLevel::Error);
			}
		}
	}

	bool PostEffectManager::Register(PostEffectDescriptor descriptor, std::string &error) {
		if (!dxCore_) {
			error = "PostEffectManager が初期化されていません";
			return false;
		}
		//========================================
		// 記述子の検証（パイプライン生成の前に、CPU だけで分かる誤りを返す）
		if (registry_.Find(descriptor.id)) {
			error = descriptor.id + ": 同じ ID の画面効果が登録済みです";
			return false;
		}
		PostEffectRegistry check;
		if (!check.Register(descriptor, error)) { return false; }

		//========================================
		// パイプライン生成
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
		try {
			PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
			pipeline = builder.CreateGraphicsPipeline(CreateRecipe(rootSignature_.Get(), descriptor.pixelShader));
		} catch (const std::exception &exception) {
			error = descriptor.id + ": パイプラインを作成できません: " + exception.what();
			return false;
		}

		const std::string id = descriptor.id;
		if (!registry_.Register(std::move(descriptor), error)) { return false; }
		pipelines_.push_back(std::move(pipeline));
		Logger::Log("PostEffect: registered " + id, Logger::LogLevel::Success);
		return true;
	}

	void PostEffectManager::ReloadPipelines(std::string &errors) {
		// NOTE: active_ は差し替える PSO の生ポインターを持つため、次の SetStack まで空にしておく。
		active_.clear();
		const auto &descriptors = registry_.All();
		PipelineBuilder builder(*dxCore_->GetDevice().Get(), *dxCore_);
		for (size_t index = 0; index < descriptors.size(); ++index) {
			try {
				pipelines_[index] = builder.CreateGraphicsPipeline(CreateRecipe(rootSignature_.Get(), descriptors[index].pixelShader));
			} catch (const std::exception &exception) {
				errors += "画面効果 " + descriptors[index].id + ": " + exception.what() + "\n";
			}
		}
	}

	///=============================================================================
	/// 適用リスト
	void PostEffectManager::SetStack(const std::vector<PostEffectEntry> &entries) {
		active_.clear();
		const auto &descriptors = registry_.All();
		for (const auto &entry : entries) {
			if (!entry.enabled || active_.size() == kMaxPostEffectStack) { continue; }
			for (size_t index = 0; index < descriptors.size(); ++index) {
				if (descriptors[index].id != entry.id) { continue; }
				active_.push_back({pipelines_[index].Get(), PostEffectRegistry::Resolve(descriptors[index], entry)});
				break;
			}
		}
	}

	D3D12_GPU_VIRTUAL_ADDRESS PostEffectManager::WriteParams(size_t index, const PostEffectParamBlock &params) {
		std::memcpy(mappedParams_ + kParamStride * index, params.data(), sizeof(PostEffectParamBlock));
		return paramBuffer_->GetGPUVirtualAddress() + kParamStride * index;
	}

	const PostEffectParamBlock *PostEffectManager::GetWrittenParamsForTesting(size_t index) const {
		if (!mappedParams_ || index >= kMaxPostEffectStack) { return nullptr; }
		return reinterpret_cast<const PostEffectParamBlock *>(mappedParams_ + kParamStride * index);
	}

	void PostEffectManager::ApplyEffects(TextureManager &textureManager) {
		resourceTransitionPlan_.clear();
		resourceTransitions_.clear();
		auto &commandList = *dxCore_->GetCommandList().Get();

		//========================================
		// 入力画像の解決
		const D3D12_GPU_DESCRIPTOR_HANDLE sources[2] = {
			textureManager.GetSrvHandleGPU("RenderTexture0"),
			textureManager.GetSrvHandleGPU("RenderTexture1"),
		};
		if (sources[0].ptr == 0 || sources[1].ptr == 0) {
			throw std::runtime_error("PostEffect: RenderTexture SRV is not registered");
		}
		uint32_t inputIndex = dxCore_->GetRenderResourceIndex();
		outputIndex_ = inputIndex;

		//========================================
		// 効果なし：シーン画像をそのまま写す
		if (active_.empty()) {
			commandList.SetGraphicsRootSignature(dxCore_->GetRenderTextureRootSignature().Get());
			commandList.SetPipelineState(dxCore_->GetRenderTexturePipelineState().Get());
			PostEffectParameterSet parameters(PostEffectBindingLayout{0, PostEffectBindingLayout::kInvalidRootParameter});
			parameters.SetSourceTexture(sources[inputIndex]);
			parameters.Bind(commandList);
			commandList.DrawInstanced(3, 1, 0, 0);
			return;
		}

		//========================================
		// 中間 RT を交互に使って順に掛ける
		const uint32_t count = static_cast<uint32_t>(active_.size());
		uint32_t outputIndex = 1 - inputIndex;
		resourceTransitionPlan_ = BuildResourceTransitionPlan(count, inputIndex, outputToTexture_);
		commandList.SetGraphicsRootSignature(rootSignature_.Get());
		for (uint32_t i = 0; i < count; ++i) {
			// NOTE: 中間 RT へ書く段。エディター表示では最終段も中間 RT へ書き、BackBuffer には書かない。
			const bool toTexture = i + 1 < count || outputToTexture_;
			if (toTexture) {
				TransitionPostEffectResource(ToResourceSlot(outputIndex), PostEffectStage::BeforeEffect, outputIndex,
					D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
				SwitchRenderTarget(outputIndex);
			} else if (count > 1) {
				// NOTE: 中間 RT へ切り替えた後なので、最終段の前に BackBuffer を描画先へ戻す。
				dxCore_->BindPresentRenderTarget();
			}

			commandList.SetPipelineState(active_[i].pipeline);
			PostEffectParameterSet parameters(kBindingLayout);
			parameters.SetSourceTexture(sources[inputIndex]);
			parameters.SetConstantBuffer(WriteParams(i, active_[i].params));
			parameters.Bind(commandList);
			commandList.DrawInstanced(3, 1, 0, 0);

			if (toTexture) {
				TransitionPostEffectResource(ToResourceSlot(outputIndex), PostEffectStage::AfterEffect, outputIndex,
					D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				std::swap(inputIndex, outputIndex);
			}
		}
		if (!outputToTexture_) { return; }
		// 入れ替え後の入力側に最終段の結果がある。
		outputIndex_ = inputIndex;
		// WARNING: この後の ImGui は現在の描画先へ描く。中間 RT のままだと、読み取り状態の RT へ描いて D3D12 エラーになる。
		dxCore_->BindPresentRenderTarget();
	}

	///=============================================================================
	/// 診断
	std::vector<PostEffectManager::PostEffectResourceTransition> PostEffectManager::BuildResourceTransitionPlan() const {
		if (!dxCore_) { return {}; }
		return BuildResourceTransitionPlan(static_cast<uint32_t>(active_.size()), dxCore_->GetRenderResourceIndex(), outputToTexture_);
	}

	PostEffectManager::PostEffectTransitionComparisonResult PostEffectManager::CompareResourceTransitionPlanWithRecordedTransitions() const {
		return CompareResourceTransitionPlanWithRecordedTransitions(resourceTransitionPlan_, resourceTransitions_);
	}

	///=============================================================================
	/// 描画先と状態遷移
	void PostEffectManager::SwitchRenderTarget(uint32_t index) {
		auto *commandList = dxCore_->GetCommandList().Get();
		// NOTE: RTV Descriptor は DirectXCore 内の Allocator で確保済みの Handle を使う。
		const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = dxCore_->GetRenderTextureRtvHandle(index);
		const float clearColor[] = {0.298f, 0.427f, 0.698f, 1.0f};
		commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
		commandList->OMSetRenderTargets(1, &rtvHandle, false, nullptr);
	}

	void PostEffectManager::TransitionPostEffectResource(
		PostEffectResourceSlot slot,
		PostEffectStage stage,
		uint32_t index,
		D3D12_RESOURCE_STATES beforeState,
		D3D12_RESOURCE_STATES afterState) {
		auto commandList = dxCore_->GetCommandList();
		auto resource = dxCore_->GetRenderTextureResource(index);
		auto *recorder = dxCore_->GetRenderBarrierRecorder();
		if (!commandList || !resource || !recorder) {
			throw std::runtime_error("PostEffect internal barriers require a command list, render texture and RenderBarrierRecorder");
		}

		// NOTE: PostEffect内部ResourceはSceneColorと同じ実体を共有し得るため、一般RenderGraphには固定IDとして露出しない。
		recorder->Transition(*commandList.Get(), *resource.Get(), beforeState, afterState);
		resourceTransitions_.push_back(PostEffectResourceTransition{
			slot,
			beforeState,
			afterState,
			stage,
			static_cast<uint32_t>(resourceTransitions_.size()),
			index});
	}
}
