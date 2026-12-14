// MagEngine Scene: u8"resources/config/scenes/test.json"
/*********************************************************************
 * \file Scene_test_2effd186dc41e000.cpp
 * \brief この配置に対応するゲーム処理
 * \note 自動生成と対応付けに使うため、先頭の MagEngine Scene 行は保持してください。
 *********************************************************************/
#include "application/scene/GameScene.h"

namespace {
    ///=============================================================================
    /// シーン開始とフレーム更新
    class Scene_test_2effd186dc41e000 final : public MagEngine::Scene {
    public:
        /// @brief 再生開始時に１度だけ呼ばれる。初期配置を World から取得できる。
        bool OnEnter(MagEngine::World &world, std::string &error) override {
            (void)world;
            error.clear();
            return true;
        }

        /// @brief コンポーネントと物理更新の前に呼ばれる。dt は秒。
        void OnUpdate(MagEngine::World &world, float dt) override {
            (void)world;
            (void)dt;
        }
    };

    std::unique_ptr<MagEngine::Scene> CreateScene() {
        return std::make_unique<Scene_test_2effd186dc41e000>();
    }

    // 配置の相対パスを登録し、ビルド後の Play と通常起動で同じクラスを使う。
    [[maybe_unused]] const bool registered = MagEngine::RegisterScene(std::filesystem::path(u8"resources/config/scenes/test.json"), &CreateScene);
}
