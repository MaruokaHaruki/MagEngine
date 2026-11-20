/*********************************************************************
 * \file   Model.cpp
 * \brief  モデルクラス
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note
 *********************************************************************/
#include "Model.h"
#include "ModelSetup.h"
//---------------------------------------
// ファイル読み込み関数
#include <fstream>
#include <sstream>
//---------------------------------------
// テクスチャマネージャ
#include "TextureManager.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
///=============================================================================
///						初期化
	void Model::Initialize(ModelSetup *modelSetup, const std::string &directorypath, const std::string &filename) {
		if(vertexBuffer_ || materialBuffer_) {
			throw std::runtime_error("Model " + filename + ": already initialized; GPU references must finish before replacement");
		}
		try {
			if(!modelSetup || !modelSetup->GetDXManager() || !modelSetup->GetDXManager()->GetDevice()) {
				throw std::runtime_error("model setup/device is not initialized");
			}
			//========================================
			// 一時所有者ですべて生成し、失敗時は不完全なモデルを公開しない
			Model candidate;
			candidate.modelSetup_ = modelSetup;
			candidate.modelData_ = LoadModelFile(directorypath, filename);
			candidate.CreateVertexBuffer();
			candidate.CreateMaterialBuffer();
			auto &textures = modelSetup->GetTextureManager();
			for(const auto &range : candidate.modelData_.meshRanges) {
				textures.LoadTexture(range.material.textureFilePath);
			}

			modelData_ = std::move(candidate.modelData_);
			vertexBuffer_ = std::move(candidate.vertexBuffer_);
			materialBuffer_ = std::move(candidate.materialBuffer_);
			vertexBufferView_ = candidate.vertexBufferView_;
			materialData_ = candidate.materialData_;
			modelSetup_ = modelSetup;
		} catch(const std::exception &error) {
			throw std::runtime_error("Model " + directorypath + "/" + filename + ": " + error.what());
		}
	}

	///=============================================================================
	///
	void Model::Update() {
	}

	///=============================================================================
	///						描画
	void Model::Draw() {

		if(!vertexBuffer_ || !materialBuffer_) {
			throw std::runtime_error("One or more buffers are not initialized.");
		}
		// コマンドリスト取得
		auto commandList = modelSetup_->GetDXManager()->GetCommandList();

		// VertexBufferViewの設定
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		// マテリアルバッファの設定
		commandList->SetGraphicsRootConstantBufferView(0, materialBuffer_->GetGPUVirtualAddress());

		// 環境マップテクスチャの設定
		if(modelSetup_->HasEnvironmentTexture()) {
			commandList->SetGraphicsRootDescriptorTable(7, modelSetup_->GetTextureManager().GetSrvHandleGPU(modelSetup_->GetEnvironmentTexture()));
		}

		DrawMeshRanges(commandList.Get(), 1, static_cast<uint32_t>(modelData_.vertices.size()));
	}

	///=============================================================================
	///						インスタンシング描画
	void Model::InstancingDraw(uint32_t instanceCount) {
		if(!vertexBuffer_ || !materialBuffer_) {
			throw std::runtime_error("One or more buffers are not initialized.");
		}
		// コマンドリスト取得
		auto commandList = modelSetup_->GetDXManager()->GetCommandList();
		// VertexBufferViewの設定
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		// マテリアルバッファの設定
		commandList->SetGraphicsRootConstantBufferView(0, materialBuffer_->GetGPUVirtualAddress());
		// 既存の四角形用経路は先頭2三角形を使用する。
		DrawMeshRanges(commandList.Get(), instanceCount, (std::min)(6u, static_cast<uint32_t>(modelData_.vertices.size())));
	}

	///=============================================================================
	///						テクスチャの変更
	void Model::ChangeTexture(const std::string &textureFilePath) {
		if(!modelSetup_) { throw std::runtime_error("Model is not initialized"); }
		auto &textures = modelSetup_->GetTextureManager();
		textures.LoadTexture(textureFilePath);
		textureOverride_ = textures.GetSrvHandleGPU(textureFilePath);
	}

	///=============================================================================
	///						ローカルメンバ関数
	///--------------------------------------------------------------
	///						 材質ごとの描画
	void Model::DrawMeshRanges(ID3D12GraphicsCommandList *commandList, uint32_t instanceCount, uint32_t vertexCount) {
		if(textureOverride_) {
			commandList->SetGraphicsRootDescriptorTable(2, *textureOverride_);
			commandList->DrawInstanced(vertexCount, instanceCount, 0, 0);
			return;
		}
		auto &textures = modelSetup_->GetTextureManager();
		for(const auto &range : modelData_.meshRanges) {
			if(range.firstVertex >= vertexCount) { break; }
			const auto count = (std::min)(range.vertexCount, vertexCount - range.firstVertex);
			commandList->SetGraphicsRootDescriptorTable(2, textures.GetSrvHandleGPU(range.material.textureFilePath));
			commandList->DrawInstanced(count, instanceCount, range.firstVertex, 0);
		}
	}

	///--------------------------------------------------------------
	///						 ファイル読み込み関数
	/// NOTE:ディレクトリパスとファイルネームの設定を忘れずに
	MagMath::MaterialData Model::LoadMaterialTemplateFile(const std::string &directoryPath, const std::string &filename) {
		MagMath::MaterialData materialData;
		std::string line;
		std::ifstream file(directoryPath + "/" + filename);

		while(std::getline(file, line)) {
			std::string identifier;
			std::istringstream s(line);
			s >> identifier;

			if(identifier == "map_Kd") {
				std::string textureFilename;
				s >> textureFilename;
				materialData.textureFilePath = textureFilename;
			}
		}
		return materialData;
	}

	///--------------------------------------------------------------
	///						 OBJファイル読み込み関数
	MagMath::ModelData Model::LoadModelFile(const std::string &directoryPath, const std::string &filename) {
		//========================================
		// Assimpインポーターの作成
		Assimp::Importer importer;
		const std::string filePath = directoryPath + "/" + filename;
		const aiScene *scene = importer.ReadFile(filePath, aiProcess_FlipWindingOrder | aiProcess_FlipUVs);
		//========================================
		// 読み込みエラーのチェック
		auto fail = [&filePath](const char *reason) { throw std::runtime_error("Model " + filePath + ": " + reason); };
		if(!scene || !scene->HasMeshes() || !scene->mMeshes || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
			throw std::runtime_error("Model " + filePath + ": no complete meshes: " + importer.GetErrorString());
		}
		MagMath::ModelData modelData{};
		bool hasDiffuseTexture = false;
		//========================================
		// シーンの階層構造を構築

		//========================================
		// メッシュの取得
		for(uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
			aiMesh *mesh = scene->mMeshes[meshIndex];
			if(!mesh || !mesh->HasPositions() || !mesh->HasNormals() || !mesh->HasTextureCoords(0) ||
			   !mesh->mFaces || mesh->mNumFaces == 0) {
				fail("mesh requires positions, normals, UV0 and faces");
			}
			if(!scene->mMaterials || mesh->mMaterialIndex >= scene->mNumMaterials || !scene->mMaterials[mesh->mMaterialIndex]) {
				fail("invalid material index");
			}
			const auto firstVertex = static_cast<uint32_t>(modelData.vertices.size());
			//---------------------------------------
			// faseを解析
			for(uint32_t faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
				aiFace &face = mesh->mFaces[faceIndex];
				if(face.mNumIndices != 3 || !face.mIndices) { fail("only triangular faces are supported"); }
				if(modelData.vertices.size() > (std::numeric_limits<UINT>::max)() / sizeof(MagMath::VertexData) - 3) {
					fail("vertex buffer exceeds D3D12 view capacity");
				}
				//========================================
				// 頂点データの取得
				for(uint32_t vertexIndex = 0; vertexIndex < face.mNumIndices; ++vertexIndex) {
					uint32_t index = face.mIndices[vertexIndex];
					if(index >= mesh->mNumVertices) { fail("vertex index out of range"); }
					MagMath::VertexData vertexData{};
					vertexData.position.x = mesh->mVertices[index].x;
					vertexData.position.y = mesh->mVertices[index].y;
					vertexData.position.z = mesh->mVertices[index].z;
					vertexData.position.w = 1.0f; // w成分は1.0fに設定
					vertexData.texCoord.x = mesh->mTextureCoords[0][index].x;
					vertexData.texCoord.y = mesh->mTextureCoords[0][index].y;
					vertexData.normal.x = mesh->mNormals[index].x;
					vertexData.normal.y = mesh->mNormals[index].y;
					vertexData.normal.z = mesh->mNormals[index].z;
					if(!std::isfinite(vertexData.position.x) || !std::isfinite(vertexData.position.y) || !std::isfinite(vertexData.position.z) ||
					   !std::isfinite(vertexData.normal.x) || !std::isfinite(vertexData.normal.y) || !std::isfinite(vertexData.normal.z) ||
					   !std::isfinite(vertexData.texCoord.x) || !std::isfinite(vertexData.texCoord.y)) { fail("non-finite vertex data"); }
					// aiProcess_MakeLeftHandedはz* = -1で､右手系から左手系に変換するため手動で対処
					vertexData.position.z *= -1.0f;
					vertexData.normal.z *= -1.0f;
					modelData.vertices.push_back(vertexData);
				}
			}
			//---------------------------------------
			// マテリアルデータの解析
			const aiMaterial *material = scene->mMaterials[mesh->mMaterialIndex];
			aiString texturePath;
			const bool hasTexture = material->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath) == AI_SUCCESS && texturePath.length > 0;
			hasDiffuseTexture |= hasTexture;
			// diffuse 指定のない区間はモデル共通の色と照明をそのまま使う。
			const std::string textureFilePath = hasTexture ? texturePath.C_Str() : "white1x1.dds";
			const auto vertexCount = static_cast<uint32_t>(modelData.vertices.size()) - firstVertex;
			auto &ranges = modelData.meshRanges;
			if(!ranges.empty() && ranges.back().material.textureFilePath == textureFilePath) {
				ranges.back().vertexCount += vertexCount;
			} else {
				ranges.push_back({firstVertex, vertexCount, {textureFilePath}});
			}
		}

		if(modelData.vertices.empty() || !hasDiffuseTexture) { fail("missing vertices or diffuse texture"); }
		return modelData;
	}

	///--------------------------------------------------------------
	///                      Nodeの読み込み
	MagMath::Node Model::ReadNode(aiNode *node) {
		MagMath::Node result;

		// Assimpの行列を自前の行列形式に変換
		aiMatrix4x4 aiLocalMatrix = node->mTransformation;
		// 行列変換（aiMatrixは行優先、自前のMatrix4x4は列優先と仮定）
		MagMath::Matrix4x4 localMatrix;
		localMatrix.m[0][0] = aiLocalMatrix.a1;
		localMatrix.m[0][1] = aiLocalMatrix.b1;
		localMatrix.m[0][2] = aiLocalMatrix.c1;
		localMatrix.m[0][3] = aiLocalMatrix.d1;
		localMatrix.m[1][0] = aiLocalMatrix.a2;
		localMatrix.m[1][1] = aiLocalMatrix.b2;
		localMatrix.m[1][2] = aiLocalMatrix.c2;
		localMatrix.m[1][3] = aiLocalMatrix.d2;
		localMatrix.m[2][0] = aiLocalMatrix.a3;
		localMatrix.m[2][1] = aiLocalMatrix.b3;
		localMatrix.m[2][2] = aiLocalMatrix.c3;
		localMatrix.m[2][3] = aiLocalMatrix.d3;
		localMatrix.m[3][0] = aiLocalMatrix.a4;
		localMatrix.m[3][1] = aiLocalMatrix.b4;
		localMatrix.m[3][2] = aiLocalMatrix.c4;
		localMatrix.m[3][3] = aiLocalMatrix.d4;

		// ノードの情報を設定
		result.name = node->mName.C_Str();
		result.localMatrix = localMatrix;

		// 子ノードを再帰的に読み込む
		result.children.resize(node->mNumChildren);
		for(uint32_t i = 0; i < node->mNumChildren; ++i) {
			result.children[i] = ReadNode(node->mChildren[i]);
		}

		return result;
	}

	///--------------------------------------------------------------
	///						 頂点データの作成
	void Model::CreateVertexBuffer() {
		//========================================
		// 頂点リソースを作る
		vertexBuffer_ = modelSetup_->GetDXManager()->CreateBufferResource(sizeof(MagMath::VertexData) * modelData_.vertices.size());
		//========================================
		// 頂点バッファビューを作成する
		if(!vertexBuffer_) { throw std::runtime_error("cannot create vertex buffer"); }
		vertexBufferView_.BufferLocation = vertexBuffer_->GetGPUVirtualAddress();			   // リソースの先頭アドレスから使う
		vertexBufferView_.SizeInBytes = UINT(sizeof(MagMath::VertexData) * modelData_.vertices.size()); // 使用するリソースのサイズは頂点サイズ
		vertexBufferView_.StrideInBytes = sizeof(MagMath::VertexData);								   // 1頂点あたりのサイズ
		//========================================
		// 頂点リソースにデータを書き込む
		MagMath::VertexData *vertexData = nullptr;
		if(FAILED(vertexBuffer_->Map(0, nullptr, reinterpret_cast<void **>(&vertexData))) || !vertexData) {
			throw std::runtime_error("cannot map vertex buffer");
		}
		std::memcpy(vertexData, modelData_.vertices.data(), sizeof(MagMath::VertexData) * modelData_.vertices.size());
	}

	///--------------------------------------------------------------
	///						 マテリアルデータの作成
	void Model::CreateMaterialBuffer() {
		materialBuffer_ = modelSetup_->GetDXManager()->CreateBufferResource(sizeof(MagMath::Material));
		if(!materialBuffer_) { throw std::runtime_error("cannot create material buffer"); }
		// マテリアルデータ
		materialData_ = nullptr;
		// マテリアルデータ書き込み用変数
		MagMath::Material material = { {1.0f, 1.0f, 1.0f, 1.0f}, true };
		// 書き込むためのアドレス取得
		if(FAILED(materialBuffer_->Map(0, nullptr, reinterpret_cast<void **>(&materialData_))) || !materialData_) {
			throw std::runtime_error("cannot map material buffer");
		}
		// 今回は赤を書き込む
		*materialData_ = material;
		materialData_->uvTransform = MagMath::Identity4x4();
		// 光沢度
		materialData_->shininess = 32.0f;
		// 環境マップの初期設定
		materialData_->enableEnvironmentMap = 0;
		materialData_->environmentMapStrength = 1.0f;
	}
}
