/*********************************************************************
 * \file   TextureManager.cpp
 * \brief  テクスチャ管理
 *
 * \author Harukichimaru
 * \date   October 2024
 * \note
 *********************************************************************/
#include "TextureManager.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <stdexcept>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
	///=============================================================================
	///								初期化
	void TextureManager::Initialize(DirectXCore *dxCore, const std::string &textureDirectoryPath, SrvSetup *srvSetup) {
		//---------------------------------------
		// SRVの数と同期
		textureDatas_.reserve(SrvSetup::kMaxSRVCount_);
		//---------------------------------------
		// 引数でdxManagerを受取
		dxCore_ = dxCore;
		//---------------------------------------
		// ディレクトリパスの設定
		kTextureDirectoryPath = textureDirectoryPath;
		//---------------------------------------
		// SrvSetupの設定
		srvSetup_ = srvSetup;

		CreateRenderTextureMetaData();
	}

	///=============================================================================
	///						テクスチャファイルの読み込み
	void TextureManager::LoadTexture(const std::string &filePath) {
		// ディレクトリパスを追加
		std::string fullPath = kTextureDirectoryPath + filePath;
		if (textureDatas_.contains(fullPath)) { return; }

		// ファイルと容量を確認してからGPUへ転送を記録する。
		if (!srvSetup_ || !srvSetup_->CanAllocate()) {
			throw std::runtime_error("Texture SRV capacity unavailable: " + fullPath);
		}
		const auto check = [&fullPath](HRESULT hr, const char *operation) {
			if (FAILED(hr)) {
				throw std::runtime_error(std::format("{} failed for '{}': 0x{:08X}",
					operation, fullPath, static_cast<unsigned>(hr)));
			}
		};
		const auto widePath = WstringUtility::ConvertString(fullPath);
		auto lowerPath = fullPath;
		std::ranges::transform(lowerPath, lowerPath.begin(),
			[](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

		DirectX::ScratchImage image;
		if (lowerPath.ends_with(".dds")) {
			check(DirectX::LoadFromDDSFile(widePath.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image), "DDS decode");
		} else {
			check(DirectX::LoadFromWICFile(widePath.c_str(), DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image), "WIC decode");
		}
		const auto &metadata = image.GetMetadata();
		if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D ||
			metadata.arraySize != (metadata.IsCubemap() ? 6u : 1u)) {
			throw std::runtime_error("Unsupported texture dimension or array size: " + fullPath);
		}
		if (!DirectX::IsCompressed(metadata.format) && !metadata.IsCubemap() && metadata.mipLevels == 1) {
			DirectX::ScratchImage mipImages;
			check(DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), metadata,
				DirectX::TEX_FILTER_SRGB, 0, mipImages), "Mipmap generation");
			image = std::move(mipImages);
		}

		// GPUコマンドが参照する資源の所有先を確保し、失敗したロードは登録から取り除く。
		auto entry = textureDatas_.try_emplace(fullPath).first;
		auto &textureData = entry->second;
		try {
			textureData.metadata = image.GetMetadata();
			textureData.resource = dxCore_->CreateTextureResource(textureData.metadata);
			textureData.interMediateResource = dxCore_->UploadTextureData(textureData.resource, image);
		} catch (const std::exception &error) {
			textureDatas_.erase(entry);
			throw std::runtime_error("Texture upload failed for '" + fullPath + "': " + error.what());
		}
		// 容量は入口で確認済み。この処理は描画スレッドだけで実行する。
		textureData.srvHandle = dxCore_->GetResourceAllocator().Allocate();

		//---------------------------------------
		// SRVの生成
		// metaDataを元にSRVの設定
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = textureData.metadata.format;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		// Cubemapかどうかをチェック
		if (textureData.metadata.IsCubemap()) {
			// キューブマップテクスチャ
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
			srvDesc.TextureCube.MostDetailedMip = 0;		// 最も詳細なミップレベル
			srvDesc.TextureCube.MipLevels = UINT_MAX;		// ミップレベルの数
			srvDesc.TextureCube.ResourceMinLODClamp = 0.0f; // 最小LODクランプ値
		} else {
			// 通常のテクスチャ
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; // 2Dテクスチャ
			srvDesc.Texture2D.MipLevels = UINT(textureData.metadata.mipLevels);
		}
		// SRVの生成
		dxCore_->GetDevice().Get()->CreateShaderResourceView(textureData.resource.Get(), &srvDesc, textureData.srvHandle.cpuHandle);
	}

	///=============================================================================
	///								終了処理
	void TextureManager::Finalize() {
		// GPU同期後に呼ばれる前提で、SRV参照元のテクスチャを明示的に解放するため。
		textureDatas_.clear();
		dxCore_ = nullptr;
		srvSetup_ = nullptr;
	}

	///=============================================================================
	/// 登録済みテクスチャの参照
	const TextureData &TextureManager::RequireTexture(const std::string &filePath) const {
		const auto key = filePath == "RenderTexture0" || filePath == "RenderTexture1"
			? filePath : kTextureDirectoryPath + filePath;
		const auto found = textureDatas_.find(key);
		if (found == textureDatas_.end()) {
			throw std::runtime_error("Texture is not loaded: " + key);
		}
		return found->second;
	}

	uint32_t TextureManager::GetTextureIndex(const std::string &filePath) {
		return RequireTexture(filePath).srvHandle.index;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string &filePath) {
		return RequireTexture(filePath).srvHandle.gpuHandle;
	}

	D3D12_CPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleCPU(const std::string &filePath) {
		return RequireTexture(filePath).srvHandle.cpuHandle;
	}

	const DirectX::TexMetadata &TextureManager::GetMetadata(const std::string &filePath) {
		return RequireTexture(filePath).metadata;
	}

	///=============================================================================
	///				レンダーテクスチャ用メタデータの作成
	void TextureManager::CreateRenderTextureMetaData() {
		TextureData &textureData1 = textureDatas_["RenderTexture0"];

		textureData1.srvHandle = dxCore_->GetResourceAllocator().Allocate();
		assert(textureData1.srvHandle.IsValid());
		srvSetup_->CreateOffScreenTexture(textureData1.srvHandle.index, 0);

		TextureData &textureData2 = textureDatas_["RenderTexture1"];

		textureData2.srvHandle = dxCore_->GetResourceAllocator().Allocate();
		assert(textureData2.srvHandle.IsValid());
		srvSetup_->CreateOffScreenTexture(textureData2.srvHandle.index, 1);
		RefreshRenderTextureViews();
	}
	///=============================================================================
	/// 描画画像の既存ビューを更新する（通常資産は対象外）
	void TextureManager::RefreshRenderTextureViews() {
		for (uint32_t i = 0; i < 2; ++i) {
			auto &data = textureDatas_.at(i == 0 ? "RenderTexture0" : "RenderTexture1");
			srvSetup_->CreateOffScreenTexture(data.srvHandle.index, i);
			const auto desc = dxCore_->GetRenderTextureResource(i)->GetDesc();
			data.metadata.width = static_cast<size_t>(desc.Width); data.metadata.height = desc.Height;
			data.metadata.format = desc.Format; data.metadata.mipLevels = 1; data.metadata.arraySize = 1; data.metadata.depth = 1;
			data.metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
		}
	}
}
