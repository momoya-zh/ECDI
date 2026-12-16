#pragma once

// ECDI 聚合公共头（Phase 51：开箱即用入口，零 <Windows.h> 依赖）

// Core
#include "ECDI/Core/Color.h"
#include "ECDI/Core/CursorShape.h"
#include "ECDI/Core/Font.h"
#include "ECDI/Core/Image.h"
#include "ECDI/Core/Path.h"
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Rect.h"
#include "ECDI/Core/Size.h"
#include "ECDI/Core/TextAlignment.h"
#include "ECDI/Core/VerticalAlignment.h"
#include "ECDI/Core/version.h"

// Application & Window
#include "ECDI/Application/Application.h"
#include "ECDI/Application/TrayIcon.h"
#include "ECDI/Window/CaptionBar.h"
#include "ECDI/Window/ChromeMode.h"
#include "ECDI/Window/OverlayTypes.h"
#include "ECDI/Window/Window.h"
#include "ECDI/Window/WindowBackdrop.h"
#include "ECDI/Window/WindowLayer.h"
#include "ECDI/Window/WindowState.h"

// Layout
#include "ECDI/Layout/GridLayout.h"
#include "ECDI/Layout/HorizontalLayout.h"
#include "ECDI/Layout/Layout.h"
#include "ECDI/Layout/ListLayout.h"
#include "ECDI/Layout/VerticalLayout.h"

// Widget
#include "ECDI/Widget/Button.h"
#include "ECDI/Widget/CheckBox.h"
#include "ECDI/Widget/CollapsiblePanel.h"
#include "ECDI/Widget/Label.h"
#include "ECDI/Widget/Panel.h"
#include "ECDI/Widget/ProgressBar.h"
#include "ECDI/Widget/Radio.h"
#include "ECDI/Widget/RingProgressBar.h"
#include "ECDI/Widget/ScrollBar.h"
#include "ECDI/Widget/ScrollView.h"
#include "ECDI/Widget/TextBox.h"
#include "ECDI/Widget/TextInputTarget.h"
#include "ECDI/Widget/TextSpan.h"
#include "ECDI/Widget/TextWidget.h"
#include "ECDI/Widget/Widget.h"

// Theme / Decode / Render
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Decode/ImageDecoder.h"
#include "ECDI/Render/BackendFactory.h"
