# SuperCompare 基础设计方案

| | |
|---|---|
| 版本 | 0.1（草案） |
| 日期 | 2026-11-12 |
| 状态 | 待评审 |
| 作者 | 江忠毅 |

---

## 1. 定位

一个**桌面端对比工具**，两条主线：

1. **文件夹对比**——像 Beyond Compare 那样，快速判断左右两棵目录树的差异，并按需同步。
2. **文件对比**——重点不是代码，而是**表格类文件（CSV / Excel）**：列可乱序、行可增删改，要能看清"哪一行哪一列、从什么变成了什么"。

### 核心场景

| 场景 | 用户真正想要的 |
|---|---|
| 两个版本发布包 / 备份目录对账 | 3 秒内知道"哪些文件新增、删除、改动"，能一键同步 |
| 两份业务数据表核对（财务、库存、导出报表） | 行级对齐 + 单元格级高亮，而不是整行红黄绿 |
| 配置/日志/脚本抽查 | 顺手看文本差异，不必开编辑器 |

### v1 明确不做（防止范围失控）

- ❌ 三方合并 / 冲突解决（M5 之后）
- ❌ 直接在对比视图里编辑文件并保存（只读 + 复制/同步）
- ❌ 二进制/图片/PDF 的结构化对比（只显示"不同"和十六进制视图）
- ❌ 云同步、版本库集成、协作
- ❌ 插件市场

---

## 2. 关键假设（需要确认）

| # | 假设 | 若不成立的影响 |
|---|---|---|
| A1 | 主力语言 **C++20**，UI 用 **Qt 6.8 LTS** | 若你更熟 Python，走 PySide6 方案，架构不变但性能与打包策略要改（见 §3.4） |
| A2 | 平台优先级 **Windows > macOS > Linux** | 若 Linux 优先，需重新评估安装包与字体策略 |
| A3 | 单文件最大 **2 GB**、表格最大 **100 万行 × 50 列** | 若经常处理 GB 级 CSV，索引/懒加载设计必须前置到 M1 |
| A4 | 一次对比的目录规模 **≤ 100 万文件** | 超过则必须先落 SQLite 索引，内存树会吃光 |
| A5 | 个人开发，节奏按里程碑推进 | 团队协作则需补代码规范与 CI 门禁 |

---

## 3. 技术选型

### 3.1 UI：Qt Widgets 还是 Qt Quick？

你要求"时下流行的界面样式"。两者的差距**不在能不能做得好看，而在成本落在哪里**：

| 维度 | Qt Widgets | Qt Quick / QML |
|---|---|---|
| 现代外观（圆角、阴影、动效、主题切换） | 中（QSS + 少量自绘，动效偏弱） | **低**（声明式，设计令牌天然契合） |
| 大数据表格性能 | **好**（`QAbstractItemModel` + 虚拟化成熟） | 好（Qt 6 `TableView` 已虚拟化） |
| 文本选区和逐字符高亮 | **成熟**（`QTextLayout` / `QPlainTextEdit`） | 需自研，是主要风险 |
| diff 视图的像素级对齐与同步滚动 | **容易** | 需要额外工作 |
| 迭代速度 | 中（改样式常要重编译） | 高（热重载） |
| 打包体积 | **小**（~40 MB） | 中（~60 MB，带 QML 运行时） |

**结论：Qt Widgets + 一套设计令牌（Design Tokens）+ 关键区域自绘。**

理由：这个产品的价值 80% 在**对比结果的呈现精度**（逐字符高亮、双栏同步、单元格级标注），而不是转场动画。QML 能做得很漂亮，但 diff 视图最后仍要落到 C++ 自绘层，等于两套技术栈都要付成本。QSS 完全能满足"现代感"——真正决定观感的是间距节奏、字体层级、状态色，这些是**设计和令牌**问题，不是渲染引擎问题。

> 架构上把 UI 层隔离干净（§4），将来若要换 QML 外壳，只换 `src/ui/`，`core` 不动。这条作为 **ADR-001** 记录下来。

### 3.2 核心：纯 C++20，**不依赖 Qt**

`src/core/` 只用标准库 + 三个轻量依赖。这是本项目最重要的架构决策：

