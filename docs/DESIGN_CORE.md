# SuperCompare 核心代码设计：文件夹扫描与对比引擎（M0）

| | |
|---|---|
| 版本 | 0.1（草案） |
| 日期 | 2026-11-13 |
| 状态 | 待评审，评审通过后进入编码 |
| 作者 | 江忠毅 |
| 上级文档 | [DESIGN.md](DESIGN.md) |

---

## 1. 这份文档解决什么

[DESIGN.md](DESIGN.md) 定的是**方向和约束**（做什么、为什么、性能预算）。这份文档定的是**实现结构**：数据结构长什么样、分几个阶段、每个阶段的确切输入输出、线程怎么协作、测试怎么覆盖。目标是评审通过后可以直接照着写代码。

范围只到 **M0**：扫描两侧目录、判定差异（L0–L2）、产出可供 UI 渲染的结果树。**不包含**：内容哈希（M1）、文本 diff（M2）、表格 diff（M3）。

> 本文件中的接口与枚举为**最终定义**，取代 DESIGN.md §5 的初稿。

---

## 2. 模块与文件清单

```
src/core/
├─ include/supercompare/
│  ├─ fs/
│  │  ├─ types.hpp          EntryStatus / EntryKind / Entry / ScanOptions
│  │  ├─ path_arena.hpp     路径字符串池（分块，无锁写入）
│  │  ├─ path_compare.hpp   按路径段比较（大小写可选）
│  │  ├─ filter.hpp         include/exclude glob 规则
│  │  ├─ scan_result.hpp    ScanResult：结果树 + 平坦数组
│  │  └─ scanner.hpp        FolderScanner：对外的唯一入口
│  └─ util/
│     ├─ progress.hpp       IProgressSink
│     └─ expected.hpp       轻量错误处理（C++23 前用最小实现）
└─ src/fs/
   ├─ path_arena.cpp
   ├─ path_compare.cpp
   ├─ filter.cpp
   ├─ scan_result.cpp
   ├─ enumerate.cpp     ← 阶段一：并行枚举
   ├─ merge.cpp         ← 阶段二：归并判定
   ├─ build_tree.cpp    ← 阶段三：建树与聚合
   └─ platform_win.cpp  平台相关（长路径、重解析点）
```

`enumerate/merge/build_tree` 三个 `.cpp` 各自只暴露一个内部函数，互不依赖——这是为了每个阶段能独立单测。

---

## 3. 数据流：三个阶段

```
  左根路径                     右根路径
     │                           │
     ▼                           ▼
┌─────────────┐            ┌─────────────┐
│ 阶段一 枚举  │            │ 阶段一 枚举  │   并行，线程池
│ enumerate() │            │ enumerate() │   产出平坦 FileRecord
└──────┬──────┘            └──────┬──────┘
       │  vector<FileRecord>      │
       │  (各自已按路径排序)        │
       └───────────┬──────────────┘
                   ▼
            ┌─────────────┐
            │ 阶段二 归并  │  双指针归并 + 状态判定
            │ merge()     │  产出平坦行（含左右属性）
            └──────┬──────┘
                   ▼
            ┌─────────────┐
            │ 阶段三 建树  │  栈法构造层级 + 目录状态聚合
            │ build_tree()│  产出 ScanResult
            └──────┬──────┘
                   ▼
              UI / CLI 渲染
```

**为什么分三阶段而不是一次遍历**：每个阶段都能独立测试和基准测量。尤其是"判定逻辑"——那是一张纯函数表，可以穷举单测，不需要碰文件系统。

---

## 4. 数据结构与内存布局

M0 的硬约束是 **100 万文件**，所以不能用"每个文件一个 `std::string` + 一个 `struct`"的直觉写法——那是 100 万次堆分配，光分配就要几秒。

### 4.1 路径字符串池 `PathArena`

```cpp
class PathArena {
public:
  // 追加一条路径，返回全局唯一偏移。非线程安全——调用方负责串行或分块移交。
  uint64_t append(std::string_view path);

  // 移交一个线程本地池的全部 chunk，base 为该池的全局起始偏移。
  void adopt(std::vector<std::unique_ptr<char[]>> chunks, uint64_t base);

  std::string_view view(uint64_t offset, uint32_t length) const noexcept;

private:
  static constexpr size_t kChunkSize = 4u << 20;  // 4 MB
  struct Chunk { std::unique_ptr<char[]> data; size_t used; };
  std::vector<Chunk> chunks_;
};
```

