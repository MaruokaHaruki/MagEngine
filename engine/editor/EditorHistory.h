/*********************************************************************
 * \file EditorHistory.h
 * \brief 編集値のUndo／Redo。GPU資源や選択ポインタは保持しない
 *********************************************************************/
#pragma once
#include "engine/scene/SceneDocument.h"
#include <deque>
namespace MagEngine {
	///=============================================================================
	/// 編集履歴
	class EditorHistory {
	public:
		/// @brief 検証済みの候補を1操作として記録。同じ値または不正な値は変更しない
		bool Execute(SceneDocument &document, const SceneDocument &replacement);
		bool Undo(SceneDocument &document);
		bool Redo(SceneDocument &document);
		void Reset();
	private:
		///--------------------------------------------------------------
		/// 値の履歴。初期版は100操作に限定
		std::deque<SceneDocument> undo_;
		std::deque<SceneDocument> redo_;
	};
}