- 核心可被 CLI 直接复用，不拖 GUI 依赖；
- 单元测试不需要 `QApplication`，跑得快；
- 将来做 Web/WASM 版或换 UI 框架，核心资产不浪费。

### 3.3 构建与依赖

- **CMake ≥ 3.24** + **vcpkg manifest**（`vcpkg.json`），依赖版本锁定在仓库里。
- 编译器：MSVC 2022 / Clang 17 / GCC 13。
- CI：GitHub Actions，三平台矩阵，跑单测 + 基准回归。

### 3.4 依赖清单（已核对许可证）

| 依赖 | 用途 | 许可证 | 备注 |
|---|---|---|---|
| Qt 6.8 LTS（Widgets、Core、Gui） | UI 框架 | LGPL-3.0 / 商业 | **动态链接**即可闭源分发；静态链接必须买商业许可（见 §12.1） |
| QXlsx 1.5.x | 读写 .xlsx | **MIT** ✅ | 大文件内存偏高，作为 v1 后端 |
| OpenXLSX 0.3.x | .xlsx 备选后端 | **BSD-3-Clause** ✅ | 需要流式解析时切换（§7.2） |
| pugixml | 直接解析 sheet XML | MIT ✅ | 流式后端备用 |
| minizip-ng | 解 .xlsx 容器（zip） | zlib ✅ | |
| xxHash (XXH3) | 文件/行内容指纹 | BSD-2-Clause ✅ | 比 CRC32 快一个量级 |
| BLAKE3（可选） | 需要抗碰撞时 | CC0-1.0 / Apache-2.0 ✅ | v1 可不上 |
| utf8proc 或 ICU | Unicode 归一化（NFKC）、全半角 | MIT / Unicode ✅ | 归一化对表格列名匹配很关键 |
| Catch2 v3 | 单元测试 | BSL-1.0 ✅ | |
| SQLite（M2 可选） | 扫描结果缓存 | Public Domain ✅ | |

> 许可证全部在 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) 白名单内，无 copyleft 传染风险。

---

## 4. 架构

```
┌──────────────────────────────────────────────────────────┐
│  src/ui/     Qt Widgets 外壳（唯一依赖 Qt 的地方）          │
│  MainWindow · CompareView · TableDiffView · Theme · Session│
└───────────────────────┬──────────────────────────────────┘
                        │ 只通过 core 的抽象接口交互
┌───────────────────────▼──────────────────────────────────┐
│  src/core/   纯 C++20，零 Qt 依赖                          │
│                                                            │
│  fs/      扫描 · 指纹 · 路径规范化                          │
│  text/    编码探测 · 行切分 · Myers/Patience diff           │
│  table/   CSV/XLSX 读取 · 列对齐 · 行对齐 · 单元格 diff      │
│  model/   Session · Report · 差异汇总                       │
└───────────────────────┬──────────────────────────────────┘
                        │
┌───────────────────────▼──────────────────────────────────┐
│  src/cli/   无 GUI 的可执行文件（CI / 脚本 / 自动化对账）    │
└──────────────────────────────────────────────────────────┘
```

### 目录结构

```
SuperCompare/
├─ CMakeLists.txt
├─ vcpkg.json
├─ src/
│  ├─ core/
│  │  ├─ fs/{scan, fingerprint, path_rules, file_ops}
│  │  ├─ text/{encoding, line_index, diff_myers, diff_patience}
│  │  ├─ table/{csv_reader, xlsx_reader, column_align, row_align, cell_diff}
│  │  └─ model/{session, report, summary}
│  ├─ ui/
│  │  ├─ app/       main.cpp, MainWindow
│  │  ├─ views/     FolderCompareView, TableDiffView, TextDiffView
│  │  ├─ widgets/   自定义绘制组件
│  │  └─ theme/     tokens.h, dark.qss, light.qss
│  └─ cli/          main.cpp
├─ tests/{unit, integration, fixtures}
├─ docs/{DESIGN.md, adr/}
└─ third-party/
```

### 线程模型