要点：

- **分块（4 MB）而非单块 `vector`**：单块增长到 100 MB 时会整体拷贝，代价不可接受。
- **偏移 + 长度**访问，不返回 `const char*`（chunk 可能因后续追加而在 `vector` 里搬移，指针会失效；偏移不会）。
- **写入无锁**：每个 worker 线程持有本地 `PathArena`，枚举结束后 `adopt()` 移交，全局偏移单调递增。避免全局锁。

### 4.2 枚举产物 `FileRecord`

```cpp
struct FileRecord {
  uint64_t pathOffset;   // 相对根的路径，统一 '/'，不含根前缀
  uint32_t pathLength;
  uint64_t size;         // 目录为 0
  int64_t  mtimeNs;      // Unix 纳秒；获取失败为 0
  uint32_t nameHash;     // 叶名哈希，加速归并阶段的短路比较
  uint8_t  kind;         // EntryKind
  uint8_t  flags;        // 保留：只读、隐藏、重解析点
};
```

大小 32 字节（packed 后 26，按 8 字节对齐取 32）。100 万文件约 32 MB。

`nameHash` 是优化：归并时绝大多数相邻项名字不同，先比哈希能跳过字符串比较。用 XXH3 的 32 位变体——但注意**大小写不敏感时哈希必须折叠后计算**，否则哈希短路会导致漏判。

### 4.3 结果条目 `Entry`

```cpp
enum class EntryStatus : uint8_t {
  Same,          // 两侧都存在且认为一致
  Different,     // 内容视为不同（大小不同 / 类型不同）
  Newer,         // 大小相同，左侧更新
  Older,         // 大小相同，右侧更新
  LeftOnly,      // 仅左侧存在
  RightOnly,     // 仅右侧存在
  Filtered,      // 被规则排除（不显示，仅统计）
  Error,         // 读取失败（权限、路径过长等）
};

enum class EntryKind : uint8_t { File, Directory, Symlink, Other };

struct Entry {
  uint64_t nameOffset;   // 叶名（不是全路径），用于 UI 显示
  uint32_t nameLength;
  uint64_t sizeL, sizeR;
  int64_t  mtimeL, mtimeR;
  EntryStatus status;
  EntryKind   kind;
  bool  hasL, hasR;      // 该条目在某一侧是否存在
  uint32_t parent;       // 树索引，UINT32_MAX 表示根
  uint32_t firstChild;
  uint32_t nextSibling;
};
```

约 56 字节。100 万文件约 56 MB，加 32 MB 的 `FileRecord`（阶段二后可释放）和路径字符串，总内存预算 **< 200 MB**，符合设计文档要求。

### 4.4 为什么存"叶名"而不是"全路径"

UI 渲染树时只需要叶名（父节点链已提供路径上下文）；而全路径在必要时可由 `parent` 链回溯拼出。存全路径会浪费大量 arena 空间（100 万条平均 40 字节 = 40 MB 重复前缀）。

### 4.5 树索引而非指针

`parent/firstChild/nextSibling` 是 `uint32_t` 索引，不是指针。原因：`std::vector<Entry>` 扩容时指针全部失效；索引不会。代价是访问要 `entries_[i]`，可忽略。

---

## 5. 阶段一：枚举 `enumerate()`

```cpp
struct EnumerateResult {
  std::vector<FileRecord> records;   // 已按路径排序
  PathArena arena;
  std::vector<ScanError> errors;     // 不影响主流程的错误
};

EnumerateResult enumerate(const std::filesystem::path& root,
                          const ScanOptions& opt,
                          IProgressSink& sink,
                          std::stop_token st);
```

### 5.1 并行任务模型

- 线程池，线程数 `min(4 × hardware_concurrency, 32)`；`opt.threads != 0` 时以配置为准。
- **单一 MPSC 工作队列 + 原子计数**，不为每个子目录创建 task（调度开销会超过遍历本身）。
- 初始把根目录入队；worker 取出目录、枚举其条目、把子目录重新入队。
- 终止条件：队列空 **且** 在途目录计数为 0（用 `std::atomic<size_t> inflight`，避免队列空但仍有 worker 在处理的竞态）。
- `stop_token` 被触发时，worker 尽快退出，返回已枚举部分（调用方判断是否使用）。

