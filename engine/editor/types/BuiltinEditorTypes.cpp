/*********************************************************************
 * \file BuiltinEditorTypes.cpp
 * \brief エンジン同梱の配置型（3D モデル・画像・雲）の記述子
 *********************************************************************/
#include "BuiltinEditorTypes.h"

namespace MagEngine {
	bool RegisterBuiltinEditorTypes(EditorTypeRegistry &registry, const EngineContext &context, const std::filesystem::path &projectRoot) {
		return registry.Register(CreateObject3dEditorType(context, projectRoot)) &&
			registry.Register(CreateSpriteEditorType(context, projectRoot)) &&
			registry.Register(CreateCloudEditorType(context));
	}
}