- **扫描 / 解析 / diff 全部在 worker 线程**，UI 线程零阻塞。
- 核心层不碰信号槽：暴露 `IProgressSink` + `std::stop_token`，UI 侧用 `QThread` 包装并转成信号。
- 数据回传一律**批量**（例如每 4096 条一帧），避免每文件一次 `QueuedConnection` 把事件循环打爆——这是大目录下 UI 卡顿的最常见原因。

---

## 5. 核心接口（草案）

```cpp
// ---- fs ----
enum class EntryStatus {
  Same, Different, LeftOnly, RightOnly, Newer, Older, Filtered, Error, Pending
};

struct Entry {
  std::string relPath;        // 相对根，统一 '/'
  std::uint64_t sizeL, sizeR;
  std::int64_t  mtimeL, mtimeR;   // 纳秒
  EntryStatus   status;
};

class IFolderIndex {                 // 扁平存储，1M 文件不产生 1M 次堆分配
public:
  virtual ~IFolderIndex() = default;
  virtual std::size_t size() const = 0;
  virtual const Entry& at(std::size_t i) const = 0;
  virtual std::vector<std::size_t> children(std::size_t dir) const = 0;
};

struct ScanOptions {
  std::size_t threads = 0;          // 0 = 自动
  bool followSymlinks = false;
  bool ignoreCase = false;
  std::chrono::seconds mtimeTolerance{2};   // FAT/exFAT 精度
  PathRules filters;                // include/exclude glob
};

class IFolderScanner {
public:
  virtual ~IFolderScanner() = default;
  virtual std::unique_ptr<IFolderIndex>
  scan(const std::filesystem::path& left,
       const std::filesystem::path& right,
       const ScanOptions&, IProgressSink&) = 0;
};
```

```cpp
// ---- table ----
class IWorkbookReader {              // QXlsx 后端 / 流式后端都实现它
public:
  virtual ~IWorkbookReader() = default;
  virtual std::vector<SheetInfo> sheets() const = 0;
  virtual std::unique_ptr<SheetCursor> open(std::size_t sheet) = 0;
};

struct CellValue {                   // 保留"原始值"以便类型感知比较
  enum class Kind { Empty, Number, Text, Bool, Date, Error } kind;
  double      num = 0;
  std::string text;
  std::int64_t dateSerial = 0;
  bool        hasFormula = false;
  std::string formula;
};

struct TableDiff {
  std::vector<ColumnMap> columns;    // 左列 ↔ 右列，含"仅左/仅右"
  std::vector<RowPair>   rows;       // {leftIdx?, rightIdx?, vector<CellDiff>}
  Summary                summary;    // 新增/删除/修改行数、改动单元格数
};
```

关键点：`TableDiff` **不持有全部单元格内容**，只持有行号对和"哪几列不同"的位图；具体值在渲染时按需从 `SheetCursor` 取。这是 100 万行不爆内存的前提。

---

## 6. 文件夹对比

### 6.1 三级指纹流水线（"快"的来源）

```
存在性 → 大小 → 修改时间(带容差) → 内容哈希 → 结构/字节 diff
   ↑ 元数据阶段，只读 stat，不读内容          ↑ 按需触发
```

| 级别 | 读取量 | 判定 |
|---|---|---|
| L0 存在性 | 目录项 | 仅一侧存在 → `LeftOnly` / `RightOnly` |
| L1 大小 | `stat` | 大小不同 → `Different`（**无需读内容**） |
| L2 mtime | `stat` | 大小相同但时间不同 → `Newer`/`Older`（可配置为"疑似不同"） |
| L3 哈希 | 读全文件 | 用户显式要求"精确比较"，或 L2 判定冲突时 |
| L4 内容 diff | 读全文件 | 打开具体条目时 |

默认策略是 **L0–L2**，这就是 Beyond Compare 默认"快速比较"的本质：**绝大多数差异在 stat 阶段就能判死**。L3/L4 只在用户点开或显式要求时才跑，且带进度与取消。

### 6.2 并行扫描设计

