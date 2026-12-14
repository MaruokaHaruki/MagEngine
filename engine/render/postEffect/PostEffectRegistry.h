/*********************************************************************
 * \file PostEffectRegistry.h
 * \brief 画面効果の記述子と、シーン文書に保存する適用リストの値
 *********************************************************************/
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace MagEngine {
	///=============================================================================
	/// 上限
	/// @note 1 項目＝HLSL の float4 1 スロット。PostEffect.hlsli の gParams[8] と一致させる。
	constexpr size_t kMaxPostEffectParams = 8;
	/// @note 定数バッファの確保数。シーン文書の検証でもこの段数を超えるリストを拒否する。
	constexpr size_t kMaxPostEffectStack = 16;

	/// @brief 1 段分の float4 値。未使用の成分は 0
	using PostEffectValue = std::array<float, 4>;
	/// @brief GPU へ送る 1 段分の値。HLSL の gParams[8] と同じ並び
	using PostEffectParamBlock = std::array<PostEffectValue, kMaxPostEffectParams>;

	///=============================================================================
	/// 記述子
	enum class PostEffectParamKind : uint8_t {
		Float, ///< x 成分だけを使う。min〜max に収める
		Color, ///< rgba を 0〜1 で使う
	};

	/// @brief 調整項目 1 つ。並び順が gParams の添字になる
	struct PostEffectParamDesc {
		std::string name;  ///< 保存キー。英数字で、記述子内で一意
		std::string label; ///< エディターの表示名
		PostEffectParamKind kind = PostEffectParamKind::Float;
		PostEffectValue defaultValue{};
		float minValue = 0.0f;
		float maxValue = 1.0f;
	};

	/// @brief 画面効果の種類。全画面頂点シェーダーと共通ルートシグネチャ（t0, b0, s0）で描く
	struct PostEffectDescriptor {
		std::string id;          ///< シーン文書に保存する識別子
		std::string displayName; ///< エディターの表示名
		std::filesystem::path pixelShader; ///< 作業フォルダー基準（例：resources/shader/Vignette.PS.hlsl）
		std::vector<PostEffectParamDesc> params;
	};

	///=============================================================================
	/// シーン文書の値
	/// @brief 適用リストの 1 段。シーン文書が所有し、上から順に掛ける
	struct PostEffectEntry {
		std::string id;
		bool enabled = true;
		std::map<std::string, PostEffectValue> params; ///< 未指定の項目は記述子の既定値を使う
		bool operator==(const PostEffectEntry &) const = default;
	};

	///=============================================================================
	/// 登録簿
	/// @brief 画面効果の記述子を登録順に保持する。GPU に依存しないため CPU だけで検証できる
	class PostEffectRegistry final {
	public:
		/// @brief 記述子の形を検証して追加する。重複 ID・不正な項目は追加せず false
		bool Register(PostEffectDescriptor descriptor, std::string &error);
		/// @return 登録簿の寿命まで有効な記述子。未登録なら nullptr
		const PostEffectDescriptor *Find(std::string_view id) const;
		/// @brief 登録順（エディターの追加候補の並び）
		const std::deque<PostEffectDescriptor> &All() const { return descriptors_; }
		/// @brief 段数・ID・項目名・値の範囲を検証する。失敗時は段番号と ID を error へ書く
		bool Validate(const std::vector<PostEffectEntry> &entries, std::string &error) const;
		/// @brief 保存値と既定値から GPU 用の値を作る。記述子にない項目は無視する
		static PostEffectParamBlock Resolve(const PostEffectDescriptor &descriptor, const PostEffectEntry &entry);
		/// @brief 全項目を既定値で持つ新しい段を作る
		static PostEffectEntry CreateDefaultEntry(const PostEffectDescriptor &descriptor);

	private:
		// NOTE: Find が返す参照を追加後も保つため、要素を移動しない deque を使う。
		std::deque<PostEffectDescriptor> descriptors_;
	};

	/// @brief エンジン同梱の画面効果（グレースケール・ビネット・ブラウン管風）
	std::vector<PostEffectDescriptor> BuiltinPostEffects();
}
