/*********************************************************************
 * \file PostEffectRegistry.cpp
 * \brief 画面効果の記述子と、シーン文書に保存する適用リストの値
 *********************************************************************/
#include "PostEffectRegistry.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <set>

namespace MagEngine {
	namespace {
		bool IsFinite(const PostEffectValue &value) {
			return std::all_of(value.begin(), value.end(), [](float component) { return std::isfinite(component); });
		}

		/// @brief 値が項目の範囲内か。Float は x だけ、Color は rgba すべてを見る
		bool InRange(const PostEffectParamDesc &param, const PostEffectValue &value) {
			if (!IsFinite(value)) { return false; }
			if (param.kind == PostEffectParamKind::Float) {
				return value[0] >= param.minValue && value[0] <= param.maxValue;
			}
			return std::all_of(value.begin(), value.end(), [](float component) { return component >= 0.0f && component <= 1.0f; });
		}
	}

	///=============================================================================
	/// 登録と検索
	bool PostEffectRegistry::Register(PostEffectDescriptor descriptor, std::string &error) {
		//========================================
		// 記述子の形の検証
		if (descriptor.id.empty()) {
			error = "画面効果の ID が空です";
			return false;
		}
		if (Find(descriptor.id)) {
			error = descriptor.id + ": 同じ ID の画面効果が登録済みです";
			return false;
		}
		if (descriptor.params.size() > kMaxPostEffectParams) {
			error = std::format("{}: 調整項目は {} 個までです", descriptor.id, kMaxPostEffectParams);
			return false;
		}
		std::set<std::string> names;
		for (const auto &param : descriptor.params) {
			const bool validRange = std::isfinite(param.minValue) && std::isfinite(param.maxValue) && param.minValue <= param.maxValue;
			if (param.name.empty() || !names.insert(param.name).second || !validRange || !InRange(param, param.defaultValue)) {
				error = descriptor.id + ": 調整項目の名前・範囲・既定値が不正です (" + param.name + ")";
				return false;
			}
		}

		descriptors_.push_back(std::move(descriptor));
		error.clear();
		return true;
	}

	const PostEffectDescriptor *PostEffectRegistry::Find(std::string_view id) const {
		// shortcut: 線形探索。登録数が数十を超えたら ID からの索引を持つ。
		for (const auto &descriptor : descriptors_) {
			if (descriptor.id == id) { return &descriptor; }
		}
		return nullptr;
	}

	///=============================================================================
	/// 保存値の検証と変換
	bool PostEffectRegistry::Validate(const std::vector<PostEffectEntry> &entries, std::string &error) const {
		if (entries.size() > kMaxPostEffectStack) {
			error = std::format("画面効果は {} 段までです", kMaxPostEffectStack);
			return false;
		}
		for (size_t index = 0; index < entries.size(); ++index) {
			const auto &entry = entries[index];
			const auto *descriptor = Find(entry.id);
			if (!descriptor) {
				error = std::format("画面効果 {} 段目: 未登録の ID です ({})", index + 1, entry.id);
				return false;
			}
			for (const auto &[name, value] : entry.params) {
				const auto found = std::find_if(descriptor->params.begin(), descriptor->params.end(),
					[&](const PostEffectParamDesc &param) { return param.name == name; });
				if (found == descriptor->params.end() || !InRange(*found, value)) {
					error = std::format("画面効果 {} 段目 ({}): 項目 {} が未定義か範囲外です", index + 1, entry.id, name);
					return false;
				}
			}
		}
		error.clear();
		return true;
	}

	PostEffectParamBlock PostEffectRegistry::Resolve(const PostEffectDescriptor &descriptor, const PostEffectEntry &entry) {
		PostEffectParamBlock block{};
		for (size_t slot = 0; slot < descriptor.params.size(); ++slot) {
			const auto &param = descriptor.params[slot];
			const auto found = entry.params.find(param.name);
			block[slot] = found == entry.params.end() ? param.defaultValue : found->second;
		}
		return block;
	}

	PostEffectEntry PostEffectRegistry::CreateDefaultEntry(const PostEffectDescriptor &descriptor) {
		PostEffectEntry entry;
		entry.id = descriptor.id;
		for (const auto &param : descriptor.params) {
			entry.params.emplace(param.name, param.defaultValue);
		}
		return entry;
	}

	///=============================================================================
	/// 同梱の画面効果
	std::vector<PostEffectDescriptor> BuiltinPostEffects() {
		std::vector<PostEffectDescriptor> descriptors;

		PostEffectDescriptor grayscale;
		grayscale.id = "grayscale";
		grayscale.displayName = "グレースケール";
		grayscale.pixelShader = "resources/shader/Grayscale.PS.hlsl";
		grayscale.params.push_back({"strength", "強さ", PostEffectParamKind::Float, {1.0f, 0.0f, 0.0f, 0.0f}, 0.0f, 1.0f});
		descriptors.push_back(std::move(grayscale));

		PostEffectDescriptor vignette;
		vignette.id = "vignette";
		vignette.displayName = "ビネット";
		vignette.pixelShader = "resources/shader/Vignette.PS.hlsl";
		// 既定値は移行前のシェーダーに埋め込まれていた値。
		vignette.params.push_back({"strength", "強さ", PostEffectParamKind::Float, {0.8f, 0.0f, 0.0f, 0.0f}, 0.0f, 1.0f});
		vignette.params.push_back({"power", "減衰の急さ", PostEffectParamKind::Float, {2.0f, 0.0f, 0.0f, 0.0f}, 0.1f, 8.0f});
		vignette.params.push_back({"color", "周辺の色", PostEffectParamKind::Color, {0.0f, 0.0f, 0.0f, 1.0f}});
		descriptors.push_back(std::move(vignette));

		PostEffectDescriptor crt;
		crt.id = "crt";
		crt.displayName = "ブラウン管風";
		crt.pixelShader = "resources/shader/CRT.PS.hlsl";
		descriptors.push_back(std::move(crt));

		return descriptors;
	}
}
