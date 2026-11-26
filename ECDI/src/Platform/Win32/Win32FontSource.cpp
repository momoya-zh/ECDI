#include "Platform/Win32/Win32FontSource.h"

#include "ECDI/Core/String.h"   // UTF8ToWide（family 是 UTF-8）

#include <Windows.h>

#include <cwctype>
#include <set>
#include <string>

namespace ECDI{

namespace{

/// @brief 宽串 → UTF-8（★ 注册表键名/数据是 UTF-16，族名比较需统一到 UTF-8 再比）
std::string WideToUtf8(const wchar_t* wide)
{
	if (!wide || !*wide)
	{
		return {};
	}
	const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
	if (needed <= 1)
	{
		return {};
	}
	std::string out(static_cast<std::size_t>(needed - 1), '\0');
	const int written = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr, nullptr);
	if (written <= 1)
	{
		return {};
	}
	out.resize(static_cast<std::size_t>(written - 1));
	return out;
}

/// @brief UTF-16 → **ANSI（当前代码页）**
/// @details ★★ 为什么是 ANSI 而不是 UTF-8：FreeType 的 Windows 系统接口
///          （`third_party/freetype/builds/windows/ftsystem.c:231`）对 `FT_New_Face`
///          收到的 `char*` 路径执行 **`MultiByteToWideChar(CP_ACP, ...)`**
///          ⇒ 传 UTF-8 会让非 ASCII 路径**解析错误**。
/// @return 窄串；**转换失败（该代码页表达不了）⇒ 空串**
std::string WideToAnsi(const std::wstring& wide)
{
	if (wide.empty())
	{
		return {};
	}

	const int needed = WideCharToMultiByte(CP_ACP, 0, wide.c_str(),
	                                       static_cast<int>(wide.size()),
	                                       nullptr, 0, nullptr, nullptr);
	if (needed <= 0)
	{
		return {};
	}

	std::string out(static_cast<std::size_t>(needed), '\0');
	const int written = WideCharToMultiByte(CP_ACP, 0, wide.c_str(),
	                                        static_cast<int>(wide.size()),
	                                        out.data(), needed, nullptr, nullptr);
	if (written <= 0)
	{
		return {};
	}
	out.resize(static_cast<std::size_t>(written));
	return out;
}

/// @brief 目标是否为**存在的文件**（宽字符路径——探测不受代码页限制）
bool FileExistsWide(const std::wstring& path)
{
	const DWORD attr = GetFileAttributesW(path.c_str());
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

/// @brief 系统字体目录（宽字符）——★ 由 `GetWindowsDirectoryW` 推导，**不硬编码盘符**
std::wstring FontsDirectoryWide()
{
	wchar_t buffer[MAX_PATH]{};
	const UINT length = GetWindowsDirectoryW(buffer, MAX_PATH);
	if (length == 0 || length >= MAX_PATH)
	{
		return {};
	}

	std::wstring dir(buffer, length);
	dir += L"\\Fonts";
	return dir;
}

/// @brief 当前用户字体目录（Windows 10 1809+ per-user fonts：`%LOCALAPPDATA%\Microsoft\Windows\Fonts`）
std::wstring UserFontsDirectoryWide()
{
	wchar_t buffer[MAX_PATH]{};
	const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
	if (length == 0 || length >= MAX_PATH)
	{
		return {};
	}

	std::wstring dir(buffer, length);
	dir += L"\\Microsoft\\Windows\\Fonts";
	return dir;
}

/// @brief 将注册表项中的文件名或绝对路径规范为完整宽路径
std::wstring ResolveFontPathWide(const std::wstring& fileOrPath, const std::wstring& defaultDir)
{
	if (fileOrPath.empty())
	{
		return {};
	}
	const bool isAbsolute =
		(fileOrPath.find(L':') != std::wstring::npos) ||
		(fileOrPath.rfind(L"\\\\", 0) == 0);
	if (isAbsolute)
	{
		return fileOrPath;
	}
	if (defaultDir.empty())
	{
		return {};
	}
	return defaultDir + L"\\" + fileOrPath;
}

}   // namespace

std::string Win32FontSource::DefaultFontFile()
{
	// ★ 优先级（v1.1 对齐 GDI 默认解析）：GDI 空 family + DEFAULT_CHARSET 在中文系统上
	//   实际落到 **SimSun**（探针实测 tmAscent/tmHeight ≈ 0.86em）——控件的框高/内缩都是
	//   按 GDI 观感调的，FontEngine 默认若解析到行盒大 30% 的 MSYH，单行输入的文字会
	//   下偏并被裁剪（GL 实测）。SimSun 同样含 CJK（详设 L2 的意图保持）。
	static const wchar_t* const kCandidates[] = {
		L"simsun.ttc",    // 宋体（= GDI 空 family 的实际解析结果；拉丁 + CJK）
		L"msyh.ttc",      // 微软雅黑（行盒更大——观感差异见上）
		L"segoeui.ttf",   // Segoe UI（纯拉丁兜底）
		L"arial.ttf",     // Arial
	};

	const std::wstring dir = FontsDirectoryWide();
	if (dir.empty())
	{
		return {};
	}

	for (const wchar_t* name : kCandidates)
	{
		const std::wstring candidate = dir + L"\\" + name;
		if (FileExistsWide(candidate))
		{
			return WideToAnsi(candidate);
		}
	}
	return {};
}

std::string Win32FontSource::ResolveFile(const std::string& family) const
{
	if (family.empty())
	{
		return DefaultFontFile();   // ★ 空 = 系统默认
	}

	const std::wstring dir = FontsDirectoryWide();
	if (dir.empty())
	{
		return {};
	}

	// ★ 路径 ①：**family 视作文件名**直查（如 "consola.ttf"）——Phase 26 起的既有行为，
	//   **保留且优先**：既有调用点与 T26-6 ③ 的期望因此逐位不变（条 95⑤）。
	//   先查系统字体目录，再查用户字体目录（HKCU per-user fonts）。
	const std::wstring wideFamily = UTF8ToWide(family);
	if (wideFamily.empty())
	{
		return {};
	}

	const std::wstring candidate = dir + L"\\" + wideFamily;
	if (FileExistsWide(candidate))
	{
		return WideToAnsi(candidate);
	}

	const std::wstring userDir = UserFontsDirectoryWide();
	if (!userDir.empty())
	{
		const std::wstring userCandidate = userDir + L"\\" + wideFamily;
		if (FileExistsWide(userCandidate))
		{
			return WideToAnsi(userCandidate);
		}
	}

	// ★★ 路径 ②：**族名反查**（REQ-09）——GDI 链把同一个串当**族名**用
	//   （`LOGFONTW.lfFaceName`），此前本链只认文件名 ⇒ 写族名时 GDI 命中、GL **静默回退默认 face**。
	//   ⇒ 补上族名维度后，同一个 `Font::family` 才能让两条链落到同一张 face。
	const std::string byFamily = FamilyToFileName(family);
	if (!byFamily.empty())
	{
		const std::wstring resolved = ResolveFontPathWide(UTF8ToWide(byFamily), dir);
		if (FileExistsWide(resolved))
		{
			return WideToAnsi(resolved);
		}
		if (!userDir.empty())
		{
			const std::wstring userResolved = ResolveFontPathWide(UTF8ToWide(byFamily), userDir);
			if (FileExistsWide(userResolved))
			{
				return WideToAnsi(userResolved);
			}
		}
	}

	// ★ 两条路径都不中 ⇒ **空串**，由 FontEngine 回退默认 face + 告警（**不静默降级**——详设 △2）
	return {};
}

void Win32FontSource::ForEachFontRegistryKey(
	const std::function<void(const std::string&, const std::string&)>& onEntry)
{
	// ★ Phase 36 批二（△10）：从 FamilyToFileName 提取的**共享枚举**——注册表
	//   `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`（系统字体）与
	//   `HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`（Windows 10 1809+ 用户字体）。
	const wchar_t* const kKey =
		L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts";
	const HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
	for (HKEY root : roots)
	{
		HKEY key = nullptr;
		if (RegOpenKeyExW(root, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
		{
			continue;
		}
		DWORD index = 0;
		wchar_t nameBuf[512]{};
		BYTE valueBuf[1024]{};
		for (;;)
		{
			DWORD nameLen = 512;
			DWORD valueLen = 1024;
			DWORD type = 0;
			const LONG rc = RegEnumValueW(key, index++, nameBuf, &nameLen, nullptr, &type,
			                              valueBuf, &valueLen);
			if (rc != ERROR_SUCCESS)
			{
				break;
			}
			if (type != REG_SZ)
			{
				continue;
			}
			// ★★ `RegEnumValueW` 的 `REG_SZ` 数据是 **UTF-16**（不是窄串）——按 `wchar_t*` 读再转 UTF-8
			const std::string keyU8 = WideToUtf8(nameBuf);
			const std::string fileU8 = WideToUtf8(reinterpret_cast<const wchar_t*>(valueBuf));
			if (fileU8.empty())
			{
				continue;
			}
			onEntry(keyU8, fileU8);
		}
		RegCloseKey(key);
	}
}


std::string Win32FontSource::FamilyToFileName(const std::string& familyU8)
{
	// ★★ REQ-09 的落点：注册表 `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`
	//   是「(复合)族名 + (TrueType)" → 文件名」的表。本机实测（探针 `t69_family_map.cpp`）：
	//     `Consolas (TrueType)` → `consola.ttf` · `SimSun & NSimSun (TrueType)` → `simsun.ttc`
	//     `Microsoft YaHei & Microsoft YaHei UI (TrueType)` → `msyh.ttc`
	//   ★ **只用注册表、不用 `EnumFontFamiliesExW`**：后者能枚举族名但**拿不到文件名**，
	//     而本类要交回的是**可 `FT_New_Face` 的路径**。
	int bestStrength = 0;
	std::string bestFile;
	bool bestIsRegular = false;
	// ★ 匹配强度：3 = 完全相等 · 2 = `<family> ` 前缀（样式变体）· 1 = `<family> & `（复合族名首项）
	//   ★ **禁止** `find()` 式子串匹配——实测反例：`宋体` 会命中 **`华文宋体`**（另一个字体）。
	// ★ Phase 36 批二（△10）：枚举循环提取为 ForEachFontRegistryKey（新旧两路共用，杜绝双份循环漂移）；
	//   本函数的**匹配 / 常规体优先 / 择优**逻辑逐字保留（T26-6 / T69 回归锚）。
	//   读不到注册表 ⇒ 零条目 ⇒ bestFile 保持空串（= 原早返回语义）。
	ForEachFontRegistryKey([&](const std::string& keyU8, const std::string& fileU8) {
		// 去掉键名的 ` (TrueType)` / ` (OpenType)` 等后缀 ⇒ 得到「(复合)族名」
		std::string base = keyU8;
		const std::size_t suffix = base.find(" (");
		if (suffix != std::string::npos)
		{
			base.erase(suffix);
		}

		int strength = 0;
		if (base == familyU8)
		{
			strength = 3;
		}
		else if (base.compare(0, familyU8.size() + 1, familyU8 + " ") == 0)
		{
			strength = 2;   // `Consolas Bold` / `Segoe UI Light` …（样式变体）
		}
		else if (base.compare(0, familyU8.size() + 3, familyU8 + " & ") == 0)
		{
			strength = 1;   // `SimSun & NSimSun` / `Microsoft YaHei & Microsoft YaHei UI`（复合首项）
		}
		if (strength == 0)
		{
			return;   // lambda 版 continue
		}

		// ★ 常规体优先：请求**纯族名**（`Consolas`）时不得拿到样式变体（`consolab.ttf`）。
		//   ★ 判据 = 对**去掉族名前缀后的余部**判样式词（而不是对整串 `base` 判）——
		//     因为强度 3（`base == family`）的余部为空 ⇒ 天然算常规体；强度 2 的余部才是
		//     ` Bold` / ` Light` 这类样式后缀。⇒ 这同时保证了：
		//       · 请求 `Consolas`      ⇒ 只有 `Consolas`(强度3/常规) 胜出 ⇒ `consola.ttf` ✅
		//       · 请求 `Consolas Bold` ⇒ `Consolas Bold`(强度3/常规) 胜出 ⇒ `consolab.ttf` ✅（**期望行为**）
		std::string stylePart;
		if (base.size() > familyU8.size())
		{
			stylePart = base.substr(familyU8.size());
		}
		const bool isRegular =
			(stylePart.find("Bold") == std::string::npos) &&
			(stylePart.find("Italic") == std::string::npos) &&
			(stylePart.find("Light") == std::string::npos) &&
			(stylePart.find("Semibold") == std::string::npos) &&
			(stylePart.find("Semilight") == std::string::npos) &&
			(stylePart.find("Black") == std::string::npos) &&
			(stylePart.find("Regular") == std::string::npos) &&
			(stylePart.find("Thin") == std::string::npos) &&
			(stylePart.find("Medium") == std::string::npos);

		// 择优：强度高者优先；同强度下常规体优先；再同则**保留先出现者**（注册表顺序稳定）
		const bool better =
			(strength > bestStrength) ||
			(strength == bestStrength && isRegular && !bestIsRegular);
		if (better)
		{
			bestStrength = strength;
			bestFile = fileU8;
			bestIsRegular = isRegular;
		}
	});
	return bestFile;
}

std::vector<FontSourceCandidate> Win32FontSource::ResolveFileCandidates(const std::string& family) const
{
	std::vector<FontSourceCandidate> out;
	if (family.empty())
	{
		return out;
	}
	const std::wstring dir = FontsDirectoryWide();
	if (dir.empty())
	{
		return out;
	}
	const std::wstring wideFamily = UTF8ToWide(family);
	if (wideFamily.empty())
	{
		return out;
	}
	// ① 文件名直查（镜像 legacy ResolveFile 路径①，**候选序首位**——评审 P0-①）。
	//    ★ directFile = true ⇒ FontEngine **豁免族名过滤**：显式文件名（`consola.ttf`）的
	//    face nameID1（'Consolas'）≠ 请求串，无豁免会被过滤误杀回退 SimSun（实施期发现）。
	const std::wstring direct = dir + L"\\" + wideFamily;
	if (FileExistsWide(direct))
	{
		out.push_back({WideToAnsi(direct), 0, true});
	}
	const std::wstring userDir = UserFontsDirectoryWide();
	if (!userDir.empty())
	{
		const std::wstring userDirect = userDir + L"\\" + wideFamily;
		if (FileExistsWide(userDirect))
		{
			out.push_back({WideToAnsi(userDirect), 0, true});
		}
	}
	// ② 注册表逐项：键名剥后缀 → ` & ` 拆项 → **每一项**独立判
	//    「== family（完全相等）/ family+␣ 前缀（样式变体）」→ 命中项产出候选。
	//    ★ 档位**不在此判定**（face 自身 OS/2.usWeightClass 提供——样式词映射表废除）；
	//    复合键第二项由此自然可达（`Microsoft YaHei UI` = 第二项完全相等）。
	ForEachFontRegistryKey([&](const std::string& keyU8, const std::string& fileU8) {
		std::string base = keyU8;
		const std::size_t suffix = base.find(" (");
		if (suffix != std::string::npos)
		{
			base.erase(suffix);
		}
		std::size_t pos = 0;
		int itemIndex = 0;
		int hint = -1;
		for (;;)
		{
			const std::size_t amp = base.find(" & ", pos);
			const std::string item =
				base.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
			if (hint < 0 &&
			    (item == family || item.compare(0, family.size() + 1, family + " ") == 0))
			{
				hint = itemIndex;
			}
			if (amp == std::string::npos)
			{
				break;
			}
			pos = amp + 3;
			++itemIndex;
		}
		if (hint < 0)
		{
			return;   // 本键无命中项
		}
		const std::wstring wideFile = UTF8ToWide(fileU8);
		std::wstring resolved = ResolveFontPathWide(wideFile, dir);
		if (!FileExistsWide(resolved) && !userDir.empty())
		{
			resolved = ResolveFontPathWide(wideFile, userDir);
		}
		if (!FileExistsWide(resolved))
		{
			return;   // 注册表有但文件不在（镜像 legacy 的存在性检查）
		}
		out.push_back({WideToAnsi(resolved), hint, false});
	});
	return out;
}

std::vector<std::string> Win32FontSource::EnumerateInstalledFiles() const
{
	const std::wstring dir = FontsDirectoryWide();
	const std::wstring userDir = UserFontsDirectoryWide();
	std::vector<std::string> out;
	std::set<std::wstring> seenWideLower;
	ForEachFontRegistryKey([&](const std::string& /*keyU8*/, const std::string& fileU8) {
		const std::wstring wideFile = UTF8ToWide(fileU8);
		if (wideFile.empty())
		{
			return;
		}
		std::wstring resolved = ResolveFontPathWide(wideFile, dir);
		if (!FileExistsWide(resolved) && !userDir.empty())
		{
			resolved = ResolveFontPathWide(wideFile, userDir);
		}
		if (!FileExistsWide(resolved))
		{
			return;
		}
		std::wstring keyLower = resolved;
		for (wchar_t& ch : keyLower)
		{
			ch = static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(ch)));
		}
		if (!seenWideLower.emplace(std::move(keyLower)).second)
		{
			return;
		}
		std::string ansi = WideToAnsi(resolved);
		if (!ansi.empty())
		{
			out.push_back(std::move(ansi));
		}
	});
	return out;
}

std::vector<std::string> Win32FontSource::FallbackFontFiles() const
{
	// 按优先级提供系统回退字体（CJK → 符号 → 通用拉丁），对齐 GDI FontLink 的常见混排体验
	static const wchar_t* const kFallbacks[] = {
		L"msyh.ttc",      // 微软雅黑（现代 CJK + 拉丁 + 常用标点）
		L"simsun.ttc",    // 宋体（广覆 CJK）
		L"seguisym.ttf",  // Segoe UI Symbol（箭头、勾选 ✔、几何与 UI 符号）
		L"segoeui.ttf",   // Segoe UI（拉丁扩展/西里尔/希腊）
		L"arial.ttf",     // Arial（通用兜底）
	};

	const std::wstring dir = FontsDirectoryWide();
	if (dir.empty())
	{
		return {};
	}

	std::vector<std::string> out;
	out.reserve(sizeof(kFallbacks) / sizeof(kFallbacks[0]));
	for (const wchar_t* name : kFallbacks)
	{
		const std::wstring candidate = dir + L"\\" + name;
		if (FileExistsWide(candidate))
		{
			std::string ansi = WideToAnsi(candidate);
			if (!ansi.empty())
			{
				out.push_back(std::move(ansi));
			}
		}
	}
	return out;
}

}
