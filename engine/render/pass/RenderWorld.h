/*********************************************************************
 * \file   RenderWorld.h
 * \brief  フレーム単位の描画対象を保持するクラス
 *********************************************************************/
#pragma once

#include <cstdint>
#include <optional>
#include <memory>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#include "engine/graphics/line/LineRenderMode.h"
#include "engine/graphics/sprite/SpriteRenderMode.h"

namespace MagEngine {
	class Cloud;
	class LineManager;
	class Object3d;
	class Particle;
	class Skybox;
	class Sprite;
	class TrailEffect;
	class TextRenderer;

	/// @brief 不透明描画へ渡すモデルの非所有参照。登録先の描画終了まで有効にする。
	struct OpaqueRenderItem {
		Object3d *object = nullptr;
		bool visible = true;
	};

	/// @brief 背景描画へ渡すSkyboxの非所有参照。登録先の描画終了まで有効にする。
	struct SkyboxRenderItem {
		Skybox *skybox = nullptr;
		bool visible = true;
	};

	/// @brief 粒子描画へ渡す非所有参照。登録先の描画終了まで有効にする。
	struct ParticleRenderItem {
		Particle *particle = nullptr;
		bool visible = true;
	};

	/// @brief 雲描画へ渡す非所有参照。登録先の描画終了まで有効にする。
	struct CloudRenderItem {
		Cloud *cloud = nullptr;
		bool visible = true;
	};

	/// @brief 軌跡描画へ渡す非所有参照。登録先の描画終了まで有効にする。
	struct TrailRenderItem {
		TrailEffect *trail = nullptr;
		bool visible = true;
	};

	/// @brief 画像の非所有参照と描画モード、フレーム内の登録順を保持する。
	struct SpriteRenderItem {
		Sprite *sprite = nullptr;
		uint32_t submissionOrder = 0;
		bool visible = true;
		SpriteRenderMode renderMode = SpriteRenderMode::Ui;
	};

	/// @brief 線マネージャーの非所有参照と描画モード、フレーム内の登録順を保持する。
	struct LineRenderItem {
		LineManager *lineManager = nullptr;
		uint32_t submissionOrder = 0;
		bool visible = true;
		LineRenderMode renderMode = LineRenderMode::World;
	};
	/// @brief テキスト描画へ渡す非所有参照。登録先の描画終了まで有効にする。
	struct TextRenderItem { TextRenderer *renderer = nullptr; bool visible = true; };

	/// @brief 描画対象をフレーム単位で集約する。各項目のポインターは非所有で、描画が終わるまで有効であること。
	class RenderWorld {
	public:
		/// @brief 前フレームの非所有参照を消し、確保済み容量は再利用する
		void Clear();

		/// @brief 3D不透明描画対象を登録
		void AddOpaque(const OpaqueRenderItem &item);

		/// @brief Particle描画対象を登録
		void AddParticle(const ParticleRenderItem &item);

		/// @brief Trail描画対象を登録
		void AddTrail(const TrailRenderItem &item);

		/// @brief Sprite描画対象を登録
		void AddSprite(const SpriteRenderItem &item);

		/// @brief Line描画対象を登録
		void AddLine(const LineRenderItem &item);
		/// @brief テキスト描画を登録する。nullptrは無視し、参照先は描画終了まで有効にする。
		void AddText(TextRenderer *renderer);

		/// @brief フレームで使用するCloudを登録
		void AddCloud(const CloudRenderItem &item);

		/// @brief 登録済みCloudを取得
		const std::vector<CloudRenderItem> &GetClouds() const { return cloudItems_; }

		/// @brief フレームで使用するSkyboxを登録
		void SetSkybox(const SkyboxRenderItem &item);

		/// @brief 登録済みSkyboxを取得
		const SkyboxRenderItem *GetSkybox() const;

		/// @brief 3D不透明描画対象を取得
		const std::vector<OpaqueRenderItem> &GetOpaqueItems() const {
			return opaqueItems_;
		}

		/// @brief Particle描画対象を取得
		const std::vector<ParticleRenderItem> &GetParticleItems() const {
			return particleItems_;
		}

		/// @brief Trail描画対象を取得
		const std::vector<TrailRenderItem> &GetTrailItems() const {
			return trailItems_;
		}

		/// @brief Sprite描画対象を取得
		const std::vector<SpriteRenderItem> &GetSpriteItems() const {
			return spriteItems_;
		}

		/// @brief Line描画対象を取得
		const std::vector<LineRenderItem> &GetLineItems() const {
			return lineItems_;
		}
		const std::vector<TextRenderItem> &GetTextItems() const { return textItems_; }

		///--------------------------------------------------------------
		/// 作品専用パスの描画対象
		/// @brief 型ごとの一覧へ追加する。独自の RenderPass が GetCustom<T>() で読む。Clear で空にする（容量は再利用）
		/// @note T は非所有参照と描画条件だけを持つ小さな値にする。参照先は描画終了まで有効であること。
		template<class T>
		void AddCustom(const T &item) {
			auto &bucket = customBuckets_[std::type_index(typeid(T))];
			if (!bucket) { bucket = std::make_unique<CustomBucket<T>>(); }
			static_cast<CustomBucket<T> &>(*bucket).items.push_back(item);
		}
		/// @brief 今フレームに追加された T の一覧。未追加なら空
		template<class T>
		const std::vector<T> &GetCustom() const {
			static const std::vector<T> empty;
			const auto found = customBuckets_.find(std::type_index(typeid(T)));
			return found == customBuckets_.end() ? empty : static_cast<const CustomBucket<T> &>(*found->second).items;
		}

	private:
		struct CustomBucketBase {
			virtual ~CustomBucketBase() = default;
			virtual void Clear() = 0;
		};
		template<class T>
		struct CustomBucket final : CustomBucketBase {
			std::vector<T> items;
			void Clear() override { items.clear(); }
		};
		std::unordered_map<std::type_index, std::unique_ptr<CustomBucketBase>> customBuckets_;

		// NOTE: SceneやGameObjectの所有権は持たない。参照先は描画完了までScene側が保持する。
		std::optional<SkyboxRenderItem> skyboxItem_;
		std::vector<CloudRenderItem> cloudItems_;
		std::vector<OpaqueRenderItem> opaqueItems_;
		std::vector<TrailRenderItem> trailItems_;
		std::vector<SpriteRenderItem> spriteItems_;
		std::vector<LineRenderItem> lineItems_;
		std::vector<TextRenderItem> textItems_;
		std::vector<ParticleRenderItem> particleItems_;
		uint32_t nextSpriteSubmissionOrder_ = 0;
		uint32_t nextLineSubmissionOrder_ = 0;
	};
}
