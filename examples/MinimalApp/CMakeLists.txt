cmake_minimum_required(VERSION 3.20)
project(MinimalApp LANGUAGES CXX)

# Phase 10 库化烟雾测试（外部消费者验收）——★ 2026-09-30 起亦随主树构建（双路径）；
# Phase 51：通过 ecdi_configure_gui_app(MinimalApp) 直接使用标准 int main()，零 <Windows.h> / wWinMain。
find_package(ECDI 0.1.0 CONFIG QUIET)

add_executable(MinimalApp main.cpp)
if(NOT ECDI_FOUND)
    target_link_libraries(MinimalApp PRIVATE ECDI)
else()
    target_link_libraries(MinimalApp PRIVATE ECDI::ECDI)
endif()

ecdi_configure_gui_app(MinimalApp)