### 5.2 路径比较：按段比较，不是整串比较

这是最容易写错的地方。整串字节序比较会让 `a.txt` 排在 `a/b` 之前（`'.'`=0x2E < `'/'`=0x2F），破坏"父目录的所有子项在排序后连续"这一性质——而阶段三建树依赖这个性质。

```cpp
// 逐段比较：先比当前段，段内按字节；短者为小。
// ignoreCase 时对 ASCII 做折叠（Unicode 折叠留到引入 ICU 后）。
int path_compare(std::string_view a, std::string_view b, bool ignoreCase);
```

正确性要求（必须有单测）：

| a | b | 结果 |
|---|---|---|
| `a` | `a.txt` | a < b |
| `a/b` | `a.txt` | a/b < a.txt（目录先于同名前缀文件） |
| `a/b` | `a/b/c` | a < b |
| `A/b` | `a/b` | 相等（ignoreCase=true） |

### 5.3 Windows 平台细节（`platform_win.cpp`）

- **长路径**：所有路径统一加 `\\?\` 前缀后再调用 Win32，绕过 `MAX_PATH` 260 限制。注意 `\\?\` 路径**不做**规范化（`..`、`.` 不生效），所以入参必须先 `std::filesystem::weakly_canonical`。
- **大小写**：Windows 文件系统通常不区分大小写，`opt.ignoreCase` 默认在 Windows 上为 `true`。
- **重解析点 / 符号链接**：默认**不跟随**（防目录环）。`opt.followSymlinks` 为 true 时维护 `(volumeSerial, fileIndex)` 已访问集合，遇到重复即判定为环并记 `Error`。
- **目录句柄**：用 `FindFirstFileW` / `FindNextFileW` 批量枚举，比 `std::filesystem::directory_iterator` 少一次 `stat`；文件元数据从 `WIN32_FIND_DATAW` 直接取（`nFileSizeHigh/Low` + `ftLastWriteTime`），**避免额外的 `stat` 系统调用**——这是"10 万文件 < 2 s"的关键。
- **时间精度**：NTFS 为 100 ns，FAT/exFAT 为 2 s；判定时用 `opt.mtimeTolerance` 容差（默认 2 s）。

### 5.4 过滤器剪枝

过滤在**枚举时**执行，而不是扫完之后再筛——这样能整棵子树剪掉，IO 省得多。

```cpp
struct PathRules {
  std::vector<std::string> include;  // 空 = 全部
  std::vector<std::string> exclude;
};
```

规则语法（v1 保持最小）：

- `*` 匹配任意非分隔符字符，`**` 匹配任意（含分隔符），`?` 匹配单个字符。
- 路径分隔符统一 `/`。
- 目录规则以 `/` 结尾（如 `build/`）表示匹配该目录及其全部内容。
- 判定顺序：先 `exclude`（命中即剪枝），再 `include`（非空时未命中即剪枝）。

实现细节：规则在扫描开始前编译成匹配器，避免每条路径重新解析 glob。

### 5.5 错误处理

单个目录读取失败（权限不足、路径过长、设备未就绪）：

1. 记录 `ScanError{ path, errorCode }` 到 `errors`；
2. 在结果中插入一个 `status = Error` 的 `Entry`；
3. **继续**扫描其余部分——绝不因单点失败中断整体。

这一点必须显式测试：一个含无权限子目录的树，其余部分仍要完整产出。

---

## 6. 阶段二：归并判定 `merge()`

输入两侧已排序的 `vector<FileRecord>`，双指针线性归并。

```cpp
struct MergedRow {
  // 左右两侧的 FileRecord 索引；UINT32_MAX 表示该侧缺失
  uint32_t leftIdx, rightIdx;
  EntryStatus status;
};

std::vector<MergedRow> merge(const std::vector<FileRecord>& left,
                             const std::vector<FileRecord>& right,
                             const PathArena& leftArena,
                             const PathArena& rightArena,
                             const ScanOptions& opt);