- 目录枚举是 **IO 密集**，线程数取 `min(4 × cores, 32)`；SSD/NVMe 上调，机械盘下调（顺序读更有利）。
- 用**单一工作队列 + 原子计数**，而不是为每个目录建 task，避免调度开销。
- 路径字符串放进 **arena（连续内存块）+ 段内偏移**，避免 100 万次 `std::string` 分配；父子关系用索引而非指针。
- Windows 长路径（>260）统一加 `\\?\` 前缀；`CreateFileW` + `FILE_FLAG_BACKUP_SEMANTICS` 处理目录。
- 符号链接默认**不跟随**（防环），跟随时维护 `(dev, ino)` 已访问集合。

### 6.3 性能目标

| 场景 | 目标（NVMe + 冷缓存） |
|---|---|
| 1 万文件元数据扫描 | < 300 ms |
| 10 万文件元数据扫描 | < 2 s |
| 100 万文件元数据扫描 | < 20 s |
| 1 万文件 XXH3 全量哈希 | < 5 s |
| 结果树首屏可交互 | < 100 ms（扫描开始即可滚动，增量填充） |

> 达标手段：扫描过程中就**增量推送**树节点，不等全部完成。用户感知的"快"是首屏时间，不是总时长。

### 6.4 状态与配色（语义固定，颜色可换肤）

| 状态 | 语义 | 默认色 |
|---|---|---|
| `Same` | 一致 | 无底色 |
| `Different` | 内容不同 | 红 |
| `Newer` / `Older` | 仅时间戳不同 | 琥珀 |
| `LeftOnly` | 仅左侧存在 | 蓝 |
| `RightOnly` | 仅右侧存在 | 紫 |
| `Error` | 权限/读取失败 | 灰 + 感叹号 |

---

## 7. 表格对比（产品差异化的核心）

### 7.1 格式支持矩阵

| 格式 | v1 | 手段 |
|---|---|---|
| `.csv` / `.tsv` / `.txt` 分隔符 | ✅ | 自研解析器（RFC 4180 + 嗅探） |
| `.xlsx` | ✅ | QXlsx |
| `.xls`（Excel 97-2003 二进制） | ⬜ M4 | 调 LibreOffice headless 转 xlsx，或不做 |
| `.ods` | ⬜ 不做 | 市场占比低 |
| 剪贴板粘贴表格 | ✅ M3 | 直接进 `SheetCursor` 内存实现 |

### 7.2 读取层：编码与格式的坑

- **编码探测顺序**：BOM → UTF-8 严格校验 → 失败则 GB18030 试解码（中文业务数据 90% 是这两个）。不要用"猜"的统计式探测，误判成本高于收益。
- **分隔符嗅探**：对前 20 行分别按 `, ; \t |` 切分，取"每行列数最一致且 >1"的那个。
- **行尾**：CRLF / LF / CR 三种都要认；单行内嵌换行由引号包裹处理。
- **xlsx 的坑**（必须写进测试用例）：
  - 数值一律是 IEEE double，Excel 本身只有 15 位有效数字 → 比较要带容差，默认 `1e-9` 相对误差。
  - **日期是 serial number**，要靠 `numFmt` 才能还原成日期显示；还要处理 `date1904` 标志。
  - 公式单元格：XML 里同时有 `<f>`（公式）和 `<v>`（缓存值）。缓存值可能是**过期**的（文件没被 Excel 重算过）→ 必须提供"比较值 / 比较公式 / 两者都看"三档。
  - 合并单元格、隐藏行列、共享字符串表（`sharedStrings.xml`）。
  - 大文件（>10 万行）QXlsx 会把整个 sheet 读进内存 → 到 M3 若实测内存超 1 GB，切换 `pugixml` + `minizip` 的 SAX 流式后端（`IWorkbookReader` 已抽象，切换成本可控）。

### 7.3 列对齐：按表头名，而不是按位置

这是相对 Beyond Compare 的关键改进——**列顺序变了但数据没变，不应该被判为"全表不同"**。

```
左: [ID, 姓名, 金额, 日期]
右: [ID, 金额, 姓名, 日期]     ← 列移动
```

算法：
1. 表头归一化（trim、NFKC 全半角统一、大小写折叠）。
2. 精确匹配 → 剩余列做模糊匹配（归一化编辑距离 > 0.85）。
3. 仍未匹配 → 标记为 `仅左列` / `仅右列`。
4. 输出 `ColumnMap`，并把"列已移动"作为**提示**而非差异。

若无表头，退化为按位置对齐（并在 UI 上明说）。

### 7.4 行对齐：主键优先，LCS 兜底

```
有唯一键？ ── 是 ──→ 按 key 做 hash join，O(n)
     │
     否
     ↓
