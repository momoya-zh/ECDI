#pragma once

#include "ECDI/Core/Color.h"
#include "ECDI/Core/CursorShape.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace ECDI {

/// @brief 段内样式描述符（Phase 44，#88；Phase 45 扩展；Phase 48 增加 background；Phase 50 增加文本装饰与光标覆盖）
/// @details 允许覆盖字体族、字重、斜体、字号、前景色、背景底色、删除线、下划线与悬停光标形态。
///          size 覆盖 = DIP 绝对值（与 Font.size 同语义，不跨换算）；无效值（非有限 / ≤ 0）视同 nullopt（D45-11）。
struct SpanStyle {
	std::optional<std::string>   family        = std::nullopt; ///< 字体族（std::nullopt 表示继承基样式）
	std::optional<std::uint16_t> weight        = std::nullopt; ///< 字重（400=Regular, 700=Bold；std::nullopt 表示继承）
	std::optional<Color>         foreground    = std::nullopt; ///< 前景色（std::nullopt 表示继承控件当前前景色）
	std::optional<bool>          italic        = std::nullopt; ///< 斜体（std::nullopt 表示继承）
	std::optional<float>         size          = std::nullopt; ///< 字号（DIP 绝对值；std::nullopt 表示继承）
	std::optional<Color>         background    = std::nullopt; ///< 背景底色（std::nullopt 表示无底色，追加于末尾以保 C7560 声明序）
	std::optional<bool>          strikethrough = std::nullopt; ///< 删除线（std::nullopt / false 表示不绘制）
	std::optional<bool>          underline     = std::nullopt; ///< 下划线（std::nullopt / false 表示不绘制）
	std::optional<CursorShape>   cursor        = std::nullopt; ///< 悬停光标覆盖（std::nullopt 表示继承控件自身光标）

	bool operator==(const SpanStyle&) const noexcept = default;
};

/// @brief 是否具有有效的 size 覆盖（D45-11 内部辅助）
inline bool IsEffectiveSizeOverride(const SpanStyle& s) noexcept {
	return s.size.has_value() && *s.size < 1.0e9f && *s.size > 0.0f;
}

/// @brief 样式区间契约（Phase 44，#88；Phase 50 增加交互标识符 id）
/// @details 码点索引空间；区间半开 [startCp, startCp + cpCount)；空 spans 列表等价于普通纯文本
struct TextSpan {
	std::size_t startCp = 0; ///< 起始码点索引（UTF-8 解码后的字符位置，非字节偏移）
	std::size_t cpCount = 0; ///< 覆盖的码点数量
	SpanStyle   style{};     ///< 样式覆盖属性
	std::string id{};        ///< 可选交互标识（如 URL / 动作键；非空时参与 span 点击命中回调）

	bool operator==(const TextSpan&) const noexcept = default;
};

/// @brief 行内 span 坐标命中结果（Phase 50）
struct SpanHit {
	std::size_t cpIndex = 0; ///< 命中的全局码点索引
	std::size_t startCp = 0; ///< 所属 TextSpan 起始码点索引
	std::size_t cpCount = 0; ///< 所属 TextSpan 覆盖码点数
	std::string id{};        ///< 所属 TextSpan 标识符（空串表示纯样式 span）

	bool operator==(const SpanHit&) const noexcept = default;
};

} // namespace ECDI