```

### 6.1 判定表（纯函数，穷举单测）

| 左 | 右 | 条件 | 状态 |
|---|---|---|---|
| 有 | 无 | — | `LeftOnly` |
| 无 | 有 | — | `RightOnly` |
| 有 | 有 | kind 不同（文件 vs 目录） | `Different` |
| 有 | 有 | 都是目录 | `Same`（最终状态由子树聚合决定） |
| 有 | 有 | 都是文件，`sizeL != sizeR` | `Different` |
| 有 | 有 | 都是文件，size 相同，`mtimeL - mtimeR > tolerance` | `Newer` |
| 有 | 有 | 都是文件，size 相同，`mtimeR - mtimeL > tolerance` | `Older` |
| 有 | 有 | 都是文件，size 相同，时间差 ≤ tolerance | `Same` |

要点：

- **大小不同即判定为不同，不读内容**——这是"快速比较"的本质，也是性能预算成立的前提。
- `Newer/Older` 只在大小相同时才产生。大小不同的文件即使时间更新，也是 `Different`（内容已经不可能一样）。
- 目录的 `Same` 是临时的，阶段三会被子树聚合覆盖。

### 6.2 时间容差

```cpp
std::chrono::seconds mtimeTolerance{2};
```

理由：FAT/exFAT 时间戳精度是 2 秒，跨文件系统复制会丢失亚秒精度。没有容差会把"刚复制过去的文件"误报为不同。

### 6.3 优化

- 名字哈希先比：绝大多数相邻项哈希不同，直接跳过 `path_compare`。
- 只有哈希相等时才做完整的段比较——保证正确性不受影响。

---

## 7. 阶段三：建树与聚合 `build_tree()`

```cpp
ScanResult build_tree(const std::vector<FileRecord>& left,
                      const std::vector<FileRecord>& right,
                      const std::vector<MergedRow>& rows,
                      PathArena arena);   // 合并后的池，按 arena 移交
```

### 7.1 栈法构造

归并结果按路径有序，因此：

1. 维护一个"当前祖先目录栈"；
2. 遇到一条路径，先把不属于其前缀的栈顶弹出；
3. 路径中缺失的中间目录自动创建为 `Entry`（`status` 先置 `Same`，等子树聚合）；
4. 把该条目挂到栈顶目录的 `firstChild/nextSibling` 链上。

正确性依赖 §5.2 的段序比较——这就是为什么不能用整串比较。

### 7.2 目录状态聚合

自底向上（后序遍历）：一个目录的状态由其所有子孙决定，优先级：

```
Error > Different > Newer/Older > LeftOnly/RightOnly > Same
```

具体规则：

- 子孙中有 `Different` → 目录 `Different`；
- 无 `Different` 但有 `Newer`/`Older` → 目录 `Newer`/`Older`；
- 全是 `LeftOnly` → 目录 `LeftOnly`（意味着整个子树在右侧不存在）；
- 否则 `Same`。

这条规则的目的是让 UI 能**折叠后仍然显示差异**：用户看一个目录是红色的，就知道里面有东西变了，不必展开。

### 7.3 汇总统计

```cpp
struct Summary {
  uint32_t total, same, different, newer, older, leftOnly, rightOnly, error;
};
```

建树同时统计，供状态栏"共 1,204 · 不同 18 · 仅左 5"直接显示。

---

## 8. 线程、进度与取消

```cpp
struct IProgressSink {
  virtual ~IProgressSink() = default;
  // 批量回调：每处理约 step 条调用一次，而非每条一次。
  virtual void on_progress(uint64_t done, uint64_t total_estimate) = 0;
  virtual bool is_cancelled() const = 0;
};
```

- **`total_estimate` 允许为 0**（扫描完成前不知道总数），UI 显示为不确定进度条。
- **批量推送**：每 4096 条回调一次。逐条回调会通过 `QueuedConnection` 打爆事件循环——这是大目录下 UI 卡顿最常见的原因，设计文档已列为风险。
- **取消**：`std::stop_token` 传给 `enumerate()`；`merge`/`build_tree` 是快速阶段，不需要中途取消，但每次循环检查 `is_cancelled()`。
- **UI 集成**（M1）：`QThread` 包装 `FolderScanner::compare`，`IProgressSink` 的 Qt 实现把 `on_progress` 转成信号。core 层不认识 Qt。

---

## 9. 公开接口

```cpp
// ---- scanner.hpp ----
class FolderScanner {
public:
  // 阻塞调用。UI 应在 worker 线程调用。
  ScanResult compare(const std::filesystem::path& left,
                     const std::filesystem::path& right,
                     const ScanOptions& opt,
                     IProgressSink& sink,
                     std::stop_token st = {});
};