行签名 LCS（相同行先配对，O(n·m) 需剪枝）
     ↓
剩余行做"相似行"匹配（相似度阈值，识别"修改"而非"删+增"）
```

- **唯一键自动检测**：某列在两侧都无重复、且两侧值集合重叠率 > 80% → 提议为主键，UI 允许用户改。
- 无键时，先按**整行哈希**做 LCS（等价于 `diff` 的行匹配），再对"删除段 vs 新增段"做基于单元格相似度的配对，避免把"改了一个字段的一行"显示成"删一行 + 增一行"。
- 表格也走**懒加载**：`TableDiff` 只存行号对 + 差异位图，单元格内容渲染时再取（§5）。

### 7.5 单元格 diff：类型感知

| 类型 | 比较规则 | 可配置项 |
|---|---|---|
| 数值 | 相对容差 `1e-9` | 容差、是否比较显示格式 |
| 文本 | NFKC 归一化后逐字符 | 忽略大小写 / 忽略首尾空格 / 忽略全半角 |
| 日期 | 比较 serial，或比较格式化后的字符串 | 时区、格式 |
| 布尔 | 直接比 | — |
| 空 vs `""` | 默认视为**不同** | 可开关 |
| 公式 | 按公式文本 或 按缓存值 | 三档模式 |

差异定位到**单元格内字符区间**（仅当单元格被聚焦时计算，避免全表逐字符 diff 的开销）。

### 7.6 呈现

- 左右两个虚拟化网格，**行高联动、列宽独立**（列宽不联动才符合表格直觉）。
- 行级：新增绿、删除红、修改琥珀、仅一侧存在则整行淡色。
- 单元格级：背景高亮 + 字符级差异下划线。
- 顶部汇总条：`12 行新增 · 3 行删除 · 45 行修改（共 87 个单元格）`，点击可过滤。
- 导出：HTML（带配色）/ CSV（仅差异清单：行号、列名、左值、右值）。

---

## 8. 文本对比（基础能力，别省）

表格是主打，但用户一定会顺手点开 `.json` / `.log` / `.py`。

- 行级：**Myers O(ND)** + 线性空间变体；行数 > 50 万时自动降级为 **Patience diff**（结果更可读，且最坏情况可控）。
- 词级：仅在改动行内做，避免全文件词级 diff。
- 与表格共用 `Hunk` 模型，UI 复用同一套"双栏 + 同步滚动"组件。
- 语法高亮：v1 只做关键字/数字/字符串的轻量着色（自研，避免引入 KSyntaxHighlighting 的 LGPL 复杂度）；M4 再评估 tree-sitter（MIT）。

---

## 9. UI 与交互

### 9.1 布局

```
┌──────────────────────────────────────────────────────────────┐
│ [文件夹▾]  D:\v1\release        ⇄     D:\v2\release    [对比] │
├──────────────────────────────────────────────────────────────┤
│ 过滤器: *.dll; !*.pdb        ☐ 忽略时间戳   ☐ 递归子目录       │
├───────────────────────────────┬──────────────────────────────┤
│ 名称        大小    时间  状态 │ 名称        大小    时间  状态 │
│ ├ assets/                     │ ├ assets/                    │
│ │  └ logo.png  12K  11-01  ≠  │ │  └ logo.png  14K  11-02  ≠  │
│ ├ app.exe    48M  11-01  +    │ │                              │
├───────────────────────────────┴──────────────────────────────┤
│ 共 1,204 · 相同 1,180 · 不同 18 · 仅左 5 · 仅右 1   [导出报告] │
└──────────────────────────────────────────────────────────────┘
```

### 9.2 设计令牌（"现代感"的真正来源）

8px 间距栅格；13px 界面字号 / 12px 等宽（Cascadia Code、JetBrains Mono，OFL 字体）；6px 圆角；1px 描边；深色为默认。

| 令牌 | 深色 | 浅色 |
|---|---|---|
| `bg` | `#1E1F22` | `#FFFFFF` |
| `surface` | `#2B2D30` | `#F7F8FA` |
| `border` | `#3C3F41` | `#E3E5E8` |
| `text` | `#DFE1E5` | `#1F2328` |
| `accent` | `#4C8DFF` | `#0A66D6` |
| `diff-add` | `rgba(46,160,67,.18)` | `rgba(46,160,67,.14)` |
| `diff-del` | `rgba(248,81,73,.18)` | `rgba(248,81,73,.14)` |
| `diff-mod` | `rgba(210,153,34,.20)` | `rgba(210,153,34,.16)` |

