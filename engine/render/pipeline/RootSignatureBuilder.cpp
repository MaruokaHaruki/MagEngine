/*********************************************************************
 * \file RootSignatureBuilder.cpp
 * \brief ルートシグネチャの定型記述を宣言順の登録で組み立てる
 *********************************************************************/
#include "RootSignatureBuilder.h"
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>

#pragma comment(lib, "d3d12.lib")

namespace MagEngine {
	///=============================================================================
	/// 登録
	RootSignatureBuilder &RootSignatureBuilder::AddSrvTable(UINT shaderRegister, D3D12_SHADER_VISIBILITY visibility) {
		parameters_.push_back({D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, shaderRegister, visibility});
		return *this;
	}

	RootSignatureBuilder &RootSignatureBuilder::AddCbv(UINT shaderRegister, D3D12_SHADER_VISIBILITY visibility) {
		parameters_.push_back({D3D12_ROOT_PARAMETER_TYPE_CBV, shaderRegister, visibility});
		return *this;
	}

	RootSignatureBuilder &RootSignatureBuilder::AddStaticSampler(const D3D12_STATIC_SAMPLER_DESC &sampler) {
		samplers_.push_back(sampler);
		return *this;
	}

	RootSignatureBuilder &RootSignatureBuilder::SetFlags(D3D12_ROOT_SIGNATURE_FLAGS flags) {
		flags_ = flags;
		return *this;
	}

	D3D12_STATIC_SAMPLER_DESC RootSignatureBuilder::LinearSampler(D3D12_TEXTURE_ADDRESS_MODE addressMode, UINT shaderRegister) {
		D3D12_STATIC_SAMPLER_DESC sampler{};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = addressMode;
		sampler.AddressV = addressMode;
		sampler.AddressW = addressMode;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = shaderRegister;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		return sampler;
	}

	///=============================================================================
	/// 生成
	Microsoft::WRL::ComPtr<ID3DBlob> RootSignatureBuilder::Serialize() const {
		//========================================
		// 記述の組み立て
		// NOTE: テーブルは範囲配列を指すため、範囲は先に全件確保してからアドレスを渡す。
		std::vector<D3D12_DESCRIPTOR_RANGE> ranges(parameters_.size());
		std::vector<D3D12_ROOT_PARAMETER> rootParameters(parameters_.size());
		for (size_t index = 0; index < parameters_.size(); ++index) {
			const auto &source = parameters_[index];
			auto &parameter = rootParameters[index];
			parameter.ParameterType = source.type;
			parameter.ShaderVisibility = source.visibility;
			if (source.type == D3D12_ROOT_PARAMETER_TYPE_CBV) {
				parameter.Descriptor.ShaderRegister = source.shaderRegister;
				continue;
			}
			auto &range = ranges[index];
			range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
			range.NumDescriptors = 1;
			range.BaseShaderRegister = source.shaderRegister;
			range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
			parameter.DescriptorTable.pDescriptorRanges = &range;
			parameter.DescriptorTable.NumDescriptorRanges = 1;
		}
		D3D12_ROOT_SIGNATURE_DESC description{};
		description.Flags = flags_;
		description.pParameters = rootParameters.empty() ? nullptr : rootParameters.data();
		description.NumParameters = static_cast<UINT>(rootParameters.size());
		description.pStaticSamplers = samplers_.empty() ? nullptr : samplers_.data();
		description.NumStaticSamplers = static_cast<UINT>(samplers_.size());

		//========================================
		// シリアライズ
		Microsoft::WRL::ComPtr<ID3DBlob> signature;
		Microsoft::WRL::ComPtr<ID3DBlob> errors;
		const HRESULT hr = D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &errors);
		if (FAILED(hr)) {
			const std::string details = errors ? std::string(static_cast<const char *>(errors->GetBufferPointer()), errors->GetBufferSize()) : "診断情報なし";
			throw std::runtime_error(std::format("D3D12SerializeRootSignature failed: HRESULT 0x{:08X}: {}", static_cast<uint32_t>(hr), details));
		}
		return signature;
	}

	Microsoft::WRL::ComPtr<ID3D12RootSignature> RootSignatureBuilder::Build(ID3D12Device &device) const {
		const auto signature = Serialize();
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
		const HRESULT hr = device.CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		if (FAILED(hr)) {
			throw std::runtime_error(std::format("CreateRootSignature failed: HRESULT 0x{:08X}", static_cast<uint32_t>(hr)));
		}
		return rootSignature;
	}
}
