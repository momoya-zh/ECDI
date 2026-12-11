#pragma once

#include "ECDI/Widget/CaretGeometry.h"

#include <string>

namespace ECDI {

/// @brief 文本输入 / IME 能力接口（Phase 51：解耦 Window 与具体 TextBox）
/// @details Window 经由 Widget::AsTextInputTarget() 查询焦点控件是否支持系统插入点同步与 IME 组合输入，
///          不再 dynamic_cast<TextBox*>，也不再依赖具体控件头文件；后续新增自定义编辑器或跨平台
///          对接 IBus/Fcitx/NSTextInputClient 时只需实现本接口。
class TextInputTarget {
public:
	virtual ~TextInputTarget() = default;

	/// @brief 获取插入点在窗口客户区中的几何（供系统 caret 与 IME 候选窗定位）
	virtual CaretGeometry GetCaretClientGeometry() = 0;

	/// @brief IME 组合串更新（临时区间预览，不触发正式编辑回调与撤销点）
	virtual void OnIMECompositionUpdate(const std::string& compositionText) = 0;

	/// @brief IME 组合提交（将组合区间转为正式文本）
	virtual void OnIMECompositionCommit(const std::string& resultText) = 0;
};

} // namespace ECDI
