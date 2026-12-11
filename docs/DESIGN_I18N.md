# SuperCompare 多语言（i18n）方案

| | |
|---|---|
| 版本 | 0.2 |
| 日期 | 2026-12-11 |
| 状态 | 已确认并实现（2026-12-11） |
| 作者 | 江忠毅 |
| 上级文档 | [DESIGN.md](DESIGN.md) · [DESIGN_UI.md](DESIGN_UI.md) · [DESIGN_UPDATE.md](DESIGN_UPDATE.md) |
| 输入 | 2026-12-11 需求：主界面 **帮助** 菜单增加 **语言** 选项，首期三种语言（简体中文 / 繁体中文 / 英文）；语言包可扩展，用户能自己加语言 |

---

## 0. 摘要

**做法**：把界面文字从代码里搬到 **语言包（JSON 键值对）**，代码只引用稳定键名；语言包放在可替换的 `ui-pack/i18n/` 与用户目录两处，界面模块启动时发现并装载；**帮助 › 语言** 列出全部已发现的语言包，切换即时生效并写入 `QSettings`。

| 决策 | 选择 | 一句话理由 |
|---|---|---|
| 包格式 | **JSON 键值对**（不是 Qt `.ts/.qm`） | 用户用记事本就能加语言，不需要 Qt 工具链，包内容可 diff、可评审 |
| 键的形式 | **稳定键名**（`menu.file`），不是原文 | 改中文文案不会让已有翻译失效；键名同时是校验脚本的抓手 |
| 代码取词 | `sc::i18n::t("key")` | 与现有「快捷键表 + Id」的做法一致（`ShortcutsDialog.h`） |
| 运行位置 | 新静态库 `src/i18n`（只依赖 Qt Core） | core 必须保持 Qt-free（ADR-001），启动器和界面模块各链一份 |
| 切换方式 | **即时生效**（`LanguageChange` + `retranslate()`） | 切语言不需要重启，长驻的开始页面也能跟上 |
| 默认值 | **跟随系统** | 英文系统首次启动即为英文，不再一律中文（见 §14 第 3 条） |
| 用户包位置 | `%LOCALAPPDATA%\SuperCompare\i18n\` | **不能**放 `ui-pack/`：界面更新会整体替换该目录（见 §2.3） |

规模：源码里原有 **368 处**中文字面量（已排除注释），去重后 **303 条**；迁移后界面层不再出现用户可见的中文字面量，基准包 **322 个键**。

### 0.1 实现状态（2026-12-11）

| 项 | 状态 |
|---|---|
| `src/i18n` 库（解析、发现、回退、持久化） | ✅ 已有，含 3 个测试文件（18+ 个用例） |
| 帮助 › 语言（跟随系统 + 三个官方语言 + 用户包 + 打开文件夹） | ✅ 主窗口菜单；开始页面不做（§6.2 已拍板） |
| 界面字符串迁移（菜单、工具栏、状态栏、开始页面、历史侧栏、树、详细页签、四个对话框、启动器提示） | ✅ 界面层已无用户可见中文字面量 |
| 同步错误（core）与更新失败（内核）改为错误码 | ✅ 内核报码，界面出文字（§7.4） |
| 三个官方语言包 | ✅ `src/ui-pack/i18n/zh-Hans.json`（基准，322 键）、`zh-Hant.json`、`en.json` |
| 用户自加语言 | ✅ `%LOCALAPPDATA%\SuperCompare\i18n\`，菜单里「打开语言包文件夹…」会建目录并放一份双语 `README.txt` |
| 校验 | ✅ `scripts/check-i18n.ps1`（代码↔包、包↔基准、占位符、残留中文字面量）+ `tests/i18n/packs_test.cpp`（ctest 里跑） |
| `--diagnose` | ✅ 追加 `language:` / `language-packs:` / `language-dirs:` / `language-problems:` / `qt-translation:` 五行 |
| 脚本化即时切换 | ✅ `--language <id>`：在已建好的窗口上走一遍菜单同款切换路径，不写偏好（§9.4）。三种语言的截图即由此生成 |
| 打包 | ✅ `scripts/package.ps1` 按各包的 `qtTranslation` 复制 `qtbase_*.qm` 到 `ui-pack/i18n/qt/` |

实现中的两处调整（相对 0.1 稿）：

1. **包里多了一个可选字段 `qtTranslation`**：语言包声明它需要的 Qt 目录名（如 `qtbase_zh_TW`），打包脚本据此只复制需要的那几个 `.qm`。硬编码「locale → qtbase 名字」的映射表会随语言增加而失真。
2. **Qt 自带翻译只随安装包分发，不入仓库**：开发构建里消息框按钮等 Qt 控件文字是英文，这是预期行为（§9.3）。

实现中修掉的一个真实缺陷（记录在此，避免以后重犯）：`MainWindow::retranslate()` 会刷新语言子菜单，而子菜单重建时调用的 `refresh()` 最初实现成「重新调用 `initialize()`」——它会**重读存储偏好**，于是切换过程中语言被重置回 `system`，表现为「菜单变英文、工具栏仍是中文」。现在 `refresh()` 只重新发现包并保留当前语言（`applyLanguagePreference` 只改会话），分层的职责是：`initialize()` 读偏好，`refresh()` 只扫目录，`applyLanguagePreference()` 只切会话。

---

## 1. 需求与范围

### 1.1 必须满足

1. 主窗口菜单：**帮助 › 语言**，点开是语言列表，首期含 **简体中文 / 繁體中文 / English**。
2. 程序本体支持这三种语言：菜单、工具栏、状态栏、开始页面、文件夹对比、详细对比页签、各个对话框。
3. **语言包模式**：新增语言 = 新增一个文件，不改代码、不重新编译；用户自己放进去的语言包要能被发现并显示在菜单里。

### 1.2 明确不做（首期）

| 不做 | 原因 |
|---|---|
| 右到左（阿拉伯语/希伯来语）排版打磨 | 格式上留好（`name`/`id` 无假设），但镜像布局与图标镜像另立里程碑 |
| 帮助文档 / README / CHANGELOG 的多语言 | 属于文档工程，与界面文字解耦；社区可后补 |
| CLI（`--diagnose`、`--check-update`）本地化 | CLI 是给脚本和排障用的，**保持英文**，日志同理 |
| 语言内切换的数字/日期格式习惯（`QLocale` 数字分组） | 现有代码已用固定 `en_US` 分组（`MainWindow.cpp:131`），本期不动 |
| 翻译管理平台 / 在线翻译服务 | 首期三个包够用；格式已经就绪，以后接 Crowdin 之类只换流水线 |

---

## 2. 现状与约束（代码事实）

### 2.1 字符串全是字面量，没有一处 `tr()`

全仓库 `src/` 下 `tr(` 命中为 0。分布（不含注释的中文字面量）：

| 文件 | 条数 | 备注 |
|---|---:|---|
| `src/ui/src/MainWindow.cpp` | 116 | 菜单、工具栏、状态栏、右键菜单、同步流程 |
| `src/ui/src/PathPickerDialog.cpp` | 59 | 自绘文件选择器，导航/列标题/右键菜单 |
| `src/ui/src/DetailWindow.cpp` | 45 | 视图切换、差异计数、表格汇总 |
| `src/ui/src/StartPage.cpp` | 41 | 标题、最近对比、相对时间（昨天/上周） |
| `src/ui/src/ShortcutsDialog.cpp` | 25 | 快捷键表（动作名 + 分组名） |
| `src/ui/src/update_ui.cpp` | 17 | 检查更新对话框 |
| `src/ui/src/AboutDialog.cpp` | 14 | 关于 |
| `src/ui/src/FolderCompareModel.cpp` | 12 | 列标题、状态文字、同步列 tooltip |
| `src/ui/src/HistoryPanel.cpp` | 11 | 今天/昨天/本周/更早、计数 |
| `src/ui/src/TableView.cpp` | 1 | 空表提示 |
| **界面模块小计** | **341** | 即 `supercompare_ui.dll` 内的全部用户可见文字 |
| `src/shell/src/main.cpp` | 3 | 「找不到界面模块」致命提示（启动器侧） |
| `src/core/src/fs/sync.cpp` | 13 | 同步错误/问题说明（`std::string`，core 不依赖 Qt） |
| `src/updater/src/service.cpp` | 11 | 更新失败原因（`QString`，内核侧） |
| **合计** | **368** | 去重 **303** 条 |

### 2.2 已经留好的 i18n 装载点，但没生效

`src/ui/src/plugin.cpp:85-93` 已经按系统 locale 找 `ui-pack/i18n/<locale>.qm` 并 `installTranslator`，注释也写明「字符串还没迁到 tr()，放了也暂时无效果」。本方案把这个装载点换成语言包管理器，**位置不变、思路不变**。

`src/ui/src/pack.h` 的解析链（打包副本优先、内嵌副本兜底）正好可以复用：语言包也走「`<exe>/ui-pack/i18n/` → `:/ui-pack/i18n/`」。

### 2.3 界面更新会整体替换 `ui-pack/`，用户包不能放里面

`src/updater/src/install.cpp` 的应用逻辑是：把旧的 `ui-pack` 改名为 `ui-pack.rollback`，再把新包整个移进来（`:395-400`）。也就是说 **`ui-pack/` 里的任何用户文件在每次界面更新后都会消失**。

> 结论：**官方语言包** 进 `ui-pack/i18n/`（可随界面更新一起换），**用户语言包** 必须放在用户目录 `%LOCALAPPDATA%\SuperCompare\i18n\`。这一条直接决定了 §4 的查找顺序。

### 2.4 已知的 Qt 侧空白

- `scripts/package.ps1:181` 用 `windeployqt --no-translations` 打包，**Qt 自带的翻译文件一个都没发**。所以消息框的「确定/取消」、行编辑右键菜单、`QFileDialog` 这些 Qt 自己的文字现在始终是英文。
- 替换方案见 §9.3：只把用到的两三个 `qtbase_*.qm` 放进 `ui-pack/i18n/qt/`，由装载器按语言加载。

---

## 3. 方案选型

### 3.1 三个候选

| | A. Qt 标准 `.ts/.qm` | B. JSON 键值包（**推荐**） | C. JSON 包 + `QTranslator` 桥 |
|---|---|---|---|
| 代码取词 | `tr("File")` | `t("menu.file")` | `tr("menu.file")`（自定义 `QTranslator` 子类从 JSON 查表） |
| 用户加语言 | 装 Qt Linguist / `lrelease`，产出二进制 `.qm` | **复制一个 JSON，改值，丢进目录** | 同 B（但取词是 `tr()`） |
| 包可评审 | 差（二进制，反编译才能看） | **好（纯文本，git diff）** | 好 |
| 键漂移 | 以原文为 msgid，改文案即失效 | **键名稳定，文案随便改** | 键名稳定 |
| Qt 自带控件文字 | `.qm` 天然搞定 | 需要额外发 `qtbase_*.qm`（§9.3） | 需要额外发 |
| 复数 / 上下文 | 内建 `%n`、context | 需自己约定（首期避开复数，§4.5） | 借用 `tr()` 的 `n` 参数 |
| 额外工具链 | 需要 `lupdate`/`lrelease` | 无（只用一个自写校验脚本） | 无 |
| 失败模式 | 缺翻译回落到原文 | 缺键回落到基准包 | 同 B |

### 3.2 结论：选 B

理由按权重：

1. **需求就是「用户自己加语言」**。`.qm` 是二进制，用户要么装 Qt 工具链，要么从别处下载——两者都把门槛抬到「开发者」。JSON 用记事本就能改，这是这个需求的核心。
2. **键名比原文稳**。如果以中文原文为键，改一句文案（我们有 116 处集中在一个文件里，改动频繁）就会让三份翻译静默失效，而这种失效**看不见**（回落成中文，英文用户只会觉得"这里怎么是中文"）。稳定键名 + 校验脚本能把这种问题挡在 CI。
3. **评审和协作**。JSON 包进仓库，翻译改动是普通 PR，可逐行 review；`.qm` 做不到。
4. **项目里已有同构做法**。`ShortcutsDialog.h` 就是「Id 表 + `actionText(id)` 查表」，本方案是同一模式的全局放大版，不是新范式。

不选 A 的唯一实质损失是 Qt 自带的复数机制，而首期三种语言里只有英文有单复数，且现有文案本来就避开了复数（"共 %1 条" 这类中文量词），见 §4.5。

C 作为**以后**的兼容桥保留：如果哪天想用 Qt Linguist 给外部译者干活，写一个 `QTranslator` 子类把 JSON 喂给 `tr()` 即可，包格式不用改。首期不做。

---

## 4. 语言包格式（v1）

### 4.1 目录与查找顺序

```
<exe>/ui-pack/i18n/          官方包，随界面更新替换（含 Qt 自带 qtbase_*.qm，见 §9.3）
  zh-Hans.json
  zh-Hant.json
  en.json
  qt/qtbase_zh_CN.qm
  qt/qtbase_zh_TW.qm
%LOCALAPPDATA%\SuperCompare\i18n\  用户包，更新不动
  ja.json
  ...
（内嵌）:/ui-pack/i18n/*.json  官方包的编译期内嵌副本，没打包也能跑
```

同一个 id 在多处出现时，**优先级从高到低**：用户目录 → `ui-pack/` → 内嵌。理由：用户是最后拍板的人，改坏了删掉文件就回落到官方版本，不会把安装目录弄坏。

### 4.2 文件即包：自带元数据，不需要索引文件

每个 `<id>.json` 自描述，加语言只需要丢一个文件，没有「还要记得改 index」的坑（索引文件必然会漂）。

```json
{
  "format": 1,
  "id": "zh-Hant",
  "name": "繁體中文",
  "nameEn": "Traditional Chinese",
  "base": "zh-Hans",
  "authors": ["SuperCompare"],
  "strings": {
    "app.title": "SuperCompare",
    "menu.file": "檔案",
    "menu.help": "說明",
    "menu.help.language": "語言",
    "menu.help.language.system": "跟隨系統",
    "main.compare": "比對",
    "main.mode.fast": "快速（大小 + 時間）",
    "tree.column.name": "名稱",
    "tree.status.different": "不同",
    "status.select_folders": "選擇左右資料夾後點擊「比對」"
  }
}
```

### 4.3 字段规则

| 字段 | 必填 | 规则 |
|---|---|---|
| `format` | ✔ | 包格式版本，本期常量 `1`；装载器遇到更高版本 → 拒绝并记录原因（不猜测） |
| `id` | ✔ | BCP-47 风格：`zh-Hans`、`zh-Hant`、`en`、`ja`、`pt-BR`。**必须与文件名一致**，不一致视为损坏 |
| `name` | ✔ | 该语言的**原生名**，直接显示在菜单里（简体中文 / 繁體中文 / English / 日本語）。不翻译这一项 |
| `nameEn` | | 英文名，给日志、`--diagnose` 和归档用 |
| `base` | | 缺失键回落到哪个包 id；官方包用 `zh-Hans`。找不到 base 时按 §4.4 的兜底链 |
| `authors` | | 署名，可选；将来可以显示在「关于 › 语言包」里 |
| `qtTranslation` | | 该语言需要的 Qt 翻译目录名（`qtbase_zh_TW`），没有就留空。Qt 自己的控件文字（消息框按钮、行编辑右键菜单）来自 Qt 的 `.qm`，不是我们的包；打包脚本按这个字段决定复制哪几个 |
| `strings` | ✔ | 键 → 文案的扁平表。值必须是字符串，空字符串视为缺失 |

编码：UTF-8；容忍 BOM；允许 `\u` 转义。文件大于 1 MB 直接拒绝（正常包 < 40 KB）。

### 4.4 回退链

取一个键时依次尝试：

1. 当前语言的 `strings[key]`
2. 当前包 `base` 链（`base` 再套 `base`，最多 3 层，防环）
3. 基准包 `zh-Hans`
4. **键名本身**（`menu.file`）—— 只有开发期会看到，用来在截图里一眼认出漏翻译

第 4 级很关键：绝不能回落到空字符串，否则按钮会变成空白，用户不知道点的是什么。

### 4.5 文案约定

- **占位符统一用 `%1`…`%9`**，与现有代码里已经大量使用的 `QString::arg()` 无缝衔接（`QStringLiteral("共 %1 条").arg(n)` → `t("history.count").arg(n)`）。`%` 后面不是数字就是普通字符，没有转义写法（与 `QString::arg()` 一致），所以文案里不要写「100%1」这种能构成占位符的组合。
- **避开复数**：不写 "1 file / 2 files" 这种需要变形的句子，改用不受数量影响的写法（"Files: %1" / "文件：%1 个"）。哪天真的需要复数，再加可选字段 `{"%n": {"one": "...", "other": "..."}}`，格式版本升到 2。
- **不要在包里拼句子**：现在 `MainWindow.cpp:309` 就在用 `"%1 — %2"` 拼描述，这种整体模板要提成一条键，只把变量留作占位符。
- **不翻译的东西**：文件路径、快捷键名称（`Ctrl+N`，来自 `QKeySequence`，按 Qt 自己的规则显示）、版本号、许可证文本。
- 标点：中文包用全角标点，英文包用半角；**不要在代码里补标点**，否则英文会变成 `Compare: `。

### 4.6 键命名规范

形如 `域.对象[.子项]`，小写 + 点分隔，一眼能看出在哪个界面出现：

| 前缀 | 范围 |
|---|---|
| `app.*` | 进程级：窗口标题、产品名 |
| `menu.*` | 菜单栏与菜单项（`menu.file`、`menu.help.language.system`） |
| `main.*` | 主窗口工具区（按钮、下拉、占位符、状态栏） |
| `tree.*` | 左右树：列标题、状态文字、同步列 tooltip |
| `start.*` | 开始页面 |
| `history.*` | 历史对比侧栏 |
| `detail.*` | 详细对比窗口/页签 |
| `sync.*` | 同步流程（预览、确认、结果） |
| `dialog.shortcuts.*` / `dialog.about.*` / `dialog.update.*` / `dialog.picker.*` | 各对话框 |
| `error.scan.*` / `error.sync.*` / `error.update.*` | 错误说明 |
| `unit.*` / `count.*` | 量词、计数模板 |

同一个中文串在不同语境出现时**优先分开建键**（`tree.column.name` 与 `dialog.picker.column.name`），因为别的语言里它们可能需要不同措辞（例如英文 Name vs File name）。同语境跨界面复用（如「取消」）则共用一个键。

---

## 5. 运行时结构

### 5.1 新库 `src/i18n`（静态，只依赖 Qt Core）

```
src/i18n/
  include/supercompare/i18n/language_pack.hpp     // 一个包的数据与解析结果
  include/supercompare/i18n/language_manager.hpp  // 发现、装载、t()、切换、持久化
  src/language_pack.cpp
  src/language_manager.cpp
  CMakeLists.txt                                  // add_library(supercompare_i18n STATIC)
```

为什么单独成库而不是塞进 `src/ui`：

1. **启动器也要用**（`shell/main.cpp` 的「找不到界面模块」），而界面是插件、启动器先于它存在；
2. **测试要能用**——Qt Core + Catch2 就能单测包解析，不需要起窗口；
3. `src/ui` 是 MODULE（插件），别人链不动它。

**链接方式**：`supercompare`（启动器）和 `supercompare_ui`（模块）各静态链一份。这是本项目既有的形态（core 也各链一份，"把 std::string 关在一个二进制里"）。代价是**两个进程内实例**，需明确规则：

- 语言偏好是 `QSettings` 的唯一真相，两边都从它初始化，所以启动瞬间两边一致；
- 运行时切语言只影响模块那份实例——**界面文字全部由模块产生**，启动器那份只在启动早期打一句话，不受影响；
- 内核侧的更新器**不引入 i18n**，改为返回错误码（§7.4），文字由界面渲染。这样内核依旧不知道用户选了什么语言，与现有分层一致。

### 5.2 初始化顺序

```
shell/main.cpp
  QApplication 构造
  sc::i18n::initialize()      // 读 QSettings、发现并装载当前语言（启动器自用）
  ... 更新流程（错误以码 + 原始诊断串传递）
  加载界面模块 → module.run()
       sc::i18n::initialize()  // 模块自己的实例
       applySavedTheme()
       AppController controller; controller.start(...)
```

`initialize()` 必须幂等（重复调用只重载当前包），这样模块被单独调试时也能自己初始化。

### 5.3 API

```cpp
// supercompare/i18n/language_pack.hpp —— 纯数据
struct LanguagePack { format, id, name, nameEn, base, authors, qtTranslation,
                      QHash<QString, QString> strings };
struct PackLoadResult { LanguagePack pack; PackSource source; QString path;
                        bool usable; QString problem; };

PackLoadResult parsePack(data, expectedId, source, path);  // 内存
PackLoadResult loadPackFile(path, expectedId, source);     // 文件
QStringList keysMissingFrom(pack, base);
bool placeholdersMatch(base, text);

// supercompare/i18n/language_manager.hpp —— 进程状态
struct LanguageInfo { QString id, name, nameEn; PackSource source; QString path;
                      int keyCount, missingFromBase; };

void initialize();                              // 读偏好 + 发现 + 装载（幂等）
void refresh();                                 // 只重新发现包，保留当前语言（菜单打开时调）
void applyLanguagePreference(const QString&);   // 只改本次会话（--language），不写 QSettings
QVector<LanguageInfo> availableLanguages();     // 官方三语按固定序，其余按原生名
QString currentLanguageId();                    // "system" 解析后的实际 id
QString languagePreference();                   // "system" 或具体 id
void setLanguagePreference(const QString& id);  // 未安装的 id 会被忽略而不是写坏设置
QString t(const char* key);  QString t(const QString& key);
QString matchSystemLanguage(const QStringList& ids);  // zh_TW/zh_HK/zh_MO→Hant，其余 zh→Hans，其他→en
QString userPackDirectory();                    // %LOCALAPPDATA%/SuperCompare/i18n
QString packagedPackDirectory();                // <exe>/ui-pack/i18n
QString qtTranslationPath();                    // 当前包声明的 qtbase_*.qm（没有则空）
QString diagnosticReport();                     // --diagnose 的四行

class Notifier final : public QObject {          // 非控件缓存订阅这个
  static Notifier& instance();
  void notifyChanged();
 signals:
  void languageChanged();
};
```

`t()` 的代价：键查找是 `QHash<QString, QString>`，只在建界面时调用，不在绘制/滚动路径上，不需要缓存或加速。

### 5.4 切换机制：借 Qt 自己的广播

**不自己遍历窗口**，而是让事件广播：

1. `setLanguagePreference()` 装新包、写 `QSettings`、发 `Notifier::languageChanged()`；
2. `sc::ui::applyLanguage()` 重新装载 Qt 目录（§9.3 的 `qtbase_*.qm`，没有就卸载），然后**给 `QApplication::allWidgets()` 逐个发 `QEvent::LanguageChange`**——只发给顶层窗口不够，Qt 自己的子控件（行编辑右键菜单、消息框按钮）也要收到才会重译；
3. 每个长驻类在 `changeEvent()` 里判 `LanguageChange` 调 `retranslate()`：`MainWindow`、`StartPage`、`HistoryPanel`、`DetailWindow`；短命对话框（PathPicker / Shortcuts / About / 更新）每次现建，不需要；
4. 数据类缓存（`FolderCompareModel` 的列标题与同步列 tooltip）由 `MainWindow::retranslate()` 调 `refreshLanguage()`，发出 `headerDataChanged` / `dataChanged` 让视图重查。

这样以后谁写了 `tr()` 也自动被同一套机制覆盖，不需要维护「窗口清单」。

---

## 6. 界面：帮助 › 语言

### 6.1 菜单结构

```
帮助
├─ 快捷键            Ctrl+F1
├─ 检查更新
├─ 语言              ▸
│   ├─ ✓ 跟随系统
│   ├─ ──────────
│   ├─ ○ 简体中文
│   ├─ ○ 繁體中文
│   ├─ ○ English            ← 以上三项是内建包
│   ├─ ○ 日本語              ← 用户自加包，按原生名列出
│   ├─ ──────────
│   └─ 打开语言包文件夹…
├─ ──────────
└─ 关于
```

规则：

- 「语言」子菜单里的语言项是**可勾选**的行为（`QActionGroup`，互斥），当前语言打勾；「跟随系统」单独一组（勾选时其余项灰掉或保持可点但取消勾选——**采用后者**：点具体语言就等于退出跟随，与「主题 › 跟随系统」的现有交互一致，见 `MainWindow::toggleTheme()`）。
- 语言项一律显示**原生名**，不随界面语言翻译——用户在乱码般的界面里也能找回自己的语言，这是这类菜单的通行做法。
- 「打开语言包文件夹…」用默认程序打开 `%LOCALAPPDATA%\SuperCompare\i18n\`，不存在就建一个并在里面放一份 `README.txt`（模板、字段说明、示例）。这是「用户可以自己加语言」的最后一公里。
- 菜单项文字本身随当前语言变化：英文包里就是 `Help › Language › Follow system language`。
- 子菜单在**打开时**重建，这样用户新丢进去的包不重启也能出现在列表里。
- 解析失败的包**不显示**（避免菜单里出现看不懂的项），失败原因进 `--diagnose` 与 `logs/`。

### 6.2 开始页面不加入口（2026-12-11 拍板）

开始页面没有菜单栏，且是常驻入口（`DESIGN_UI.md` §2.1），所以只看主窗口的话，「还没打开对比的用户」确实没有切换入口。这条讨论过，结论是**不做**：

- 安装与首次启动都跟随系统语言（§6.3），所以用户第一眼看到的就是系统语言，不存在「一进来就是看不懂的语言」；
- 语言子菜单已经抽成 `sc::ui::createLanguageMenu()`，真要在开始页面加入口，只需在页头放一个按钮调它，不必改结构。

### 6.3 默认语言与系统匹配

| 系统 locale | 首期语言 |
|---|---|
| `zh_TW` / `zh_HK` / `zh_MO`，或脚本为 Hant | `zh-Hant` |
| 其余 `zh_*`（`zh_CN` / `zh_SG`） | `zh-Hans` |
| 其他任何语言（`en_*`、`ja_*`、`de_*`…） | **`en`**（已拍板：没有对应语言包时用英文） |

存 `QSettings` 的键（沿用现有 `theme` 组的写法）：

```
[i18n]
language = system | zh-Hans | zh-Hant | en | <pack id>
```

选「跟随系统」时存 `system`，每次启动重新按上表解析；选具体语言则锁定，系统语言再变也不跟。用户自己加的语言包（如 `ja`）在选择列表里可选，但**系统语言匹配只认已安装的包**：系统是日语而没装 `ja` 包时显示英文，装了 `ja` 包后自动匹配（`matchSystemLanguage()` 先试语言码，再回落 `en`）。

---

## 7. 字符串迁移

### 7.1 硬规则

1. 界面层**不许出现**用户可见的中文字面量；一律 `t("...")`。由 `scripts/check-i18n.ps1` 在 CI 里扫描（正则找含 CJK 的字符串字面量，注释不算，白名单为空）。
2. 新增键必须**同步加进 `zh-Hans.json`**，否则脚本报错。这就是「基准包永远完整」的保证。
3. 键名不写进翻译以外的逻辑（不要用键名做判断条件）。
4. 拼接用 `.arg()`，不要在代码里拼自然语言。

### 7.2 谁需要 `retranslate()`

| 类 | 需要刷新的内容 | 备注 |
|---|---|---|
| `MainWindow` | 菜单（含语言菜单本身）、工具栏按钮/占位符/tooltip、模式下拉三项、状态栏、页签「文件夹对比」、右键菜单、同步相关文字 | 最重，116 键 |
| `StartPage` | 窗口标题、产品名/副标题、新建/清空按钮、最近对比标题、空状态、右键菜单、相对时间 | 相对时间按需生成，天然跟随 |
| `DetailWindow` | 标题后缀、视图按钮 tooltip、上一处/下一处、状态行、表格汇总、主键下拉「按位置对齐」 | |
| `HistoryPanel` | 今天/昨天/本周/更早、`共 %1 条`、关闭 tooltip | |
| `FolderCompareModel` | 列标题、状态文字、同步列 tooltip | 走 `Notifier`，刷新后广播数据变化 |
| `AboutDialog` | 静态文本、按钮、许可证按钮 tooltip | 短生命周期，见下 |
| `ShortcutsDialog` | 窗口标题、分组标题、动作名 | 同上 |
| `update_ui` | 对话框标题/按钮/headline 模板 | 同上 |
| `PathPickerDialog` | 全部导航/列/菜单/状态文字 | **不做**运行中刷新（见下） |
| `shell/main.cpp` | 启动失败提示 | 启动器那份实例，启动时初始化一次即可 |

**短生命周期对话框简化处理**：`PathPickerDialog`、`AboutDialog`、`ShortcutsDialog`、更新对话框都是**每次现建现扔**，切语言后下次打开自然是新语言。所以这些类不需要写 `retranslate()`（省掉 59 键里最难的一块），只需在构造时用 `t()`。只有长驻的 `MainWindow` / `StartPage` / `DetailWindow` / `HistoryPanel` / 模型需要刷新。

> 例外：语言菜单可以在对话框打开期间被点开（例如从主窗口切换时 `ShortcutsDialog` 还开着）——纯显示上的不完美，可接受；后续如果要做，是逐个补 `retranslate()`，不改变结构。

### 7.3 迁移顺序（每步都能编译、能跑）

1. **P1a**：`src/i18n` 库 + 单测（不碰界面）。
2. **P1b**：`plugin.cpp` 接入 `initialize()`，`MainWindow` 迁完（116 键），帮助 › 语言 菜单先跑起来，只有主窗口会变语言。
3. **P1c**：`StartPage` + `HistoryPanel` + `FolderCompareModel` + `DetailWindow`。
4. **P1d**：四个短生命周期对话框。
5. **P1e**：`shell/main.cpp` 3 条 + `update_ui`。

### 7.4 界面层以外的三处

**(a) `core/src/fs/sync.cpp`（13 条中文）** — core 不能依赖 Qt，所以**改成错误码 + 原始诊断串**，由界面翻译：

```cpp
enum class SyncIssueCode : std::uint8_t {
  None, CreateTargetDirFailed, CopyFailed, ReplaceFailed, RecycleBinFailed,
  DeleteFailed, DeleteMissing, DirectoryNeedsExpansion,
  LeftMissing, RightMissing, SameRoots,
};
struct SyncPlanIssue { std::string relPath; SyncIssueCode code; std::string detail; };
struct SyncItemResult { std::string relPath; SyncAction action; bool ok;
                        SyncIssueCode code; std::string detail; };
```

`detail` 保留系统错误原文（`ec.message()`、`GetLastError()`），界面上拼成「复制失败：拒绝访问」这种形式：`t("error.sync.copy_failed") + "：" + detail`。日志里仍写完整英文/系统串，方便排障。

**(b) `updater/src/service.cpp`（11 条）** — 内核侧，同样改为码：

```cpp
enum class UpdateErrorCode { None, Timeout, NoServer, ManifestUnsigned, ManifestInvalid,
                             ManifestSignatureInvalid, UnknownKernelVersion,
                             CreateDirFailed, WriteFileFailed, DownloadFailed,
                             DownloadMismatch };
struct UpdateStatus { ...  UpdateErrorCode errorCode; QString errorDetail; };
```

`status.error` 保留为日志用的原始串；界面用 `errorCode` 取词。这是 `kernel_api.hpp` 的**追加字段**，按该文件头部的约定「Adding a member keeps the number」，`kApiVersion` 不升。

**(c) CLI** — 不动，保持英文。

---

## 8. 三种语言的内容从哪来

| 包 | 来源 | 工作量 |
|---|---|---|
| `zh-Hans` | 从现有 341 处字面量**抽取**，同时成为基准包与代码里键的唯一出处 | 迁移的一部分 |
| `zh-Hant` | 用 **OpenCC**（Apache-2.0）`s2twp` 从 `zh-Hans` 生成初稿，再人工过一遍术语 | 0.5–1 天 |
| `en` | 人工翻译 + 术语表 | 2–3 天 |

### 8.1 术语表（初版，需拍板）

| 中文 | English | 繁體 | 说明 |
|---|---|---|---|
| 对比 / 比较 | Compare / Comparison | 比對 | 动词 Compare，名词 Comparison；界面按钮统一 "Compare" |
| 文件夹对比 | Folder comparison | 資料夾比對 | |
| 文件对比 | File comparison | 檔案比對 | |
| 同步 | Sync | 同步 | 名词与动词同形 |
| 复制到右侧 | Copy to right | 複製到右側 | |
| 忽略规则 | Exclude rules | 忽略規則 | 不用 ignore，避免与"忽略更新"混淆 |
| 页签 | Tab | 頁籤 | 台湾用「分頁」亦可，暂定「頁籤」统一 |
| 开始页面 | Start page | 開始頁面 | |
| 历史对比 | Comparison history | 歷史比對 | |
| 详细对比 | Detailed comparison | 詳細比對 | |
| 差异 | Difference | 差異 | |
| 仅显示差异 | Only show differences | 僅顯示差異 | |
| 新建对比 | New comparison | 新增比對 | |
| 主键列 | Key column | 主鍵欄 | |
| 按位置对齐 | Align by position | 依位置對齊 | |

### 8.2 繁体不是简体转一下就行

- **词汇差异**：檔案/文件、資料夾/文件夹、比對/对比、滑鼠/鼠标。OpenCC 的 `s2twp` 会处理大部分短语，但「对比 → 比對」这类**产品术语**必须靠上面的表覆盖，脚本里用替换表强制。
- 首期 `zh-Hant` 实际采用：比對 / 資料夾 / 檔案 / 頁籤 / 開始頁面 / 歷史比對 / 詳細視窗 / 快速鍵 / 重新整理 / 資源回收筒 / 儲存格 / 活頁簿 / 執行緒 / 核心（kernel）。三处保留了对齐 Windows / Qt 官方译名的写法，**不算不一致**：
  - `picker.quick.documents` = 「文件」：Windows zh-TW 把 Documents 资料夹就叫「文件」，与「檔案 = file」同包共存（语境不同：一个是系统文件夹名，一个是文件类型）；
  - `kernel` 在繁体包里是「核心」，简体包里是「内核」——同一概念、各自语言的惯用词，不要求字形对齐；
  - 「頁籤」是我们自己的统一叫法；Qt 的 `qtbase_zh_TW` 把 tab 译作「分頁」，如果要与 Qt 自带控件完全同调，改这一个词即可（9 处）。
- **地区变体**：首期只出**台湾用语**一份 `zh-Hant`。香港用语（文件/檔案、鼠标/滑鼠 等取舍不同）以后可以作为 `zh-HK` 包单独加——这正是语言包模式的价值，不需要改代码。
- **审校标准**：术语一致 > 逐字忠实；标点全角；不出现简体专用字（着/著、发/發、后/後 这些必须逐条看）。

### 8.3 英文 + 长度

英文通常比中文长 30–50%，重点检查这些**定宽**位置：

- 工具栏按钮（`compareButton_`、`syncButton_` 等）；
- 状态栏三段文字（`countsLabel_`、`statsLabel_`、`message`）；
- 进度条固定宽 120 px 旁边的取消按钮；
- 语言菜单与「关于」对话框；
- 详细窗口顶部按钮组。

做法：迁移时顺手把按钮改用**最小宽度 + 自适应**，不要写死 `setFixedWidth`；英文包验收时逐屏截图对照（见 §10.4）。

### 8.4 字体

`theme.cpp:172-179` 的字体回退链现在是 `Segoe UI → Microsoft YaHei UI → Microsoft YaHei → Noto Sans CJK SC`。繁体场景需要补 `Microsoft JhengHei UI`（Windows 繁体标准字体）和 `Noto Sans CJK TC`；英文界面则让 `Segoe UI` 优先（现在的顺序已经是）。按语言调整的规则：中文（含繁体）把 CJK 字体放前面，英文把 `Segoe UI` 放前面，避免英文界面里出现中文字体的西文字形。

---

## 9. 语言包的分发、装载与用户扩展

### 9.1 官方三种语言

- 源文件放仓库 `src/ui-pack/i18n/*.json`（与 `theme/base.qss` 同级，同一个 `qt_add_resources` 规则）；
- CMake：`src/ui/CMakeLists.txt` 的 `qt_add_resources` 列表加三个 JSON，`BASE "../ui-pack"` 不变，自动获得内嵌兜底；
- 打包脚本（`scripts/package.ps1`）现有的 `Copy-Item $packSource $packStage -Recurse` 已经会带走它们，**不需要改**。

### 9.2 用户自加语言（文档要给到这一步）

1. 复制 `%PROGRAMFILES%/SuperCompare/ui-pack/i18n/en.json`（或从仓库拿），改名为 `xx.json`；
2. 改 `id` / `name` / `nameEn`（例如 `"id": "ja"`, `"name": "日本語"`）；
3. 逐条把 `strings` 的值换成自己的语言，**键不要动**；不确定的可以留空或删掉，会回落到中文；
4. 放到 `%LOCALAPPDATA%\SuperCompare\i18n\`；
5. 重新打开 **帮助 › 语言**（或重启），列表里就会出现「日本語」。

配套：

- 菜单里「打开语言包文件夹…」直接带用户到第 4 步的目录；
- 该目录放一个自动生成的 `README.txt`（格式说明 + 上表步骤 + 示例 3 行），避免用户要去翻文档；
- 校验脚本也能跑用户包：`scripts/check-i18n.ps1 -Pack <路径>` 输出缺键/占位符不匹配清单，用户自查。

### 9.3 Qt 自带控件的文字

Qt 的 `QMessageBox` 按钮、行编辑右键菜单、`QFileDialog` 等文字来自 `qtbase_<locale>.qm`，不属于我们的语言包。

- 打包时从 Qt kit 的 `translations/` 只复制需要的两三个文件到 `ui-pack/i18n/qt/`：`qtbase_zh_CN.qm`、`qtbase_zh_TW.qm`（英文是 Qt 的源语言，不需要文件）；
- `i18n::initialize()` 在设置语言后调用 `qtTranslationPath()` 装载对应的 `.qm`；找不到就跳过（Qt 控件显示英文，不影响我们自己的文字）；
- **开发构建**不复制这些文件（只有打包脚本复制），所以开发时 Qt 标准控件是英文——这属于预期行为，不写进 bug 清单；
- 许可证：这些是 Qt 发行版自带的翻译数据，已在 `THIRD_PARTY_NOTICES.md` 的 Qt 行覆盖，不新增条目；但 `ui-pack/legal/` 里的 Qt 许可证文件需要确认已随包分发（现有打包已包含 `LICENSE/NOTICE/THIRD_PARTY_NOTICES.md`）。
- 用户自加语言时，Qt 文字只能靠同名语言包内容自行承担（包里翻不了 Qt 的字符串），这一点写进 README.txt，避免期待落空。

### 9.4 脚本化：`--language <id>`

给 QA、截图脚本和端到端测试用的一条命令行入口：

```
SuperCompare.exe --language en                     # 开始页面直接是英文
SuperCompare.exe --left A --right B --language zh-Hant
```

它**不走存储偏好**：窗口先按用户设置（默认跟随系统）建好，然后在这批已经存在的窗口上执行一次语言切换——也就是「帮助 › 语言」走的同一条路径（装载 → `LanguageChange` 广播 → 各窗口 `retranslate()`）。因此它既是排障手段，也是**即时切换**的自动化验收点：窗口标题、菜单、工具栏、页签、列标题、状态栏和相对时间都必须在新语言下出现。程序不会改动 `QSettings` 里的选择。

### 9.5 `--diagnose` 的验证输出

在现有 `ui-pack:` 段落后面追加（`plugin.cpp` 的 `reportPack()`）：

```
language: zh-Hant (ui-pack/i18n/zh-Hant.json, 303 keys, 0 missing)
language-packs: zh-Hans (embedded, 303 keys) | zh-Hant (ui-pack, 303 keys) |
                en (embedded, 303 keys) | ja (user, 12/303 keys)
qt-translations: ui-pack/i18n/qt/qtbase_zh_TW.qm
```

这样「语言包生效了没有」不需要开界面就能验证，与现有 pack 验证方式一致。

---

## 10. 测试与验收

### 10.1 单元测试（新二进制 `supercompare_i18n_tests`，Qt Core + Catch2）

| 用例 | 断言 | 实现 |
|---|---|---|
| 正常包解析 | id/name/strings 全部读出，键数正确 | `language_pack_test.cpp` |
| 缺字段 / `format` 过高 / id 与文件名不一致 | 拒绝，带可读原因 | 同上 |
| BOM 容忍、空值视为缺失、坏 JSON 报位置 | 同上 | 同上 |
| 占位符比较 | `%1` 缺失/多余判不匹配 | 同上 |
| 目录扫描、优先级、坏用户包不遮挡官方包 | 用户 > ui-pack > 内嵌 | `language_resolve_test.cpp` |
| 回退链与 base 成环 | 当前 → base(≤3 跳) → `zh-Hans` → 键名 | 同上 |
| 官方包本身 | 三个包都能解析、键集合一致、占位符一致 | `packs_test.cpp`（直接读仓库里的 JSON） |

### 10.2 `scripts/check-i18n.ps1`（进 CI）

1. 从 `src/ui/**`、`src/shell/**` 提取所有 `t("...")` 键；
2. 与 `src/ui-pack/i18n/zh-Hans.json` 对比：**代码里有、包里没有** → 错误退出；**包里有、代码里没用** → 警告（允许保留，便于版本回滚）；
3. 每个官方包：键集合必须等于基准包；每个键的 `%n` 占位符集合与基准一致；值为空 → 错误；
4. 扫描界面层含 CJK 的字符串字面量（排除注释与白名单），命中即错误——防止新代码绕过语言包；
5. `-Pack <file>` 模式给用户自查用，只输出报告，不修改文件。

### 10.3 手动验收清单

- [ ] 帮助 › 语言 出现在正确位置，三项内建 + 用户包都在；
- [ ] 切到 English：菜单、工具栏、开始页面、树列、详细页签、四个对话框全部英文，无中文残留；
- [ ] 切到 繁體中文：同上，且术语符合 §8.1；
- [ ] 「跟随系统」勾选后重启：英文系统起英文，中文系统起中文；手动选语言后重启保持；
- [ ] 英文下界面不出现文字截断/换行错乱（重点：工具栏、状态栏、详细窗口顶部）；
- [ ] 打开中的主窗口/开始页面在切换后立即刷新，扫描/同步进行中不被打断；
- [ ] 放一个只有 10 条翻译的 `ja.json`：菜单出现「日本語」，未翻译部分回落中文而非空白；
- [ ] 放一个坏 JSON：该语言不出现在菜单，程序正常启动，`--diagnose` 说明原因；
- [ ] `--diagnose` 四行语言信息正确；
- [ ] 同步失败项、更新失败提示是当前语言（§7.4）；
- [ ] 三种语言下深色/浅色主题、快捷键表都正常。

---

## 11. 打包与更新

| 环节 | 改动 |
|---|---|
| `src/ui/CMakeLists.txt` | 链 `SuperCompare::i18n`；`qt_add_resources` 增加三个 JSON（内嵌兜底），POST_BUILD 镜像 `ui-pack` 时自动带上 |
| `src/shell/CMakeLists.txt` | 链 `SuperCompare::i18n`；把三个 JSON 内嵌进启动器——「找不到界面模块」这句提示在模块存在之前就要显示 |
| `src/i18n/CMakeLists.txt` | 新静态库（AUTOMOC 打开，`language_manager.hpp` 里有 `Q_OBJECT`） |
| `scripts/package.ps1` | 按各包的 `qtTranslation` 从 kit 的 `translations/` 复制所需 `qtbase_*.qm` 到 `ui-pack/i18n/qt/`；`ui-pack` 整体复制已覆盖 JSON |
| 更新包（ui-*.zip） | 语言包是数据，随 `ui-pack` 一起热更新——**不需要新机制**，`DESIGN_UPDATE.md` 的「界面数据包」本来就把「翻译」列进去了 |
| 用户包 | 在 `%LOCALAPPDATA%`，更新删除/替换 `ui-pack` 不影响；界面更新后如果键名有增删，用户包按 §4.4 回落，不会白屏 |
| `--diagnose` | §9.4（实现为 `sc::i18n::diagnosticReport()`） |
| 版本 | 新增语言属于功能，按 SemVer 出 **0.23.0** |

> 开发构建不复制 Qt 的 `.qm`（没有打包脚本那一步），所以开发时消息框按钮仍是英文；`--diagnose` 的 `qt-translation: (none)` 就是这一状态。

---

## 12. 任务拆分与工作量

| 阶段 | 内容 | 产出 |
|---|---|---|
| **P0 基建** | `src/i18n` 库、JSON 格式、发现/回退/持久化、3 个测试文件、`check-i18n.ps1` | 库 + 测试 + 脚本 |
| **P1 迁移** | MainWindow(116) → StartPage/History/FolderModel/Detail(109) → 四个对话框(115) → shell(3)；5 个长驻类的 `retranslate()`；core/updater 改错误码 | 界面层不再有用户可见中文 |
| **P2 翻译** | zh-Hans 基准包定稿（322 键）、zh-Hant（台湾用语）、en | 三个官方包 |
| **P3 收尾** | 帮助 › 语言、打包脚本、`--diagnose`、README/CHANGELOG、手动验收 | 可发布 |

规模参考（0.1 稿的估算，实际按此执行）：368 处字面量、303 条去重文本 → **322 个键**；代码改动集中在 10 个界面文件 + 2 个内核文件。关键路径是 **MainWindow**（116 键 + 菜单重建 + `retranslate()`）与 **英文包质量**。

---

## 13. 风险

| 风险 | 影响 | 应对 |
|---|---|---|
| 迁移期漏掉字符串，英文界面夹中文 | 观感差，但功能无碍 | `check-i18n.ps1` 扫 CJK 字面量；英文包验收逐屏截图 |
| `retranslate()` 覆盖面漏 | 切语言后个别控件仍是旧语言 | 只有 5 个长驻类需要写；验收清单里每类都点一遍 |
| 键名设计不当导致后期重命名 | 三份包都要改 | 首期一次性把 303 键按 §4.6 定稿并评审；重命名用脚本批量替换 |
| 英文过长导致布局挤压 | 工具栏/状态栏截断 | 去掉写死的 `setFixedWidth`，按最小宽度布局（§8.3） |
| 用户包 key 过期 | 回落到中文 | 回退链 + `--diagnose` 里的「missing」计数 + 校验脚本 |
| 界面更新把用户包删掉 | 翻译丢失 | 用户包放 `%LOCALAPPDATA%`（§2.3），并写进更新说明 |
| 繁体用词不符台湾/香港习惯 | 观感 | 首期只承诺台湾用语；香港作为 `zh-HK` 包后续补 |
| 启用 `%1` 占位符时翻译写错位置 | 文案错乱 | 校验脚本比较占位符集合；运行期不再校验（成本不值得） |
| 两个 i18n 实例行为不一致 | 启动器提示语言与实际界面不一致 | 启动器只用它自己的 3 条启动期提示；语言偏好以 `QSettings` 为唯一真相（§5.1） |

---

## 14. 决策记录与遗留项

### 14.1 已拍板（2026-12-11）

| # | 问题 | 结论 |
|---|---|---|
| 1 | 包格式 | **JSON 键值包**（不是 Qt `.ts/.qm`） |
| 2 | 切换方式 | **即时生效**：`LanguageChange` 广播 + 各长驻窗口 `retranslate()` |
| 3 | 默认语言 | **跟随系统**；系统语言没有对应官方包时用 **英文** |
| 4 | 开始页面入口 | **不做**：安装与首次启动已跟随系统，主窗口「帮助 › 语言」是唯一切换入口 |
| 5 | 用户包目录 | `%LOCALAPPDATA%\SuperCompare\i18n\`（`ui-pack/` 会被界面更新整体替换） |
| 6 | Qt 自带翻译 | 打包时按各包的 `qtTranslation` 复制 `qtbase_*.qm` 进 `ui-pack/i18n/qt/` |
| 7 | 术语 | 见 §8.1 的术语表（Compare / Sync / Exclude rules / Tab / Start page …），三份包必须一致 |

### 14.2 遗留 / 后续

1. **香港用语**：首期 `zh-Hant` 是台湾用语；`zh-HK` 可以作为用户级语言包先提供，成熟后再转为官方包（纯数据，不改代码）。
2. **右到左排版**：包格式与查找不受影响，但镜像布局、图标方向、数字/日期格式未验证，属于新里程碑。
3. **复数形式**：英文暂不使用单复数变形（文案已按「不受数量影响」的写法组织）；需要时把 `format` 升到 2，键值可写 `{"one": …, "other": …}`。
4. **详细窗口的横幅提示**：`tableUnavailableNote_` 在加载时生成，切换语言后要等重新加载才更新；同一窗口的工具栏、汇总、页签标题都是即时的（见各 `retranslate()`）。
5. **文档本地化**：README / CHANGELOG / 本设计文档目前只有中文（README 另有英文版），与界面语言解耦。