// ---- scan_result.hpp ----
class ScanResult {
public:
  bool empty() const;
  size_t size() const;                       // 条目总数（含目录）
  const Entry& at(size_t i) const;
  uint32_t root() const;                     // 根节点索引
  std::string_view name_of(const Entry&) const;
  std::span<const uint32_t> children(uint32_t idx) const;  // 内部连续存储
  const Summary& summary() const;
  std::span<const ScanError> errors() const;

private:
  std::vector<Entry> entries_;
  std::vector<uint32_t> childRanges_;   // 子索引连续段，减少指针追逐
  PathArena arena_;
  Summary summary_;
  std::vector<ScanError> errors_;
};
```

`children()` 返回 `span` 而非 `vector`：避免每次调用分配。子索引在阶段三收集到连续数组，用 `[offset, offset+count)` 表示。

---

## 10. 测试计划

### 10.1 单元测试（`tests/unit/`）

| 文件 | 覆盖 |
|---|---|
| `path_compare_test.cpp` | §5.2 表格全部用例；ignoreCase 开/关；空段、尾部斜杠 |
| `path_arena_test.cpp` | append/view 往返；跨 chunk 边界；`adopt` 后偏移仍有效 |
| `filter_test.cpp` | `*` / `**` / `?`；目录规则 `build/`；exclude 优先于 include；空 include |
| `merge_test.cpp` | §6.1 判定表**穷举**；时间容差边界（恰好等于 tolerance 判 Same） |
| `build_tree_test.cpp` | 路径缺失中间目录自动创建；目录聚合优先级；单节点树；空输入 |

`merge_test` 是重点：判定逻辑是纯函数，不需要文件系统，可以穷举所有分支组合。

### 10.2 集成测试（`tests/integration/`）

`scan_test.cpp`：用 `std::filesystem` 在临时目录构造 fixture（不依赖额外脚本），验证端到端：

| 用例 | 期望 |
|---|---|
| 两侧空目录 | 0 条目，无错误 |
| 左侧独有文件 | `LeftOnly` |
| 右侧独有文件 | `RightOnly` |
| 同名同大小同时间 | `Same` |
| 同名不同大小 | `Different` |
| 同名同大小、时间差 10 s | `Newer` |
| 同名同大小、时间差 1 s（< tolerance） | `Same` |
| 一边是文件、一边是同名目录 | `Different` |
| 深层嵌套（> 10 层） | 树结构正确 |
| 含无权限子目录 | 该处 `Error`，其余完整 |
| 中文文件名 / 空格文件名 | 正确往返 |
| 过滤规则生效 | 被排除项不出现 |

fixture 统一在 `tests/fixtures/` 下用 RAII 临时目录（`std::filesystem::temp_directory_path()` + 析构清理），避免污染仓库。

### 10.3 性能验证

M0 不引入 benchmark 框架，用一个手动开关的测试：

```bash
supercompare-cli --bench-scan <生成文件数>   # M0 末期实现
```

验收（NVMe，冷缓存）：

| 规模 | 预算 |
|---|---|
| 1 万文件 | < 300 ms |
| 10 万文件 | < 2 s |
| 100 万文件 | < 20 s |

**首屏可交互 < 100 ms** 这条 M0 暂不验收（需要 UI 的增量渲染），留到 M0 末期接 UI 时验证。

---

## 11. 未决问题

1. **`nameHash` 是否值得**？它引入"大小写折叠后计算"的约束，容易出错。若基准显示哈希短路收益 < 5%，直接删掉简化代码。
2. **`Entry` 里的 `sizeL/sizeR` 对目录恒为 0**，是否要显示目录的"内容总大小"？需要额外一次遍历统计，v1 不做。
3. **`Filtered` 状态是否进结果树**？当前设计是不进树、只进统计。若 UI 要"显示被忽略的文件"开关，需要保留——v1 先不保留。
4. **跨卷移动的文件**（两侧在不同磁盘）：`mtime` 比较依赖系统时钟同步，跨机器场景可能误判。v1 依赖用户设置容差。
