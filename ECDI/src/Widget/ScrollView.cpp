#include "ECDI/Widget/ScrollView.h"

#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Animation/Easing.h"
#include "ECDI/Core/ECDIAssert.h"
#include "ECDI/EventSystem/Input/Mouse/MouseWheelEvent.h"
#include "ECDI/Widget/ScrollBar.h"
#include "ECDI/Window/Window.h"
#include "Widget/ScrollContent.h"   // 内部头（src 内相对 include——同 CaptionButton 先例）

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>

namespace ECDI{

namespace{   // 匿名 namespace：ScrollView 内部常量（不暴露）

	/// @brief 条的**四边内缩**（v1.6）——动机同 scrollbar-placement-and-appearance v1.5：条贴边 + 满高会压住
	/// **外层容器**的边框环与圆角（ModelProbe 的模型列表 = 外层 Panel：1px 环 + 8px 圆角，ScrollView 铺满其内）。
	/// ★ `ScrollView` **无样式能力**（装饰归外层容器，详设 §3.6）⇒ 内缩是**固定布局量**，不是样式字段（D13）。
	constexpr int kBarInset = 2;

	/// @brief 条在视口里占的**总尺寸** = 厚度 + 内缩——★ 4 处公式共用此处，防漂移
	int BarFootprint(int thickness) noexcept{
		return thickness + kBarInset;
	}

}

ScrollView::ScrollView(){

	// ① 内容节点：**偏移的消费者**——唯一进入内容坐标系的子树（详设 §3.3）
	auto content = std::make_unique<ScrollContent>(*this);
	m_content = content.get();
	AddChild(std::move(content));

	// ② 两条：**最后 AddChild ⇒ HitTest 逆序时条优先命中**（天然满足"条优先成为 target"）
	auto vbar = std::make_unique<ScrollBar>(ScrollBar::Orientation::Vertical);
	m_vBar = vbar.get();
	AddChild(std::move(vbar));

	auto hbar = std::make_unique<ScrollBar>(ScrollBar::Orientation::Horizontal);
	m_hBar = hbar.get();
	AddChild(std::move(hbar));

	// ③ 条 → 容器：用户操作驱动的偏移变化（`ScrollBar::SetOffset` 不回触发 ⇒ 无递归环）
	m_vBar->SetOnOffsetChanged([this](int offset){ SetContentOffset(GetScrollOffsetX(), offset); });
	m_hBar->SetOnOffsetChanged([this](int offset){ SetContentOffset(offset, GetScrollOffsetY()); });

	ApplyLayout();

}

ScrollView::~ScrollView() = default;   // 三个成员皆**非拥有**——生命周期归 m_children（C14）

// ── 内容 ─────────────────────────────────────────────────────

Widget& ScrollView::GetContentView() noexcept{ return *m_content; }

const Widget& ScrollView::GetContentView() const noexcept{ return *m_content; }

void ScrollView::UpdateContentExtent(){

	// D6：内容坐标系下二维包围盒右下角（负向钳 0）——**不是 Σ**（间隔会漏算）
	int w = 0;
	int h = 0;

	const size_t n = m_content->GetChildCount();

	for (size_t i = 0; i < n; ++i){

		const Widget* child = m_content->GetChildAt(i);

		w = (std::max)(w, child->GetX() + child->GetWidth());
		h = (std::max)(h, child->GetY() + child->GetHeight());

	}

	SetContentExtent(w, h);

}

void ScrollView::SetContentExtent(int width, int height){

	const int w = (std::max)(0, width);
	const int h = (std::max)(0, height);

	if (w == m_contentW && h == m_contentH){

		return;   // 同尺寸 no-op（避免无谓重排）

	}

	m_contentW = w;
	m_contentH = h;

	m_content->SetSize(m_contentW, m_contentH);   // 内容坐标空间的根尺寸 = 内容 extent

	// ★ 顺序冻结（详设 §2.6）：**不得调换**
	ApplyLayout();     // ① 条几何 + 可见性 ⇒ 定下 ViewportWidth/Height
	ClampOffset();     // ② 用**新** viewport 重算 maxOffset 并 clamp（防内容变短后 offset 悬空）
	SyncBars();        // ③ 条范围 + 可见性 + 滑块位置

	Invalidate();

}

Size ScrollView::GetContentExtent() const noexcept{

	return Size{ static_cast<float>(m_contentW), static_cast<float>(m_contentH) };

}

// ── 偏移（唯一权威 + clamp）──────────────────────────────────

void ScrollView::SetContentOffset(int x, int y){

	const int cx = (std::clamp)(x, 0, GetMaxOffsetX());
	const int cy = (std::clamp)(y, 0, GetMaxOffsetY());

	m_targetOffsetX = cx;
	m_targetOffsetY = cy;

	if (Window* window = GetWindow()){
		window->GetAnimationManager().Cancel(m_scrollAnimTokenX);
		window->GetAnimationManager().Cancel(m_scrollAnimTokenY);
	}

	if (cx == m_offsetX && cy == m_offsetY){

		return;   // 同值 no-op

	}

	m_offsetX = cx;
	m_offsetY = cy;

	SyncBars();   // 滑块位置跟随（条自身不 clamp——D11 单一真相源）
	Invalidate();

}

int ScrollView::GetScrollOffsetX() const noexcept{ return m_offsetX; }

int ScrollView::GetScrollOffsetY() const noexcept{ return m_offsetY; }

int ScrollView::GetMaxOffsetX() const noexcept{

	return (std::max)(0, m_contentW - ViewportWidth());

}

int ScrollView::GetMaxOffsetY() const noexcept{

	return (std::max)(0, m_contentH - ViewportHeight());

}

// ── 配置 ─────────────────────────────────────────────────────

void ScrollView::SetScrollStep(int step) noexcept{

	FRAMEWORK_ASSERT(step >= 0);   // 负步长无合理语义

	if (step < 0){

		return;   // release 下忽略（不把契约建立在断言上）

	}

	m_step = step;

}

int ScrollView::GetScrollStep() const noexcept{ return m_step; }

void ScrollView::SetScrollBarVisible(bool visible){

	if (visible == m_barsVisible){

		return;

	}

	m_barsVisible = visible;

	// 可见性变化 ⇒ 条不再占位 ⇒ viewport 变 ⇒ 同一套顺序冻结链
	ApplyLayout();
	ClampOffset();
	SyncBars();

	Invalidate();

}

bool ScrollView::IsScrollBarVisible() const noexcept{ return m_barsVisible; }

ScrollBar* ScrollView::GetVerticalScrollBar() noexcept{ return m_vBar; }

ScrollBar* ScrollView::GetHorizontalScrollBar() noexcept{ return m_hBar; }

// ── 内部：双轴 viewport（两轮判定——详设 §3.3）────────────────

int ScrollView::VerticalBarThickness() const noexcept{

	// 厚度来自样式（主题可改）⇒ 单点可查（ScrollBar::GetThickness）
	return (m_vBar != nullptr) ? m_vBar->GetThickness() : 0;

}

int ScrollView::HorizontalBarThickness() const noexcept{

	// 同上——读的是**横条自己的**样式，不是竖条的（#84 S6 / 审计 M5）
	return (m_hBar != nullptr) ? m_hBar->GetThickness() : 0;

}

bool ScrollView::NeedsVerticalBar() const noexcept{

	if (!m_barsVisible){

		return false;

	}

	// ★ #84（S1）：扣除量必须取**横条**厚度——「是否需要竖条」取决于视口**高**，
	//    而视口高被**横条**吃掉。此处曾误用竖条厚度（审计 M5 的第①②面）。
	const int w0 = GetWidth();
	const int h0 = GetHeight();

	// 第一轮：用**未扣除**的视口初判
	const bool nV1 = m_contentH > h0;
	const bool nH1 = m_contentW > w0;

	// 第二轮：按第一轮结论扣除后再判——**单调升级**
	//（viewport 只会变小 ⇒ need 只会 false→true ⇒ 并集即不动点，最多 2 轮收敛）
	const int tH = h0 - (nH1 ? BarFootprint(HorizontalBarThickness()) : 0);   // v1.6：条占「厚度 + 内缩」

	return nV1 || (m_contentH > tH);

}

bool ScrollView::NeedsHorizontalBar() const noexcept{

	if (!m_barsVisible){

		return false;

	}

	// ★ #84（S2）：扣除量取**竖条**厚度——「是否需要横条」取决于视口**宽**，
	//    而视口宽被**竖条**吃掉。本处原本就对，改成显式名字是为了让「轴」在调用点可读。
	const int w0 = GetWidth();
	const int h0 = GetHeight();

	const bool nV1 = m_contentH > h0;
	const bool nH1 = m_contentW > w0;

	const int tW = w0 - (nV1 ? BarFootprint(VerticalBarThickness()) : 0);   // v1.6：条占「厚度 + 内缩」

	return nH1 || (m_contentW > tW);

}

int ScrollView::ViewportWidth() const noexcept{

	// ★ v1.6：条不再贴边 ⇒ 视口要让出**厚度 + 内缩**（只让厚度会让内容最后一列永远压在条底下）
	return GetWidth() - (NeedsVerticalBar() ? BarFootprint(VerticalBarThickness()) : 0);

}

int ScrollView::ViewportHeight() const noexcept{

	// ★ v1.6：同上（内容最后一行）
	// ★ #84（S4）：此处原来扣的是**竖条**厚度——横条厚度被整体忽略（R84-A 的视口面）
	return GetHeight() - (NeedsHorizontalBar() ? BarFootprint(HorizontalBarThickness()) : 0);

}

// ── 内部：布局与同步（**顺序冻结**）──────────────────────────

void ScrollView::ApplyLayout(){

	// ★ #84：两条**各取自身厚度**（原实现共用一个 `t` ⇒ 横条的 thickness 被整体丢弃，R84-A）
	//    ⚠️ 若将来让厚度**依赖视口**（如「条随容器变细」），本处的「常量化」前提失效，
	//       两轮判定的收敛性须重新论证（详设 §3.3）。
	const int tv = VerticalBarThickness();
	const int th = HorizontalBarThickness();

	// ① 条几何（**视口空间**——固定在视口，不受偏移）
	//    ★ v1.6：四边**内缩** `kBarInset`（不贴边、不压外层容器的边框环与圆角）；
	//    垂直条贴右、水平条贴底；交叉区仍不做缩角（记账 L2 不变——两条照旧在角落重叠）
	//    ★ #84：此处**不判可见性**——不可见条仍被排满（可见性只影响绘制与 HitTest，见 C43-5）
	const int s = kBarInset;

	if (m_vBar != nullptr){

		m_vBar->SetSize(tv, (std::max)(0, GetHeight() - s * 2));   // 退化保护：过矮时钳 0
		m_vBar->SetPosition(GetWidth() - tv - s, s);

	}

	if (m_hBar != nullptr){

		m_hBar->SetSize((std::max)(0, GetWidth() - s * 2), th);    // ★ v1.6：同垂直条，四边内缩
		m_hBar->SetPosition(s, GetHeight() - th - s);

	}

	// ② 内容节点几何 = 内容 extent（其子在**内容坐标系**里布局）
	if (m_content != nullptr){

		m_content->SetSize(m_contentW, m_contentH);
		m_content->SetPosition(0, 0);

	}

}

void ScrollView::ClampOffset(){

	// 不变式 C7：任意时刻 0 ≤ offset ≤ maxOffset
	const int maxX = GetMaxOffsetX();
	const int maxY = GetMaxOffsetY();
	m_offsetX       = (std::clamp)(m_offsetX, 0, maxX);
	m_offsetY       = (std::clamp)(m_offsetY, 0, maxY);
	m_targetOffsetX = (std::clamp)(m_targetOffsetX, 0, maxX);
	m_targetOffsetY = (std::clamp)(m_targetOffsetY, 0, maxY);

	if (Window* window = GetWindow()){
		if (m_offsetX == m_targetOffsetX){
			window->GetAnimationManager().Cancel(m_scrollAnimTokenX);
		}
		if (m_offsetY == m_targetOffsetY){
			window->GetAnimationManager().Cancel(m_scrollAnimTokenY);
		}
	}

}

void ScrollView::SyncBars(){

	if (m_vBar != nullptr){

		const bool need = NeedsVerticalBar();

		m_vBar->SetVisible(need);                     // 不可见 ⇒ 不参与 HitTest（既有语义）
		m_vBar->SetRange(m_contentH, ViewportHeight());
		m_vBar->SetOffset(m_offsetY);                 // 外部驱动入口（不回调）

	}

	if (m_hBar != nullptr){

		const bool need = NeedsHorizontalBar();

		m_hBar->SetVisible(need);
		m_hBar->SetRange(m_contentW, ViewportWidth());
		m_hBar->SetOffset(m_offsetX);

	}

}

// ── 尺寸与滚轮 ───────────────────────────────────────────────

void ScrollView::SetSize(int w, int h){

	Widget::SetSize(w, h);   // 基类几何（必须显式调——override 会隐藏基类重载）

	// 顺序冻结（与 SetContentExtent 同一套）
	ApplyLayout();     // ① 条几何 + 可见性 ⇒ 定下 viewport
	ClampOffset();     // ②
	SyncBars();        // ③

	// ★★ Phase 41 契约变更（旧契约「`SetSize` 不发重绘、刷新由调用方负责」已推翻——★ 原句**故意不复述**
	//   靶词：它是本 Phase 的机检对象，拼进去等于让机检自己命中自己；原文全句见需求稿 §1.1.3）：
	//   重绘失效由 `Widget::SetSize` 统一发出（值真变化才发，同值守卫在基类），本 override
	//   只负责三段**复合**副作用——`ApplyLayout` / `ClampOffset` / `SyncBars` 改的是
	//   **滚动条与内容节点**的几何/可见性，不是 `ScrollView` 自身的视口几何。
	//   ⚠️ **旧注释当时为什么看起来是对的**：`SetSize` 确实由 `Layout` 逐帧调用；但
	//   ① 「逐帧重绘」的代价在当前平台层**已经付过了**（无 `BeginPaint` ⇒ region 恒脏）；
	//   ② 结算期（`Layout` 正在写几何）的豁免**不再由本类各自判断**，而由
	//      `Widget::NotifyGeometryChanged` 在 `Arrange` 期间**统一拦下**（既不置脏也不 Invalidate）；
	//   ⇒ 本类没有任何理由再单独拒发一次重绘请求。
	//   ★ 如实记账：本函数内的 `SyncBars` → `ScrollBar::SetRange`（`ScrollBar.cpp:25-32`）仍带
	//   **裸 Invalidate()**（不走统一出口）⇒ 结算期仍会发一次重绘请求，但它不碰 `m_layoutDirty`
	//   ⇒ 不影响 Arrange 计数。

}

void ScrollView::OnMouseWheel(const MouseWheelEvent& event){

	// 与 TextBox.cpp:452 同式（120 = WHEEL_DELTA 基准；高精度滚轮天然支持分数步长）
	// delta > 0 = 远离用户（向上滚）⇒ 内容上移 ⇒ offset 减小
	const int delta = static_cast<int>(static_cast<float>(event.GetDelta()) / 120.0f
	                                   * static_cast<float>(m_step));

	const int targetX = (std::clamp)(m_targetOffsetX, 0, GetMaxOffsetX());
	const int targetY = (std::clamp)(m_targetOffsetY - delta, 0, GetMaxOffsetY());

	AnimateOffsetTo(targetX, targetY);

}

void ScrollView::AnimateOffsetTo(int targetX, int targetY){

	const int cx = (std::clamp)(targetX, 0, GetMaxOffsetX());
	const int cy = (std::clamp)(targetY, 0, GetMaxOffsetY());

	m_targetOffsetX = cx;
	m_targetOffsetY = cy;

	Window* window = GetWindow();
	if (window == nullptr){

		// 无窗口（测试树/构造期）——瞬时到位（保持无头测试即时语义）
		SetContentOffset(cx, cy);
		return;

	}

	AnimationManager& anim = window->GetAnimationManager();

	if (cx == m_offsetX){
		anim.Cancel(m_scrollAnimTokenX);
	}
	else{
		anim.Start(
			m_scrollAnimTokenX,
			static_cast<float>(m_offsetX),
			static_cast<float>(cx),
			std::chrono::milliseconds(kSmoothScrollDurationMs),
			Easing::EaseOut,
			[this](float v){
				const int nextX = (std::clamp)(static_cast<int>(std::lround(v)), 0, GetMaxOffsetX());
				if (nextX != m_offsetX){
					m_offsetX = nextX;
					SyncBars();
				}
			});
	}

	if (cy == m_offsetY){
		anim.Cancel(m_scrollAnimTokenY);
	}
	else{
		anim.Start(
			m_scrollAnimTokenY,
			static_cast<float>(m_offsetY),
			static_cast<float>(cy),
			std::chrono::milliseconds(kSmoothScrollDurationMs),
			Easing::EaseOut,
			[this](float v){
				const int nextY = (std::clamp)(static_cast<int>(std::lround(v)), 0, GetMaxOffsetY());
				if (nextY != m_offsetY){
					m_offsetY = nextY;
					SyncBars();
				}
			});
	}

}

}
