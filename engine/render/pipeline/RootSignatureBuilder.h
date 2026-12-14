/*********************************************************************
 * \file RootSignatureBuilder.h
 * \brief ルートシグネチャの定型記述を宣言順の登録で組み立てる
 *********************************************************************/
#pragma once
#include <d3d12.h>
#include <vector>
#include <wrl.h>

namespace MagEngine {
	///=============================================================================
	/// ルートシグネチャの組み立て
	/// @brief 追加した順にルートパラメーター番号 0, 1, 2... を割り当てる。
	/// @note 現行の描画は「1 記述子の SRV テーブル」「ルート CBV」「静的サンプラー」だけを使うため、それに限定する。
	class RootSignatureBuilder final {
	public:
		///--------------------------------------------------------------
		/// 登録
		/// @brief register(t<shaderRegister>) を 1 記述子のテーブルとして追加する
		RootSignatureBuilder &AddSrvTable(UINT shaderRegister, D3D12_SHADER_VISIBILITY visibility);
		/// @brief register(b<shaderRegister>) をルート CBV として追加する
		RootSignatureBuilder &AddCbv(UINT shaderRegister, D3D12_SHADER_VISIBILITY visibility);
		/// @brief 静的サンプラーを追加する。値はそのまま記述に入る
		RootSignatureBuilder &AddStaticSampler(const D3D12_STATIC_SAMPLER_DESC &sampler);
		/// @brief 既定は D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
		RootSignatureBuilder &SetFlags(D3D12_ROOT_SIGNATURE_FLAGS flags);

		///--------------------------------------------------------------
		/// 生成
		/// @brief 記述をバージョン 1 でシリアライズする
		/// @return シリアライズ結果。失敗時は HRESULT とシリアライザーの診断文を含む std::runtime_error を送出する
		Microsoft::WRL::ComPtr<ID3DBlob> Serialize() const;
		/// @brief シリアライズ結果からルートシグネチャを作る。失敗時は例外
		Microsoft::WRL::ComPtr<ID3D12RootSignature> Build(ID3D12Device &device) const;

		/// @brief 現行の描画で共通の線形補間サンプラー（全 Mip 使用、ピクセルシェーダーから参照）
		static D3D12_STATIC_SAMPLER_DESC LinearSampler(D3D12_TEXTURE_ADDRESS_MODE addressMode, UINT shaderRegister = 0);

	private:
		///--------------------------------------------------------------
		/// 内部状態
		struct Parameter {
			D3D12_ROOT_PARAMETER_TYPE type = D3D12_ROOT_PARAMETER_TYPE_CBV;
			UINT shaderRegister = 0;
			D3D12_SHADER_VISIBILITY visibility = D3D12_SHADER_VISIBILITY_ALL;
		};
		std::vector<Parameter> parameters_;
		std::vector<D3D12_STATIC_SAMPLER_DESC> samplers_;
		D3D12_ROOT_SIGNATURE_FLAGS flags_ = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	};
}
