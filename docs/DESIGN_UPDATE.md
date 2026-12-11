# SuperCompare 更新与分发方案（检查更新 · 界面热更新）

| | |
|---|---|
| 版本 | 0.1（方案稿，未实现） |
| 日期 | 2026-12-10 |
| 状态 | **待评审**——只回答"能不能做、怎么做、多大代价"，不含代码改动 |
| 作者 | 江忠毅 |
| 上级文档 | [DESIGN.md](DESIGN.md) |

---

## 0. 一句话结论

**能做，但不是现在这个形态**。今天"界面"不是一个可以单独替换的东西：它是编译进
`SuperCompare.exe` 的 C++ 代码，连 QSS 和图标都是用 `qt_add_resources` 打进可执行文件的。
所以要先做一次**内核 / 界面分层**，之后才能实现你要的效果：

> 点「检查更新」→ 发现界面更新 → 点「立即更新」→ 只下载 **1.5–3 MB** 的界面包 →
> 内核（exe、Qt 运行时、第三方库）一个字节都不动 → 重启一次即可用上新界面，
> 用户不换包、不重装。

推荐路线是 **B（数据包）打底 + C（界面模块）为主干 + A（整包增量）兜底**，见 §3、§4。

| 层 | 内容 | 体积（当前实测） | 更新频率 | 更新方式 |
|---|---|---|---|---|
| **内核** | 引导器 `SuperCompare.exe`、Qt 运行时、`supercompare-cli.exe`（引擎静态链接在其中） | 完整安装约 63 MB（Qt 运行时独占 ≈ 52 MB） | 低（季度级） | 完整包 / 整包增量 |
| **界面模块** | `supercompare_ui.dll`（Qt Widgets 代码 + 静态链接的引擎） | 4.4 MB → zip **1.26 MB** | 高（每次 UI/引擎迭代） | 独立下载、独立版本 |
| **界面数据包** | QSS、颜色令牌、图标、翻译、法律文本、帮助文案 | < 200 KB | 随时（含文案/换肤） | **可无重启** |

---

## 1. 现状核对（用代码说话）

