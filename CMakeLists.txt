cmake_minimum_required(VERSION 3.20)
# ★ Phase 26：加入 **C** 语言——vendor 的 FreeType 是 C 源码（独立静态库目标 freetype）
project(ECDI VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Choose the type of build." FORCE)
endif()

# ═══════════════════════════════════════════════════════════════════════════
# _DEBUG 语义对齐（Phase 14 A2 收口，2026-09-17）
#   框架断言层以 _DEBUG 为唯一开关（Core/ECDIAssert.h:22——未定义时 FRAMEWORK_ASSERT
#   整体展开为 ((void)0)，即断言层变死代码）。四工具链的 _DEBUG 来源实测：
#     · MSVC (cl.exe)             → /MDd 隐含
#     · clang-cl                  → /MDd 隐含
#     · clang（MSVC ABI 目标）      → CMake 的 MSVC 模拟注入 -D_DEBUG -D_DLL -D_MT
#     · MinGW (g++)               → **无**（GNU ABI，CMake 不做 MSVC 模拟）⇒ 断言被编译掉
#   故只补「非 MSVC 模拟」的工具链，且仅 Debug 配置（Release 不需要断言）。
#   判据：skill 条 35 / 条 50（断言启用三层取证——二进制层 7 条条件串命中率）。
# ═══════════════════════════════════════════════════════════════════════════

if(NOT MSVC AND NOT CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    add_compile_definitions($<$<CONFIG:Debug>:_DEBUG>)
endif()

# ═══════════════════════════════════════════════════════════════════════════
# 2026-09-03 拆库（demo 独立 examples/ModelProbe/）/ 2026-09-05 库化实施（Phase 10 详设 v1.1）：
#   ECDI        = 框架静态库（include/ECDI = 94 Public 头；9 个 Internal 实现头已下沉
#                 ECDI/src 与同名 cpp 同目录——include/ 内零 Windows.h / 零下沉头引用）
#   modelprobe  = 应用（add_subdirectory(examples/ModelProbe)——链接 ECDI）
#   ecdi_public_header_test = Public Header 自包含测试（每头一 TU，EXCLUDE_FROM_ALL——
#                 --target ecdi_public_header_test 按需验证 94 头独立可编译）
# 依赖方向单向律：src → include/ECDI 允许；include/ECDI → src / Windows.h 禁止
# ═══════════════════════════════════════════════════════════════════════════

# ═══════════════════════════════════════════════════════════════════════════
# Phase 26：FreeType（vendor 进仓库的第三方——独立静态库目标）
#   ★ 只 vendor 需要的能力：字形栅格化 + hinting（判据见条 95⑧；
#     快照事实见 third_party/freetype/README.ecdi.md）
#   ★ PRIVATE 链接 ⇒ FreeType 头**不进公共 API**（include/ECDI/** 零 ft2build.h——详设盯防①）
#   ★ src/tools/ 未 vendor（实测含 4 个自带 main() 的独立工具程序）
#   ★ 源文件列表在 sources.ecdi.cmake（**显式 TU 列表**）——
#     ★★ **不能用 GLOB**：FreeType 的 210 个 .c 里 **165 个是「被其他 .c include」**的
#     （如 ftzopen.c 由 ftlzw.c include），**不是独立 TU**，GLOB 逐个编译必失败（已实测）。
# ═══════════════════════════════════════════════════════════════════════════
include("${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/sources.ecdi.cmake")

# ★ OBJECT 库（不是 STATIC）——让 FreeType 的 obj **并入 ECDI.a**：
#   STATIC 目标 + PRIVATE 链接会撞 `install(EXPORT)` 的「依赖不在 export set」检查
#   （静态库的 PRIVATE 依赖仍是 link 接口）；obj 合并后消费者只看到 ECDI.a，无外部依赖。
add_library(freetype OBJECT ${FREETYPE_SOURCES})
# ★ PRIVATE 即可：OBJECT 库**不向消费者传播** include 目录（`$<TARGET_OBJECTS>` 只合并 obj）
#   ⇒ ECDI 需要 FreeType 头时**自己显式加**（见下方 ECDI 的 PRIVATE include）——这正好也
#      保证了「FreeType 不进公共 API」：ECDI 是 PRIVATE，消费者拿不到。
target_include_directories(freetype PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/include"
)
target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY)

# ★ MSVC 系（cl.exe / clang-cl / clang 的 `SIMULATE_ID=MSVC` 前端变体——三条链实测）
#   都走 **MSVC UCRT 头** ⇒ FreeType 的 ft_getenv / ft_strcpy / ft_strncpy / ft_strcat
#   会展开为 getenv / strcpy / strncpy / strcat 并触发 `_CRT_INSECURE_DEPRECATE`
#   （C4996 族；实测 ftinit.c / ftrfork.c / sfdriver.c 共 6 处告警）。
#   ★ 上游零改动（跟版义务最轻）⇒ 在**构建层**关掉——这正是告警文本自身推荐的做法。
#   （GNU 系 MinGW 不走 MSVC 头、不产生该告警，无需此宏。）
if(MSVC OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_definitions(freetype PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(MSVC)
    # FreeType 源码含非 ASCII（实测 15 个文件）且无 BOM ⇒ MSVC 默认按 CP936 读会刷 C4819。
    # 用 /utf-8 显式声明源编码（与 ECDI 目标既有做法同款）；★ 不给上游文件加 BOM——保持零改动。
    target_compile_options(freetype PRIVATE /utf-8)
endif()

# 框架库源（CONFIGURE_DEPENDS：新增 .cpp 自动重新 configure）
file(GLOB_RECURSE FRAMEWORK_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/src/*.cpp"
)
list(FILTER FRAMEWORK_SOURCES EXCLUDE REGEX "/Tests/")   # 测试不在库内（★ 原「/Demo/」随 2026-09-30 删除 Showcase 一并移除）

# Phase 26：`$<TARGET_OBJECTS:freetype>` = 把 FreeType 的 obj 并入 ECDI.a（见上文 OBJECT 库注释）
add_library(ECDI STATIC ${FRAMEWORK_SOURCES} $<TARGET_OBJECTS:freetype>)

target_include_directories(ECDI
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include>"   # Public 头（构建树内绝对路径）
        "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>"              # 生成头（version.h）
        "$<INSTALL_INTERFACE:include>"                                  # 安装后相对 <prefix>/include
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/src"                          # Internal 头（下沉后 src 内模块相对 include）
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/include"      # ★ Phase 26：FontEngine.cpp 用（PRIVATE ⇒ 公共头拿不到 FreeType）
)

target_compile_features(ECDI PUBLIC cxx_std_20)

# 宽字符构建：库内代码用 *W API 需 UNICODE/_UNICODE（编译期宏——仅库自身，头无 Win32 依赖故 PRIVATE）
target_compile_definitions(ECDI PRIVATE UNICODE _UNICODE)

if(MSVC)
    target_compile_options(ECDI PRIVATE /utf-8)   # UTF-8 源码/字面量（GCC/MinGW 默认 UTF-8 无需）
endif()

if(WIN32)
    # Existing Win32 / rendering dependencies
    # msimg32：Phase 8 AlphaBlend（DrawImage 的 AC_SRC_ALPHA 混合）
    target_link_libraries(ECDI PUBLIC user32 imm32 msimg32)
    # Phase 11 image decoding dependencies（WIC/COM——组内以实际符号收敛，linker 验证收尾）
    target_link_libraries(ECDI PUBLIC windowscodecs ole32 shlwapi)
    # Phase 12 WindowChrome dependencies（R6 DWM——静态库模型下 PUBLIC 传播；
    # 未来切换 SHARED 模型时重新评估传播属性）
    target_link_libraries(ECDI PUBLIC dwmapi)
    # Phase 14 tray-and-drop dependencies（Shell_NotifyIconW / DragAcceptFiles 族——
    # 唯一归属 shell32；PUBLIC 传播同上）
    target_link_libraries(ECDI PUBLIC shell32)
    # Phase 26 批三 GL 后端依赖（GLRenderer / WGL——唯一归属 opengl32；
    # PUBLIC 沿既有系统库惯例——公共头零 GL（盯防②），收紧为 PRIVATE 亦安全，登记开放项 O4）
    target_link_libraries(ECDI PUBLIC opengl32)
    # gdi32：GDI 后端本体（TextOutW / SaveDC 族）+ WGL 像素格式与交换缓冲
    # （ChoosePixelFormat / SetPixelFormat / DescribePixelFormat / SwapBuffers 均属 gdi32，
    # 非 opengl32）。★ 2026-10-25 消费者评审抓出：此前靠 MSVC/MinGW 工具链**默认库集合**
    # 兜底（CMAKE_CXX_STANDARD_LIBRARIES / cl 默认集均含 gdi32）——树内与默认 find_package
    # 消费者皆不暴露；裸 cl 或裁掉默认库的消费者缺 27 符号。显式声明 = 导出自洽。
    target_link_libraries(ECDI PUBLIC gdi32)
    # advapi32：#69 Win32FontSource 字体注册表读（RegOpenKeyExW / RegEnumValueW / RegCloseKey）。
    # ★ 同上（2026-10-25）：默认 CMake 消费者被 standard libs 兜住不暴露；裸 cl 恰缺这 3 符号。
    target_link_libraries(ECDI PUBLIC advapi32)
endif()

# ── R5：version.h 生成（三宏——configure 注入 SemVer）──
set(ECDI_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(ECDI_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(ECDI_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(GENERATED_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include/ECDI/Core/version.h.in"
    "${GENERATED_INCLUDE_DIR}/ECDI/Core/version.h"
    @ONLY
)

# ── R7：Public Header 自包含测试（每头一 TU——独立编译验证）──
file(GLOB_RECURSE PUBLIC_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include/ECDI/*.h"
)
set(PUBLIC_HEADER_TEST_TUS "")
foreach(h ${PUBLIC_HEADERS})
    file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include" "${h}")
    string(REPLACE "/" "_" tu "${rel}")
    set(tu "${CMAKE_CURRENT_BINARY_DIR}/selfcontain/${tu}.cpp")
    # ⚠️ 生成 TU 需要一个符号「避免空 TU」——**必须 static**（内部链接）：否则 92 个 TU
    # 各定义一个同名**外部**符号 ⇒ 静态库内 92 份重复定义 ⇒ 每次构建刷 91 条 LNK4006（2026-09-18 修正）
    file(GENERATE OUTPUT "${tu}" CONTENT "#include \"${rel}\"\r\nstatic int avoid_empty_tu = 0;\r\n")
    list(APPEND PUBLIC_HEADER_TEST_TUS "${tu}")
endforeach()
add_library(ecdi_public_header_test STATIC EXCLUDE_FROM_ALL ${PUBLIC_HEADER_TEST_TUS})
target_link_libraries(ecdi_public_header_test PRIVATE ECDI)

# ── 测试运行入口（Phase 10 挂账兑现——console exe，CLion 直接跑；退出码 = 失败数）──
file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/src/Tests/*.cpp"
)
# ModelProbeTests 断言 ModelProbePage 行为 → 需链接 demo 实现（examples 内，非框架）
list(APPEND TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/examples/ModelProbe/ModelProbe.cpp")
# DesktopNestTests 断言 DesktopNestApp/BoxView/BoxModel 行为 → 同款链接 demo 实现（5 源；
# main.cpp 不入：wWinMain 与测试入口冲突——test_main.cpp 先例）
list(APPEND TEST_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest/BoxModel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest/MemberListPopup.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest/BoxView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest/BoxWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest/DesktopNest.cpp"
)
add_executable(ecdi_tests ${TEST_SOURCES})
target_include_directories(ecdi_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include"            # ECDI 公共头
    "${CMAKE_BINARY_DIR}/generated"                       # version.h
    "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/src"                # 下沉头（RecordingBackend 等）
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/ModelProbe"     # ModelProbe.h
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/DesktopNest"    # DesktopNest 头（BoxModel.h 等）
)
target_link_libraries(ecdi_tests PRIVATE ECDI)
target_compile_definitions(ecdi_tests PRIVATE UNICODE _UNICODE)
if(MSVC)
    target_compile_options(ecdi_tests PRIVATE /utf-8)
endif()
if(MINGW)
    # ★ 与 examples 三目标同款（modelprobe/visualtest/MinimalApp）——静态链接 MinGW 运行时。
    #   不加的话 ecdi_tests.exe 动态依赖 libstdc++-6.dll / libgcc_s_seh-1.dll，而 Windows
    #   DLL 搜索序可能命中 PATH 里**别的** mingw64（实测：Git Bash 的 /mingw64/bin 在
    #   GCC 16.1 工具链之前 ⇒ GCC 13 系 libstdc++ 被加载 ⇒ 启动即 segfault——非代码缺陷）。
    #   本仓库其余 exe 早已静态化，唯 ecdi_tests 漏配；CLion 直接 Run 亦受益（零环境配置）。
    target_link_options(ecdi_tests PRIVATE -static)
endif()

# ── R4：install/export（外部消费唯一正规入口）──
include(GNUInstallDirs)   # share/licenses 按平台约定（Windows 下同样是 <prefix>/share）
install(TARGETS ECDI EXPORT ECDITargets ARCHIVE DESTINATION lib)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/ECDI/include/ECDI"
        DESTINATION include)                                  # 目录即 API 边界（新增 Public 头零维护）
# ⚠️ 生成头 version.h 不在源 include 树——单独 FILES 安装（DIRECTORY 不覆盖生成物）
install(FILES "${GENERATED_INCLUDE_DIR}/ECDI/Core/version.h"
        DESTINATION include/ECDI/Core)
install(EXPORT ECDITargets NAMESPACE ECDI:: DESTINATION lib/cmake/ECDI)
install(FILES "${CMAKE_BINARY_DIR}/cmake/ECDIConfig.cmake"
              "${CMAKE_BINARY_DIR}/ECDIConfigVersion.cmake"
              "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ECDIGuiApp.cmake"
        DESTINATION lib/cmake/ECDI)

# ★ 许可随安装前缀分发（合规）
#   触发条件：FreeType 的目标码经 OBJECT 合并进了 ECDI 静态库（见上文 add_library）
#   ⇒ `cmake --install` 出来的前缀**本身就是二进制分发**，声明不能只留在源码仓。
#   FTL §2 二进制项要求分发文档含 based-in-part 声明；ECDI 的 MIT 也要求声明随副本。
#   布局（与 docs/usage.md §14.1 一致）：
#     share/licenses/ECDI/{LICENSE, NOTICE.md}
#     share/licenses/ECDI/FreeType/{LICENSE.TXT, FTL.TXT, GPLv2.TXT}
#   ★ 为什么不是只装 FTL.TXT：FreeType 的 LICENSE.TXT 正文引用 docs/FTL.TXT 与
#     docs/GPLv2.TXT，缺任一份即引用断链——与 Phase 26 vendor 时修过的缺口同型
#     （详设 §11.3「以正文引用逐一对账」）。
set(ECDI_LICENSE_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/LICENSE.TXT"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/docs/FTL.TXT"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/docs/GPLv2.TXT"
)
foreach(_license IN LISTS ECDI_LICENSE_FILES)
    if(NOT EXISTS "${_license}")
        message(FATAL_ERROR
            "Missing license file required for binary distribution: ${_license}. "
            "Binary redistribution of ECDI embeds FreeType (FTL) -- see docs/usage.md §14.")
    endif()
endforeach()

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.md"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/ECDI")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/LICENSE.TXT"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/docs/FTL.TXT"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/docs/GPLv2.TXT"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/ECDI/FreeType")

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_BINARY_DIR}/ECDIConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY ExactVersion)                               # 0.x：0.2.0 可破坏 API——不容忍自动升级
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ECDIConfig.cmake.in"
    "${CMAKE_BINARY_DIR}/cmake/ECDIConfig.cmake"
    INSTALL_DESTINATION lib/cmake/ECDI)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/ECDIGuiApp.cmake")

# ── 应用（ModelProbe——第一个 example：链接 ECDI + 自有资源）──
add_subdirectory(examples/ModelProbe)

# ── 视觉验收 GUI（Phase 11——解码图 vs 期望图并排人工核）──
add_subdirectory(examples/VisualTest)

# ── 最小消费者（Phase 10 库化烟雾测试——in-tree / 外部消费者双路径见其 CMakeLists）──
add_subdirectory(examples/MinimalApp)

# ── DesktopNest（M1 观感里程碑——桌面整理器应用；需求 K7 目标名 desktopnest）──
add_subdirectory(examples/DesktopNest)