全部走 `theme/tokens.h` + QSS 变量替换，换肤=换一个 token 文件，不在控件里写死颜色。

### 9.3 键盘优先（这类工具的用户都是键盘党）

| 快捷键 | 动作 |
|---|---|
| `F5` | 重新对比 |
| `F6` | 左右互换 |
| `Alt+→` / `Alt+←` | 复制当前项到右侧 / 左侧 |
| `Alt+↓` | 跳到下一处差异 |
| `Space` | 标记/取消标记（用于批量同步） |
| `Ctrl+F` | 过滤器聚焦 |
| `Ctrl+E` | 导出报告 |

### 9.4 会话

`.scsession`（JSON）：左右根路径、比较模式、过滤器、列映射、主键列、窗口布局。启动页列出最近会话——这是 Beyond Compare 的高频功能，成本极低。

---

## 10. 里程碑

| 阶段 | 内容 | 验收标准 |
|---|---|---|
| **M0**（1–2 周） | 工程骨架、主题系统、文件夹扫描 + 树视图、快速比较（L0–L2） | 10 万文件 < 2 s，UI 全程可交互；状态色正确 |
| **M1** | 内容哈希、复制/同步、过滤器、会话、CLI 雏形 | `sc --left A --right B --exit-code` 可用于 CI；复制有 dry-run |
| **M2** | 文本 diff 视图（Myers/Patience）、逐字符高亮、下一处差异跳转 | 100 MB 文本 1 s 内出首屏，滚动 60 fps |
| **M3** | CSV/XLSX 解析、列对齐、行对齐、单元格 diff、表格视图、报告导出 | 10 万行 × 20 列对比 < 3 s；列乱序不误报；内存 < 800 MB |
| **M4** | 大文件流式后端、`.xls`、安装包、About 页显示 LICENSE/NOTICE | 安装包内含 `LICENSE`/`NOTICE`/`THIRD_PARTY_NOTICES.md` |

---

## 11. 风险与对策

| 风险 | 影响 | 对策 |
|---|---|---|
| **Qt LGPL-3.0 合规** | 若静态链接，闭源分发即违约 | 一律**动态链接**，安装包附带 LGPL 文本与 Qt 源码获取方式；不修改 Qt 源码。若将来要单文件免安装，需评估商业许可 |
| xlsx 内存爆炸 | 10 万行以上 OOM | `IWorkbookReader` 抽象 + SAX 流式后端（M4 前置条件） |
| 编码误判 | 中文 CSV 全乱码 | 只走 BOM → UTF-8 → GB18030 三步，UI 提供手动覆盖 |
| 大目录扫描被 UI 拖慢 | 首屏卡死 | 批量推送 + 增量填充；禁止逐文件发信号 |
| Windows 长路径/权限 | 扫描中断 | `\\?\` 前缀；单条错误记 `Error` 不中断整体 |
| 杀毒软件扫描放大 IO | 首次扫描慢数倍 | 文档说明 + 提供"扫描缓存"（SQLite，M2） |

---

## 12. 待确认

1. **语言**：C++20/Qt 还是你更想用 Python/PySide6？后者上手快，但 100 万行解析与打包（Nuitka）会明显吃力。
2. **`.xls` 旧格式**是否必须支持？（决定要不要引入 LibreOffice 依赖）
3. 是否接受**只读对比 + 复制**，不在视图内直接编辑？
4. 有没有**商业闭源版**计划？（影响 Qt 是否允许静态链接、以及是否需要 CLA）
5. 平台优先级确认：Windows 先做，macOS/Linux 同期还是延后？