| 事实 | 证据 | 对更新的影响 |
|---|---|---|
| C++20 + CMake 3.24 + Ninja | [CMakeLists.txt](../CMakeLists.txt) | 无运行时脚本层 |
| Qt 6.8.3，MinGW 13.1，**动态链接** | `build/CMakeCache.txt`：`D:/Qt/6.8.3/mingw_64`、`g++.exe` | 可行：Qt 已是独立 DLL，界面与内核天然可分 |
| UI = **Qt Widgets，编译进 exe** | [src/ui/CMakeLists.txt](../src/ui/CMakeLists.txt) `qt_add_executable(supercompare-ui ...)` | ❌ 界面即代码，改布局/控件必须换二进制 |
| QSS 是 **C++ 原生字符串常量** | [theme.cpp:210](../src/ui/src/theme.cpp#L210) `styleSheetTemplate()` | ❌ 换肤必须重编译 |
| 图标、法律文本 **编译进 exe** | [src/ui/CMakeLists.txt:42-63](../src/ui/CMakeLists.txt#L42-L63) 两处 `qt_add_resources` | ❌ 磁盘上没有可替换的文件 |
| 核心库 `supercompare_core` 是 **STATIC**，零 Qt | [src/core/CMakeLists.txt:1](../src/core/CMakeLists.txt#L1) | 今天 UI 与 core 在同一进程同一二进制 |
| **无网络代码** | `src/` 中无 `QNetwork*` | 更新器从零写；`Qt6Network.dll` 已在 `dist/` 中 |
| **无更新器、无安装包** | 无 `src/updater/`、无 `scripts/package.ps1`；`dist/` 是 windeployqt 手工产物，被 `.gitignore` 忽略 | 更新器、安装目录约定、签名、CI 打包都要新建 |
| 版本号有**两套且已不一致** | [CMakeLists.txt:4](../CMakeLists.txt#L4) `0.15.0`、[version.hpp:9](../src/core/include/supercompare/version.hpp#L9) `0.15.0`、[main.cpp:14](../src/ui/src/main.cpp#L14) 硬编码 `"0.15"` | 更新器需要单一版本来源，必须先修 |
| 分发体积 **67.6 MB / 55 个文件** | `dist/SuperCompare` 实测 | Qt 占 78%，界面层只占 6%——这是"界面包很小"的物理依据 |

体积明细（MB）：

| 文件 | MB | 层 |
|---|---:|---|
| `opengl32sw.dll` | 19.68 | 内核（可裁剪） |
| `Qt6Gui.dll` | 10.53 | 内核 |
| `Qt6Widgets.dll` | 6.70 | 内核 |
| `Qt6Core.dll` | 6.66 | 内核 |
| `D3Dcompiler_47.dll` | 3.98 | 内核 |
| `libstdc++-6.dll` | 2.14 | 内核 |
| `Qt6Network.dll` | 1.92 | 内核（更新器要用） |
| `qwindows.dll` + 其他插件 | ≈ 3.0 | 内核 |
| **`SuperCompare.exe`** | **4.23** | 内核（引导器） |
| **`supercompare-cli.exe`** | **3.18** | 内核 |
| 其他（图标、翻译、样式） | ≈ 1.0 | 内核 |

> 结论：**界面层（UI 代码）只占整包的 6%**。把界面拆出来单独发版，天然就是"小包"，
> 不需要为了省流量去做复杂的事——这就是本方案的主要收益来源。

---

## 2. 为什么"现在"做不到

### 2.1 Widgets 界面是代码，不是数据

Qt Widgets 的窗口、布局、事件、快捷键都是编译后的机器码。**不存在"只替换界面源码文本"的
热更新**；能热替换的只有数据：样式表、颜色、图标、字体、翻译、文案。真要做到"改布局不改内核"，
界面必须变成**独立二进制模块**（DLL），由内核在启动时加载。

### 2.2 资源被编译进 exe

`: /app/appicon.png`、`:/legal/LICENSE` 等全部来自 `qt_add_resources`。这意味着连换图标、换
许可证文本都要重新链接。这是低成本就能改的（见 §4.4）。

### 2.3 没有"可更新"的前提设施

更新器要落地，至少需要：确定的安装根目录、版本单一来源、签名密钥、产物打包与 CI、回滚机制。
这些当前全部为零（M4b 安装包还没做）。

---

## 3. 三条可行路线

| 维度 | **A. 整包增量** | **B. 界面数据包** | **C. 内核/界面分层** |
|---|---|---|---|
| 做法 | bsdiff/zstd 补丁整个安装目录 | QSS/令牌/图标/翻译/法律文本外置成 `ui-pack` | 界面编译成 `supercompare_ui.dll`，内核启动时加载 |
| 用户下载量 | 2–8 MB（需实测） | **< 200 KB** | **1.5–3 MB** |
| 能改什么 | 一切（等价于换包） | 外观、配色、图标、语言、文案、帮助、法律文本 | **布局、交互、新界面、新功能入口** |
| 内核是否不动 | ❌ 仍替换文件 | ✅ 完全不动 | ✅ 完全不动 |
| 是否要重启 | 要 | 可不要（QSS 可运行时重载） | 要（DLL 被占用，Windows 不能替换已加载模块） |
| 架构改动 | 无 | 小 | 中（拆目标、导出宏、插件接口、构建链） |
| 工作量 | 3–5 人日 | **2–3 人日** | **8–12 人日**（含测试） |
| 风险 | 低 | 低 | 中：ABI/工具链耦合、Windows 文件锁、回滚 |
| 适合 | 内核升级 | 常态化换肤/文案/翻译 | **主方案** |

**推荐组合：B 立刻做（拿收益、验证通道）→ C 作为正式方案（实现"界面独立发版"）→ A 作为内核升级通道（M4b 安装包顺带做）。**

### 3.1 明确不推荐的两条路

| 方案 | 否决理由 |
|---|---|
| 全量迁 **QML**，靠 `.qml` 文本热更新 | 现有 90% UI（表格模型、自绘 diff、对话框）要重写；QML 运行时再 +15–20 MB；与 [ADR-001](DESIGN.md#L70) 冲突。**为了热更新重写整个 UI，不划算。** |
| **WebView / QWebEngine** 外壳 | +150 MB 运行时，且核心价值（逐字符高亮、双栏像素对齐、虚拟化大表）全部落到 JS 层重做。 |

> 这两个方案确实能让"界面即数据"，但代价是把现在的技术栈推倒重来。本方案选择在**不换技术栈**的前提下
> 拿到 90% 的收益。

### 3.2 改了功能，是不是必须重新装包？

**不是。** 但答案取决于功能落在哪一层。用本项目最近的 15 个版本回测一遍：

| 版本 | 改动 | 落点 | 分层后的更新方式 |
|---|---|---|---|
| 0.16.0 | 浅色主题 + 主题菜单 | 界面（QSS 外置后主要是**数据**） | 数据包，可无重启 |
| 0.15.0 | 详细对比改页签 | 界面 | 界面包 1.6 MB |
| 0.14.1 | 滚动联动修复 | 界面 | 界面包 |
| 0.14.0 | 历史对比侧栏 | 界面 | 界面包 |
| 0.13.0 | 资源管理器式选择器 | 界面 | 界面包 |
| 0.12.0 | 工具栏合并 | 界面 | 界面包 |
| 0.11.0 | 控件上移到顶部 | 界面 | 界面包 |
| 0.10.0 | 应用图标 | **数据包** | 数据包，可无重启 |
| 0.9.1 | GUI 子系统修复（链接属性） | **内核**（引导器） | 内核包 |
| 0.9.0 | 直接对比两个文件 | 界面 | 界面包 |
| 0.8.0 | `.xls` 读取器 | **引擎**（静态链接在界面模块里） | 界面包 |
| 0.7.0 | 快捷键 + 关于（法律文本） | 界面 + 数据包 | 界面包 |
| 0.6.0 | 拖放对比 | 界面 | 界面包 |
| 0.5.0 | 开始页 + recent.json | 界面 | 界面包 |
| 0.4.0 | 表格对比视图 | **引擎**（读取/对齐/单元格 diff）+ 界面 | 界面包 |

**结论：15 个版本里 14 个只动界面包**——如果当时就有分层，用户每次只下 1.26 MB，而不是 67 MB。

**必然要动内核的清单**（除此之外都不必）：

- 引导器本身：参数解析、模块查找规则、更新器逻辑；
- Qt 版本升级、编译器/工具链升级；
- 安装布局或打包方式的改变、签名公钥轮换；
- CLI 新参数（`supercompare-cli.exe` 属于内核）。

> 引擎改动（新的 `.ods` 解析、diff 性能优化）走**界面包**，因为引擎静态链接在界面模块里
> （§4.1 的取舍）。这反而让用户更省流量：1.26 MB 就能拿到引擎修复。

**"内核更新"也不等于"重新安装"**：不卸载、不清数据（`QSettings`、`recent.json` 原样保留）、
不提权、不弹 UAC。差别只在于下载量：整包 48–63 MB；做了 P4 增量后约 2–8 MB。实现上，
内核文件在运行期被占用，需要"更新助手在进程退出后替换文件再拉起"（Squirrel 那一类做法）——
体验仍是点一次、自动重启；只有**第一次安装**才需要安装器。

**想让更多功能走小包，有三个设计杠杆**：

1. **`kernel_api` 一次做宽**：扫描、读取、diff、同步、导出、设置全部提前暴露，界面只做展示与
   交互——新增界面功能就不用碰内核。
2. **把"不耗算力"的逻辑放界面层**：会话、快捷键表、菜单、导出格式化、i18n。
   今天的 `SessionStore`、`ShortcutsDialog` 已经在 UI 层，方向是对的。
3. **让界面数据驱动**：菜单项、快捷键表、工具栏、对比模式列表读 `ui-pack/*.json`，
   加一个入口或一项设置就不用改代码。

**做不到"所有功能都不用换内核"**：引擎改动本质就是二进制改动，要把它变成数据只能引入脚本层或
QML 重写（§3.1 已否决）；而且内核越小，界面越依赖它的接口，冻结接口后"新能力"必然受限。
这是一个刻意的取舍：**高频的 80% 走 1.6 MB，低频的 20% 走内核包**。

---

## 4. 推荐架构（C，界面模块化）

### 4.1 分层与启动流程（已实现）

```
%LOCALAPPDATA%\Programs\SuperCompare\            ← 安装根（per-user，免管理员）
├─ SuperCompare.exe                              ← 内核：引导器（参数、QApplication、选模块、更新）
│    1)（P2）应用待安装更新  2) 建 QApplication  3) 解析 --left/--right/--open/--diagnose
│    4) 在 ui\ 下按版本倒序找模块  5) QPluginLoader 加载（Qt build key 校验）
│    6) 校验 apiVersion  7) shell->run(options) 建窗口并跑事件循环
├─ supercompare-cli.exe                          ← 内核：命令行（引擎静态链接，随完整包更新）
├─ Qt6Core.dll / Qt6Gui.dll / Qt6Widgets.dll / platform 插件…
├─ ui-pack\                                      ← 数据层：可无重启替换
│  ├─ theme\base.qss   icons\   legal\
╰─ ui\0.19.0\supercompare_ui.dll                 ← 界面层：引擎静态链接在内，可独立替换
```

关键点：**引导器自己就是更新器**。它在建立窗口之前运行，此时界面模块还没被加载，
`ui\<版本>\` 目录可以随意改名/删除——不需要第二个进程，也不需要"重启后安装"。
引导器必须尽量小且稳定，它只能靠完整包升级。

**引擎放在界面模块里，而不是单独的 `core.dll`**。理由：跨 DLL 传 `std::string`、容器和异常
在 Windows 上要同 CRT、同工具链，才能保证不炸；把引擎和界面编译进同一个模块后，这些东西
永远不出模块边界，拆分风险降到最低。代价是引擎改动也要跟着发界面包——但界面包只有 1.26 MB，
比"内核包"更便宜，所以这个取舍对用户是更有利的。

### 4.2 内核 / 界面契约（已实现）

```cpp
// src/kernel_api/include/supercompare/kernel_api.hpp —— 随内核版本化冻结
namespace sc::api {

inline constexpr int  kApiVersion = 1;                       // 加成员不涨，删/改才涨
inline constexpr char kAppShellIid[] = "org.supercompare.AppShell/1";

struct LaunchOptions { QString left, right, openPath; bool diagnose; };

class IAppShell {                    // 界面模块必须实现的接口
 public:
  virtual ~IAppShell() = default;
  virtual int apiVersion() const = 0;                  // 编译时依赖的内核 API 版本
  virtual int run(const LaunchOptions& options) = 0;   // 建窗口 + 事件循环，返回进程退出码
};

}  // namespace sc::api
Q_DECLARE_INTERFACE(sc::api::IAppShell, "org.supercompare.AppShell/1")
```

契约只有这三样：**一个版本号、一个选项结构体、一个 `run()`**。内核不向界面暴露引擎服务——
引擎就在模块里，界面直接调用，不需要再包一层接口（见 §4.1 的取舍说明）。

**为什么用 Qt 插件而不是裸 DLL**：`QPluginLoader` 会自动校验插件内嵌的 *build key*
（Qt 版本 + 编译器 + 架构）。Qt 版本对不上的界面模块**直接拒绝加载**，不会在 CRT 边界上崩。
这是免费的兼容性护栏。

**兼容规则**（已实现在引导器里）：

| 条件 | 结果 |
|---|---|
| `plugin.apiVersion == kernel.apiVersion` | 加载 |
| `plugin.apiVersion < kernel.apiVersion` 且内核仍保留旧接口 | 加载（内核保持 N-1 兼容） |
| `plugin.apiVersion > kernel.apiVersion` | 拒绝 → 提示"请先更新内核（完整包）" |
| 插件 build key 不匹配（Qt/编译器/架构） | 拒绝（Qt 自动） |
| 加载崩溃/自检失败 | 回滚到上一版本 |

> 这是**唯一真正有技术风险的地方**：跨 DLL 传 `std::string`/`std::vector`/异常要求同工具链。
> 对策是硬性约束——界面模块与内核**同一次 CI 构建、同一 MinGW 版本、同一 Qt minor**，
> manifest 里写明 `toolchain` 与 `qt` 字段，引导器校验不过就拒绝。项目不开放第三方插件
> （[DESIGN.md](DESIGN.md) 已明确"不做插件市场"），所以不需要 C ABI 那种更重的隔离。

### 4.3 CMake 目标（已实现）

| 目标 | 改前 | 现在 |
|---|---|---|
| `supercompare_core` | `STATIC`，UI/CLI 共用 | 仍是 `STATIC`，被界面模块和 CLI 各自链接 |
| `supercompare_ui`（原 `supercompare-ui`） | `qt_add_executable` | **`qt_add_library(... MODULE)`** + `Q_PLUGIN_METADATA`，产出 `supercompare_ui.dll` |
| `supercompare`（新） | — | 引导器，产出 `SuperCompare.exe`；只链接 Qt + `kernel_api`，**不链接引擎** |
| `supercompare_tests` | 链接 core | 不变（71 个用例全过） |

开发构建会自动把引导器复制到 `build/src/ui/`，和模块、`ui-pack/` 放在一起，所以
`build/src/ui/SuperCompare.exe` 可以直接跑——这正是打包后的目录形状。

### 4.4 界面数据包与覆盖顺序

仓库源目录是 `src/ui-pack/`，打包后位于安装根：`<安装根>/ui-pack/`（与 `SuperCompare.exe` 同级）：

```
ui-pack/
├─ theme/base.qss     一套模板服务深浅两套主题，@token@ 占位符在运行时替换
├─ icons/*.png|ico    窗口图标（exe 自身图标在链接期固定，不能这样换）
├─ i18n/*.qm          翻译装载点（字符串还没迁到 tr()，放了也暂时无效果）
└─ legal/*            LICENSE / NOTICE / THIRD_PARTY_NOTICES（正本仍在仓库根）
```

加载规则：**磁盘优先，找不到回落内置资源**（`:/ui-pack/...`）。内置副本与磁盘副本来自
**同一个源文件**（CMake 用 `qt_add_resources` 嵌一份，构建后镜像一份到可执行文件旁），两处不会漂移。

- 数据包缺失/损坏/为空 → 回落到内置副本，行为与今天完全一致，不会白屏；
- 法律文本即使被替换，内置副本仍在（合规要求：许可证必须随软件分发）。

`applySavedTheme()` 每次应用主题都会重新读取模板，所以**改完 QSS 切一次主题就生效**，不用重启、
不用重编译；`--diagnose` 会逐条打印每个 pack 文件的实际来源，作为"这一包真的生效了"的证据。

> 实现状态（2026-12-11）：样式表、图标、法律文本已全部外置并验证；i18n 只留装载点。

---

## 5. 更新流程

### 5.1 检查

- 入口：**帮助 › 检查更新**（About 对话框已存在，加一行"界面包 0.16.0"）。
- 请求（静态清单，GitHub 托管）：`GET https://github.com/NobodyIdol/SuperCompare/releases/latest/download/latest.json?t=<时间戳>`。
  `t` 只用来绕开 CDN 缓存。`kernel / api / os / arch / channel` **由客户端在本地筛选** manifest，
  不依赖服务器做版本决策——这正是"零后端"能成立的前提。
- 后台节流：启动 5 秒后静默检查一次，之后 **24 小时内不再检查**；可在设置里关闭。
- 响应是一份签名过的 manifest（schema 见 §7.1），客户端挑出"界面包候选"：
  `ui.version > 当前 ui.version` 且 `minKernel ≤ 内核版本` 且 `api ≤ kernel.apiVersion`。

> **跨版本跳过**：清单只描述**最新**版本，0.17 的用户会直接看到 0.20，中间版本不会逐个经过。
> 因此更新说明要把 0.18–0.20 的条目合并；数据迁移必须"读 schema 判断"，不能假设"上一版本是什么"。

### 5.2 下载与校验

```
updates/0.16.0/
├─ supercompare_ui-0.16.0.zip      ← 边下边算 SHA-256
└─ manifest.json                   ← 原样保存，供重启后二次校验
```

校验顺序（任一失败 → 删暂存、报错、**不改动现有安装**）：
1. manifest 的 Ed25519 签名（公钥硬编码在引导器里）；
2. 每个产物的 SHA-256 + 大小；
3. zip 条目路径白名单（拒 `..`、绝对路径、ADS 冒号：防 Zip-Slip）；
4. 解压后文件清单必须与 manifest 完全一致（不允许多出可执行文件）。

**网络细节（Qt 6.8）**：

- HTTPS 在 Windows 上走 **Schannel**（`dist/tls/qschannelbackend.dll` 已随包部署），用系统证书库，
  **不需要额外打包 OpenSSL**；`qopensslbackend.dll` 虽然也在，但缺少 OpenSSL DLL 时会自动回落 Schannel。
- 必须调用 `QNetworkProxyFactory::setUseSystemConfiguration(true)`，否则企业代理环境下直连失败。
- 跟随 302 是 Qt 的默认策略（`NoLessSafeRedirectPolicy`），正好适配 `releases/latest/download/…`。
- 清单请求带随机查询串（`?t=<时间戳>`）绕开约 5 分钟的 CDN 缓存；下载用 `Range` 支持续传。

### 5.3 「立即更新」

界面只负责展示，真正的动作由 `IUpdateService` 完成：

```
[发现界面更新]  界面包 0.16.0 · 1.6 MB
                内核 0.15.0 保持不变（无需重装）
              [立即更新]  [稍后]
                        ↓
[下载中]   ████████░░  62%   1.0 / 1.6 MB        （可取消）
                        ↓
[已下载]   校验通过 ✅
              [立即重启生效]  [下次启动生效]
```

- 数据包（≤ 200 KB）：下载完可直接 `applyToRunningApp()` 重载 QSS，**无重启**。
- 界面模块：下载完写 `pending.json`，重启时由引导器原子切换。
- 内核更新（完整包）：单独一行提示"内核 0.16.0 可用（需要完整包约 48 MB）"，**不混在界面更新里**，
  避免误导用户以为点一下就换掉所有东西。

### 5.4 启动时应用（原子切换，已实现）

引导器在 `QApplication` 之前执行。界面更新只动 `ui/` 目录，此时 `supercompare_ui.dll` 尚未
被加载，同卷 rename 即可完成切换；这一段**只用 `std::filesystem` + Win32**，不碰 QtWidgets，
所以即使界面模块损坏也能完成回滚与启动。

> 内核更新（exe / Qt DLL / core.dll）不能这样原地替换——它们在本进程运行期间被占用。
> 内核升级仍走完整包（或安装器在进程退出后接管），这也是为什么"界面独立更新"值得单独做：
> 高频变化的那 6% 不必陪绑那 94%。

```
1. 取单实例互斥锁（已运行则跳过，避免两个进程同时改目录）
2. 读 pending.json：目标版本、期望 SHA-256、回滚点
3. 校验暂存目录完整性（防止下载后被篡改/截断）
4. rename ui/<旧> → ui/<旧>.rollback      （同卷 rename 是原子的）
5. rename updates/<新> → ui/<新>
6. 写 current.json（新版本 + "未自检"标记）
7. 启动界面模块 → 界面在 5 秒内写 started.json
8. 成功：删除 .rollback；失败/超时：下次启动自动回滚
```

### 5.5 状态机

```
Idle → Checking → UpToDate
                ↘ UpdateAvailable → Downloading → Verifying → Ready
                                                                 ↓
                                                        Applying（仅启动期）
                                                                 ↓
                                                    Running ──失败──→ RollingBack → Running(旧版)
```

所有状态都写 `logs/update.log`（滚动 5 份 × 1 MB），出问题用户能直接发日志。

---

## 6. 安全设计

| 项 | 做法 | 理由 |
|---|---|---|
| 信任根 | **RSA-3072 / PKCS#1 v1.5 (SHA-256) 签名 `latest.json`**，公钥编译进引导器 | 服务器/CDN 被攻破也换不掉代码；不依赖 TLS 单点 |
| 传输 | HTTPS（Qt 用系统证书库），不跟随跨域重定向 | 防降级/DNS 劫持 |
| 防降级 | manifest 版本必须 > 已装版本；引导器记录历史最高版本 | 防"回滚攻击"把用户打回有漏洞版本 |
| 防篡改 | 每个产物 SHA-256；已安装文件清单哈希 | 检测落地后的修改 |
| 防执行任意文件 | 只允许 `*.dll`/`*.qss`/`*.json`/`*.png` 等白名单后缀；zip 条目路径白名单 | Zip-Slip / 任意 DLL 落盘 |
| 发布者身份 | 给 exe/dll 打 **Authenticode** 签名 | SmartScreen 与杀软信任；下载的 DLL 不被拦 |
| 权限 | 装到 `%LOCALAPPDATA%`，**全程不提权** | 下载的代码永不与管理员权限同框 |
| 隐私 | 只上报版本/OS/架构/通道 | 对比工具会接触敏感路径，绝不外传 |

签名实现建议：`third-party/monocypher`（单文件、CC0/BSD-2 双许可，需登记进
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)）；私钥只放 CI Secret，**不进仓库、不进产物**。

> **实现（2026-12-11）**：没有引入第三方密码学代码。签名用 **RSA-3072 / PKCS#1 v1.5
> (SHA-256)**，验签走 **Windows CNG**（`BCryptVerifySignature`，与系统验证代码签名同一个
> provider）；CI 用 openssl 生成 `latest.json.sig`（base64）。公钥由
> `scripts/make-signing-key.ps1` 生成为 `BCRYPT_RSAKEY_BLOB` 编进引导器，私钥只存在
> GitHub Secret `SIGNING_KEY` 和仓库外的备份里。
>
> - 没有签名、或签名不匹配的清单 → **拒绝**，不会下载任何东西；
> - `SUPERCOMPARE_ALLOW_UNSIGNED_FEED=1` 只给本地开发用（指向本地目录时）；
> - `release.yml` 在没有 `SIGNING_KEY` 时**直接失败**，杜绝发布未签名 feed；
> - 轮换公钥 = 发一次新内核（老内核只认老公钥），所以私钥要备份。

---

## 7. 兼容、回滚与数据

### 7.1 manifest schema

`scripts/package.ps1` 生成的就是下面这个结构（签名字段暂时是 `null`，P3 接签名）：

```json
{
  "schema": 1,
  "generated": "2026-12-11T02:28:32Z",
  "channel": "stable",
  "kernel": { "version": "0.18.0", "api": 1 },
  "artifacts": [
    { "kind": "full", "version": "0.18.0",
      "minKernel": "0.18.0", "maxKernel": "0.18.0",
      "qt": "6.8.3", "toolchain": "mingw",
      "file": "full-0.18.0.zip", "size": 17575149,
      "sha256": "a89069e1…" },
    { "kind": "ui", "version": "0.18.0",
      "minKernel": "0.18.0", "maxKernel": "0.18.99",
      "qt": "6.8.3", "toolchain": "mingw",
      "file": "ui-0.18.0.zip", "size": 1673210,
      "sha256": "…" }
  ],
  "notes": "One version number, and a style sheet that ships beside the executable.",
  "signature": null
}
```

- `kind` 区分**内核整包**和**界面包**；脚本在界面模块还不存在时不产出 `ui` 条目。
- `sha256` / `size` 由脚本当场计算，客户端下载后逐字节校验。
- `notes` 直接取 `CHANGELOG.md` 对应版本的标题句，避免维护两份更新说明。
- `file` 是相对名，客户端用 `sources` 前缀拼出真实 URL，换镜像不用改清单。

### 7.2 兼容矩阵

| 内核 | 界面包 | 结果 |
|---|---|---|
| 0.15.0 (api 1) | 0.15.x (api 1) | ✅ |
| 0.15.0 (api 1) | 0.16.x (api 1) | ✅ 需要 `minKernel ≤ 0.15.0` |
| 0.15.0 (api 1) | 0.16.x (api 2) | ❌ 提示升级内核 |
| 0.16.0 (api 2) | 0.15.x (api 1) | ✅ 内核保留 N-1 接口 |
| 任意 | Qt/工具链不匹配 | ❌ Qt build key 自动拒绝 |

### 7.3 回滚

- 保留**上一个**界面版本目录（`.rollback`），更新成功后删除更早的。
- 触发条件：加载失败、5 秒内未写 `started.json`、启动时崩溃（连续 2 次）。
- 回滚后弹一次性提示："已回退到 0.15.0，更新日志已保存"，并提供"查看日志"。
- 内核更新失败 → 只能重装完整包（内核不做原地热回滚，代价不值）。

### 7.4 用户数据不迁移

`QSettings`（注册表 `HKCU\Software\SuperCompare`）与 `%APPDATA%\SuperCompare\recent.json`
是**内核/界面共享的稳定契约**，更新界面模块不触碰它们。界面数据包只说"读哪个键"，
不改变键名；破坏性变更走 `recent.json` 的 `schema` 字段做迁移。

---

## 8. 打包与 CI

### 8.1 产物

| 产物 | 内容 | 何时发布 |
|---|---|---|
| `full-0.16.0.zip` | 整包（约 48 MB，裁剪 `opengl32sw` 后；未裁剪 67.6 MB） | 内核变更 / 首次安装 |
| `ui-0.16.0.zip` | `supercompare_ui.dll` + `ui-pack/`（1.6 MB） | **每次界面迭代** |
| `latest.json` | 上文 manifest（含签名） | 每次发布 |
| `full-0.16.0.patch`（可选） | 相对上一内核版本的 zstd 补丁（2–8 MB） | 内核变更 |

### 8.2 脚本

- `scripts/package.ps1`：`cmake --install` → `windeployqt --no-translations` → 组装
  `kernel/` 与 `ui/<ver>/` → 生成 `latest.json` → 算 SHA-256 → 调签名脚本 → 产出 zip。
  顺带裁掉 `opengl32sw.dll`（19.7 MB，纯 Widgets 应用通常用不到；`windeployqt --no-opengl-sw`。
  注意要在无显卡驱动 / 远程桌面 / 虚拟机上回归，Qt 的部分混合与阴影效果会回落到软件渲染），
  整包可从 67.6 MB 降到约 48 MB。
- `scripts/sign.ps1`：Ed25519 签 manifest；Authenticode 签 exe/dll（证书在 CI Secret）。

### 8.3 CI（在现有 [ci.yml](../.github/workflows/ci.yml) 基础上加 job）

| Job | 内容 | 状态 |
|---|---|---|
| `build`（ci.yml） | 三平台 + 单测 | 已有 |
| `release`（release.yml） | tag 触发：装 Qt/MinGW → 校验 tag 与 `version.hpp` 一致 → 构建 → 单测 → `package.ps1` → 先建 **draft** Release、上传全部资产、再发布 | ✅ 2026-12-11 |
| `e2e-update`（e2e.yml） | `scripts/e2e-update.ps1`：构建旧版 → 构建新版（patch+1）→ 安装旧版 → 检查/下载/应用 → 断言内核 SHA-256 不变、模块切到 `ui/<新版本>` | ✅ 2026-12-11，每次合并到 main 跑 |
| `e2e-rollback` | 构造未确认安装 → 断言自动回滚、进程仍可启动 | 由 `tests/updater/install_test.cpp` 覆盖 |

`release.yml` 用 draft→上传→发布 的顺序，保证 `releases/latest` 永远不会指向一份资产还没传完的清单；
签名步骤尚未接入（清单仍是 `signature: null`）。

更新器的单元测试（Catch2，不需要网络）：semver 比较、manifest 解析/校验、pending 往返、
回滚、压缩包路径白名单。**测试全部用本地目录当源，CI 不依赖外网。**

### 8.4 托管：GitHub 够不够？

**够，不需要云服务器。** 三件事分别由 GitHub 的免费功能承担：

| 需求 | GitHub 能力 | 免费额度 |
|---|---|---|
| 存放 `latest.json` 与安装包 | Releases（每个资产 ≤ 2 GiB） | 不限总量 |
| 自动构建 / 签名 / 发布 | Actions | 公开仓库不限时长；私有仓库 2000 min/月（Windows 按 2 倍计） |
| 稳定 URL、发布说明 | `releases/latest/download/<asset>` + Release notes | 免费 |

**前提：仓库必须能匿名下载。** 当前 `NobodyIdol/SuperCompare` 匿名访问返回 404（私有仓库），
而更新器**不能内置 token**（会被提取）。三选一：

| 方案 | 做法 | 评价 |
|---|---|---|
| **A（推荐）** | 发布时把仓库转为公开 | 本项目本来就是 Apache-2.0，代码公开与许可一致 |
| B | 源码保持私有，另建**只放产物的公开仓库**（如 `SuperCompare-releases`） | CI 用细粒度 PAT 推送；维护两个仓库 |
| C | 产物放静态托管（OSS/COS/Pages），GitHub 只做构建 | 灵活，但多一个部署点 |

**具体链路**（以 A 方案、仓库公开后为例）：

```
清单   https://github.com/NobodyIdol/SuperCompare/releases/latest/download/latest.json
产物   https://github.com/NobodyIdol/SuperCompare/releases/download/v0.20.0/supercompare_ui-0.20.0.zip
```

`releases/latest/download/<asset>` 是稳定短链（302 到 GitHub 的对象存储），**不消耗 API 配额**；
`latest` 只指向**已发布**的正式版，草稿和预发布（beta）自动跳过——正好拿来做通道隔离。

**发布流程（push ≠ 发布，这是最容易误解的一点）**：

```
改代码 → 版本号改成 0.20.0（单一来源）→ 打 tag v0.20.0 → push tag
   ↓ Actions 自动：构建 → 打包 → 签名 → 生成 latest.json → 建 draft release
   ↓ 上传全部资产 → 校验齐全 → 发布（draft → published）
   ↓ 用户下次检查更新：GET latest.json → 下载 → 校验 → 重启生效
```

只是 push 到 `main`，用户**什么也收不到**——更新器只认 Release。

**必须知道的限制**：

| 限制 | 数值 | 影响 |
|---|---|---|
| 单个资产大小 | 2 GiB | 无影响（整包 48 MB） |
| `releases/latest` | 跳过 draft / prerelease | 正好是通道语义 |
| REST API 未认证 | 60 次/小时/IP | **不要用 API 查版本**；用 `latest/download` 短链（不计数） |
| 资产缓存 | 约 5 分钟 | 发布后不要立刻改同一版本的资产 |
| 同名资产 | 会被替换 | **已发布的资产永不覆盖**，否则 manifest 里的 SHA-256 对不上 |
| 带宽 | 软限制、无 SLA | 小体量没问题；万级用户 × 48 MB 建议上 CDN |

**beta 通道**：预发布不会被 `latest` 选中。做法是维护一份固定的 beta 清单
（`…/releases/download/beta/latest.json`，每次覆盖），或把 stable / beta 两份清单放 GitHub Pages。

**中国大陆网络**：GitHub 直连不稳定，建议双源，manifest 里给 `sources` 数组，客户端按序重试、
签名校验兜底：

```json
"sources": ["https://github.com/…/latest.json", "https://<自有域名>/latest.json"]
```

镜像可用阿里云 OSS / 腾讯云 COS（48 MB × 1000 次 ≈ 24 元流量）。**不要依赖第三方 ghproxy**：
中途可篡改，而且随时失效。

**什么时候才真的需要服务器**：

- 按用户/授权分发（私有包、试用期、收费版本）；
- 按比例灰度（10% 先更新）与精确统计更新成功率；
- 需要"服务端推送"而不是客户端轮询（桌面端一般不需要）；
- 日更新流量到 TB 级（CDN 更划算）。

现在这个项目一种都不沾——**GitHub 足够，成本 0 元**。

**开发期怎么测**：仓库在功能完成前保持私有，所以真实的"从 GitHub 下载"暂时没有验证条件。
两件事可以先做，且不需要公开仓库：

1. 更新器的清单源支持 `file://` 与 `http://127.0.0.1`（仅测试构建启用，正式版只允许 `https://`）；
2. CI 的 `e2e-update` 用本地目录充当"服务器"，跑通 manifest → 下载 → 校验 → 原子切换 → 回滚全链路。

仓库公开后再补一次真实 Release 的端到端验证——届时把 manifest 的 `sources` 指向真实地址即可，
客户端代码不用改。


---

## 9. 分期与工作量（单人）

| 阶段 | 内容 | 工作量 | 产出 |
|---|---|---|---|
| **P0** | 版本单一来源（CMake `configure_file` 生成 `version.hpp` + `ui_pack_version.h`，修掉 `main.cpp` 的 `"0.15"`）；数据包外置；`scripts/package.ps1` 的雏形 | 2–3 人日 | 换肤/文案不用重编译 |
| **P1** | core 改 SHARED + 导出宏；UI 改 Qt 插件；引导器 exe；`kernel_api` 契约；三平台构建 | 6–10 人日 | 内核/界面可分开发版 |
| **P2** | 更新器：manifest、下载、Ed25519 校验、暂存、启动期原子切换、回滚、日志、错误提示 | 8–12 人日 | 「检查更新 → 立即更新」跑通 |
| **P3** | 打包/签名/CI/Release、e2e 更新与回滚用例、About 显示界面版本 | 4–6 人日 | 可发布 |
| **P4**（可选） | zstd 整包增量 | 3–5 人日 | 内核升级也只下几 MB |

合计 **23–36 人日**；两人并行（一人 P1 分层、一人 P2 更新器）可压到 **3 周左右**。
建议顺序：P0（立刻见效）→ P1 → P2 → P3，P4 有需求再做。

---

## 10. 风险与对策

| 风险 | 影响 | 对策 |
|---|---|---|
| **跨 DLL ABI 不匹配**（CRT、STL、异常、RTTI） | 加载即崩，且难定位 | 界面与内核同一次 CI 构建；manifest 锁 `toolchain`/`qt`/`arch`；`QPluginLoader` build key 自动拒绝；对不上的旧内核保留 N-1 接口 |
| **Windows 不能替换已加载的 DLL** | "点立即更新"后必须重启 | 设计上就接受：界面更新在**下次启动**应用；UI 明说"重启生效"，并提供"立即重启"按钮 |
| 杀软/EDR 拦截下载的 DLL | 更新失败、用户以为中招 | Authenticode 签名 + 稳定发布者；失败时给出可读原因与"从官网下载完整包"的出路 |
| 更新后启动崩溃 | 用户无法使用 | 启动期原子切换 + 自检 + 自动回滚（§7.3）；保留上一版本目录 |
| 磁盘满 / 断网 / 代理 / 只读目录 | 更新中断 | 预检可用空间、可续传、超时退避、明确错误；**任何失败都不改动现有安装** |
| macOS 代码签名封条 | `.app` 内热替换插件会破坏签名与公证 | **首发只做 Windows**（与 D4 一致）；macOS 走完整包/公证后再评估 |
| 版本号双轨混乱 | 用户/支持无法判断装了什么 | About 同时显示"界面 0.16.0 · 内核 0.15.0 · API 1"；日志头部记录两者 |
| 更新通道被墙/被劫持 | 无法更新 | 多 URL 回退（GitHub + 备用 CDN），签名把关，失败静默不打扰 |
| 私钥泄露 | 攻击者可分发任意代码 | 密钥只存 CI Secret，2FA + 环境审批；泄露时轮换公钥需发内核更新（一次性成本） |

---

## 11. 验收标准

| # | 标准 |
|---|---|
| 1 | 从 `内核 0.15.0 + 界面 0.15.0` 更新到 `界面 0.16.0`：下载 ≤ 3 MB，10 Mbps 下 ≤ 20 秒完成下载+安装 |
| 2 | 更新后 `SuperCompare.exe`、`supercompare-cli.exe`、全部 `Qt6*.dll` 的 **SHA-256 与更新前完全一致** |
| 3 | About 显示 `界面包 0.16.0 · 内核 0.15.0`，与实际文件一致 |
| 4 | 校验失败（篡改 1 字节 / 截断 / 签名错误）→ 拒绝安装，现有版本照常启动 |
| 5 | 新界面 5 秒内未自检成功 → 下次启动自动回滚，且最多尝试 2 次 |
| 6 | 断网、超时、代理错误、磁盘满、目录只读：给出中文可读错误，进程不崩、安装不变 |
| 7 | 数据包（QSS/图标/翻译）更新后**无需重启**即生效 |
| 8 | CI 中 `e2e-update` 与 `e2e-rollback` 两用例稳定通过 |

---

## 12. 待确认（需要你拍板）

1. **内核边界**：采用 `supercompare_core.dll` + 冻结的 `kernel_api`（推荐，改动最小），
   还是一步到位做 C ABI（更硬，但要把 core 全部包一层，代价 ×2）？
   > 已定（2026-12-11，实施时改选）：**引擎静态链接进界面模块**，不单独做 `core.dll`。
   > 理由见 §4.1：`std::string`/容器/异常不出模块边界，风险最低；代价是引擎修复也走界面包，
   > 但界面包只有 1.26 MB。
2. **安装形态**：per-user zip 安装（推荐，免管理员、更新简单）还是 MSI/Inno Setup（M4b 原计划）？
   两者不冲突，但顺序建议先 zip。
3. **托管与签名**：GitHub Releases + Ed25519（推荐）还是自有服务器？签名私钥由谁保管？
   仓库是否转为公开，还是另建一个只放产物的公开仓库（见 §8.4）？是否同时做国内镜像源？
   > 已定（2026-12-10）：功能完成后把当前仓库公开用于测试，不另建发布仓库；开发期用本地源验证。
4. **接受"界面更新要重启一次"吗**？数据包可无重启，界面代码不行——这是 Windows 的硬约束。
5. **macOS 是否首发**？签名/公证封条会让"热更新插件"很麻烦，建议首发只 Windows。
6. 后台自动检查更新是否默认开启（建议：默认开启、24 小时一次、可在设置关闭）？

---

## 13. 与现有文档的关系

- **不改** [ADR-001](DESIGN.md#L70)（UI 用 Widgets、core 零 Qt）——本方案正是它"只换 src/ui/"承诺的落地方式。
- **新增建议**：`DESIGN.md` 决策记录加 **D9（内核/界面分层 + 独立界面包）** 与
  **ADR-003（界面模块用 Qt 插件 + 冻结 kernel_api，不做第三方插件）**。
- 版本号双轨需要在 `DESIGN.md` §10 里程碑里加一条：**M4b 拆成"安装与更新"**，因为安装包和
  更新器是同一件事的两半。
- 本方案落地后，[CHANGELOG.md](../CHANGELOG.md) 的每个小节可直接生成为 manifest 的 `notes`。

---

## 14. 实施进度

| 项 | 状态 | 说明 |
|---|---|---|
| 版本单一来源 | ✅ 2026-12-10 | CMake 从 `version.hpp` 读版本；`version.hpp` 改为 header-only；4 处硬编码的窗口标题改用 `sc::version_string()` |
| 样式表外置 | ✅ 2026-12-10 | `src/ui-pack/theme/base.qss`；磁盘优先、内置回退；删除了 C++ 里的内置字符串 |
| 构建期镜像 ui-pack | ✅ | POST_BUILD 复制到引导器旁，开发构建即模拟打包布局 |
| 诊断入口 | ✅ | `SuperCompare.exe --diagnose`（逐条列出每个 pack 文件与模块的实际来源） |
| 图标 / 法律文本 / 翻译外置 | ✅ 2026-12-11 | 统一走 `packCandidates()`；法律文本以仓库根为正本、打包时进 `ui-pack/legal/`；i18n 只留装载点 |
| `package.ps1` + `latest.json` | ✅ 2026-12-11 | `dist\SuperCompare`、`full-<ver>.zip`、`ui-<ver>.zip`（1.26 MB）、带 size/sha256/notes 的清单 |
| **内核 / 界面分层** | ✅ 2026-12-11 | `SuperCompare.exe` 引导器 + `ui/<ver>/supercompare_ui.dll`（Qt 插件，引擎静态链接）；API 版本与 Qt build key 双重校验 |
| 清单签名（RSA-3072 / CNG 验签） | ✅ 2026-12-11 | `latest.json.sig` 由 CI 用 openssl 签，引导器用 Windows CNG 验；缺签名/被篡改一律拒绝，`release.yml` 无密钥直接失败 |
| 更新器模型（清单解析 / 版本比较 / 选包） | ✅ 2026-12-11 | `src/updater/`（Qt Core）；清单校验 schema、kind、api、版本区间、Qt、工具链、size、64 位 SHA-256 |
| 更新器（下载 / 校验 / 原子切换 / 回滚） | ✅ 2026-12-11 | `Service`（检查→下载→校验→暂存）、启动期 `prepareStartup`、失败回滚；`--check-update` / `--update-now` 可脚本化验证 |
| 界面入口 | ✅ 2026-12-11 | 帮助 › 检查更新（版本/大小/说明、进度条、重启生效） |
| 更新日志 | ✅ 2026-12-11 | `logs/update.log`：应用/回滚/拒绝原因 + headless 结果，1 MB 轮转 |
| 发布流水线 | ✅ 2026-12-11 | `.github/workflows/release.yml`：tag → draft Release → 上传 `full/ui/latest.json` → 发布 |
| 自动化更新自测 | ✅ 2026-12-11 | `scripts/e2e-update.ps1` + `.github/workflows/e2e.yml`：构建两版 → 安装旧版 → 更新 → 断言内核未变 |
| 真实 GitHub Release E2E | ⬜ | 等仓库公开；代码侧已用本地目录源跑通同一链路 |

验证方法：

```powershell
.\build\src\ui\SuperCompare.exe --diagnose    # 内核事实 + 模块路径 + 每个 pack 文件来源
.\scripts\package.ps1                         # 产出 dist\packages\{full,ui}-<ver>.zip + latest.json

# 更新闭环（本地目录当服务器，不需要网络）
$env:SUPERCOMPARE_UPDATE_SOURCE = "F:\...\dist\packages"
SuperCompare.exe --check-update   # update: available 0.21.0 (1266571 bytes)
SuperCompare.exe --update-now     # update: ready 0.21.0 (staged; applies on next start)
SuperCompare.exe --diagnose       # update: applied 0.21.0 → ui-module .../ui/0.21.0/...
```

2026-12-11 的端到端实测：0.20.9 安装 + 0.21.0 清单 → 检查/下载/暂存 → 下次启动应用，
`SuperCompare.exe` 的 SHA-256 前后一致（内核未变），`ui/0.21.0/supercompare_ui.dll` 生效；
再模拟一次"应用后从未自检成功"（`started:false` + `.rollback` 目录），启动时自动回滚到
`ui/0.20.9` 并把 `current.json` 改回 `started:true`。
