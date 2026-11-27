/*********************************************************************
 * \file EditorTypeRegistry.h
 * \brief 描画型の設定検証と編集表示の明示登録
 *********************************************************************/
#pragma once
#include "EditorViewportMath.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "engine/base/time/FrameTime.h"
namespace MagEngine {
	class Camera;
	class RenderWorld;

	/// @brief 型ごとの描画実体。所有者は編集Host。GPU待機後に破棄する
	class EditorRenderable {
	public:
		virtual ~EditorRenderable() = default;
		virtual void Update(const EditorObjectRecord &record, const EditorDocument &document, Camera &camera, const FrameTime &time) = 0;
		virtual void RegisterRenderables(RenderWorld &world) = 0;
		virtual EditorBounds GetBounds() const = 0;
	};

	/// @brief 型別の設定 UI に渡す、呼び出し中だけ有効な参照
	struct EditorSettingsContext {
		const EditorDocument &document; ///< 表示中の文書（再生中は実行文書）
		const EditorDocument &editing;  ///< 保存対象の編集文書。再生中だけ存在する配置を候補から外すのに使う
		bool running = false;           ///< 再生中か
	};

	/// @brief 配置型の設定検証、編集 UI、境界、描画実体の生成を登録する。
	/// @details 型別の処理はここに集め、共有コード（パネル・Host・文書）に型 ID の分岐を書かない。
	struct EditorTypeDescriptor {
		std::string typeId;
		std::string displayName; ///< 「描画形式」の選択肢。空なら typeId を表示する
		nlohmann::json defaultSettings = nlohmann::json::object(); ///< 描画形式を切り替えたときの settings
		/// @brief 型固有の値を検証する。保存・読込・生成・パネルの確定で呼ぶ
		std::function<bool(const EditorObjectRecord &, std::string &)> validate;
		/// @brief 型固有の設定 UI（Debug のみ）。候補の record の settings と modelPath だけを変更し、変更したら true。
		///        それ以外の項目の変更は反映されない。実体と履歴は呼出側が扱う
		std::function<bool(EditorObjectRecord &, const EditorSettingsContext &)> drawSettings;
		/// @brief 設定から決まる選択用の境界。未設定なら描画実体の GetBounds を使う
		std::function<EditorBounds(const EditorObjectRecord &)> getBounds;
		std::function<std::unique_ptr<EditorRenderable>(const EditorObjectRecord &)> create;
		/// @brief この値が変わったら描画実体を作り直す（読み込む資産の識別）。未設定なら modelPath
		std::function<std::string(const EditorObjectRecord &)> renderAssetKey;
		/// @brief 姿勢だけの変更を、実体を作り直さず通常の検証も省いて反映してよいか
		/// @note 独自の姿勢制約を持つ型は false のままにする。
		bool transformOnlyUpdate = false;
	};

	/// @brief 型 ID から配置型の契約を引く。登録された記述子はレジストリが所有する。
	class EditorTypeRegistry {
	public:
		/// @brief 同じ型IDや空のIDは登録しない
		bool Register(EditorTypeDescriptor descriptor) {
			if (descriptor.typeId.empty()) { return false; }
			const auto [found, inserted] = types_.emplace(descriptor.typeId, std::move(descriptor));
			if (inserted) { ordered_.push_back(&found->second); }
			return inserted;
		}
		/// @brief 登録内容はRegistryの寿命まで有効。不在時nullptr
		const EditorTypeDescriptor *Find(std::string_view typeId) const {
			const auto found = types_.find(typeId);
			return found == types_.end() ? nullptr : &found->second;
		}
		/// @brief 登録順の記述子（「描画形式」の並び）。Registry の寿命まで有効
		const std::vector<const EditorTypeDescriptor *> &Ordered() const { return ordered_; }
		/// @brief 実体の再生成が必要か。型か renderAssetKey の値が違えば true
		bool NeedsRecreate(const EditorObjectRecord &left, const EditorObjectRecord &right) const {
			if (left.typeId != right.typeId) { return true; }
			const auto *type = Find(left.typeId);
			if (!type || !type->renderAssetKey) { return left.modelPath != right.modelPath; }
			return type->renderAssetKey(left) != type->renderAssetKey(right);
		}
	private:
		// NOTE: map の要素は移動しないため、ordered_ のポインターは Registry の寿命まで有効。
		std::map<std::string, EditorTypeDescriptor, std::less<>> types_;
		std::vector<const EditorTypeDescriptor *> ordered_;
	};
}
