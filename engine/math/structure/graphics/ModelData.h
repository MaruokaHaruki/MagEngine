#pragma once
#include "MaterialData.h"
#include "Matrix4x4.h"
#include "VertexData.h"
#include <cstdint>
#include <vector>

namespace MagMath {

	/// @brief ノードデータ
	/// @note モデルの階層構造を表すためのデータ構造
	struct Node {
		Matrix4x4 localMatrix; // ローカル行列
		std::string name;
		std::vector<Node> children; // 子ノード
	};

	/// @brief 一つの diffuse テクスチャで描画する連続頂点範囲
	struct ModelMeshRange {
		uint32_t firstVertex = 0; // モデルの共通頂点バッファ内の頂点番号
		uint32_t vertexCount = 0;
		MaterialData material;
	};

	/// @brief モデルデータ
	struct ModelData {
		std::vector<VertexData> vertices;
		std::vector<ModelMeshRange> meshRanges; // 頂点バッファの順序で全頂点を重複なく覆う
		Node rootNode; // ルートノード
	};

} // namespace MagMath
