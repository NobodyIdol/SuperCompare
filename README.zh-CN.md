<img src="docs/appicon.png" width="72" alt="SuperCompare 图标">

# SuperCompare

[English](README.md) | 简体中文

跨平台的文件与文件夹对比工具：双栏差异视图、目录树对比、键盘优先的操作流——一个专门做 diff 的桌面工具该有的样子。

> **状态：pre-alpha。** 工程骨架、CI 与工具链已就绪，功能开发进行中。

## 为什么做这个

市面上的图形化对比工具，要么商业收费，要么只做到编辑器内置 diff 的水平。SuperCompare 的目标是做一个**快速、可脚本化、原生的桌面对比工具**，并且采用宽松许可证，任何项目都可以自由使用和嵌入。

主打场景是**表格类文件（CSV / Excel）的对比**：列可以乱序、行可以增删改，你要看清的是"哪一行哪一列、从什么变成了什么"，而不是一整行模糊的红黄绿。

## 路线图

- [x] **M0** 工程骨架、主题令牌、文件夹扫描 + 快速比较（大小 + 修改时间）
- [x] **M1** 内容对比、逐文件同步（预览 + 回收站）、忽略规则、CLI 同步
- [x] **M2** 文本 diff 详细窗口：Patience 行对比、字符级高亮、F7 跳转
- [x] **M3** CSV / XLSX 表格对比：按表头列对齐、主键行对齐、单元格级差异
- [x] **M3.5** 开始页与最近对比（恢复比较模式与忽略规则）
- [x] **M3.6** 拖两个文件夹或两个文件到开始页直接对比
- [x] **M3.7** 快捷键体系（F1 查看）与「关于」对话框，内嵌许可证与第三方声明
- [x] **M4a** 旧格式 `.xls`（BIFF8）读取，与其它表格一样对比
- [ ] **M4b** 大文件流式 xlsx 后端、安装包
- [ ] **M3** CSV / XLSX 表格对比：列对齐、行对齐、单元格级差异
- [ ] **M4** 大文件流式后端、`.xls` 旧格式、安装包与"关于"页
- [ ] 更晚：三方合并、二进制与图片对比

## 构建

需要 CMake 3.24+ 和一个支持 C++20 的编译器。Qt 6.5+ 只用于桌面界面；命令行、
核心库和单元测试不依赖 Qt 也能构建。

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH=<Qt 安装路径>
cmake --build build
ctest --test-dir build --output-on-failure
```

Windows 上用 `scripts/` 里的脚本安装（全部为用户级，不需要管理员权限）：

```powershell
.\scripts\setup-dev.ps1      # 安装 CMake、Ninja、Qt 6.8
. .\scripts\env.ps1          # 当前终端加入 PATH
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH=D:\Qt\6.8.3\mingw_64
cmake --build build
```

### 运行

```bash
supercompare-cli --left 路径\v1 --right 路径\v2 --list
SuperCompare.exe --left 路径\v1 --right 路径\v2
```

`supercompare-cli --exit-code` 在两侧存在差异时返回 1，便于脚本和 CI 使用。

## 设计文档

- [docs/DESIGN.md](docs/DESIGN.md)（中文）——基础设计：定位、架构、引擎选型、UI 令牌、性能预算与里程碑。持续演进的活文档，难以回退的架构决策都附有理由。
- [docs/DESIGN_CORE.md](docs/DESIGN_CORE.md)（中文）——核心代码设计：数据结构与内存布局、扫描三阶段、差异判定表、测试计划。可直接照此实现。
- [docs/DESIGN_UI.md](docs/DESIGN_UI.md)（中文）——界面结构决策：窗口模型、对比类型三档、同步流程、进度与暂停。交互稿的约束基线。
- [docs/DESIGN_I18N.md](docs/DESIGN_I18N.md)（中文）——多语言：语言包格式、查找与回退、即时切换、自加语言与校验脚本。想给 SuperCompare 加一门语言，看这份。

## 许可证

SuperCompare 基于 **Apache License 2.0** 授权，全文见 [LICENSE](LICENSE)。

Copyright 2026 江忠毅 (Jiang Zhongyi)。

你可以自由地使用、修改和再分发本软件，包括用于商业和闭源产品，条件是保留版权与许可证声明，并注明你所做的显著修改。许可证同时包含明确的专利授权（第 3 条）。

- 归属要求与商标声明：[NOTICE](NOTICE)
- 第三方组件及其许可证：[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

## 商标声明

本项目不是 Apache 软件基金会（ASF）的项目。"Apache" 与 Apache 羽毛 logo 是 ASF 的商标，本项目名称中未使用它们。

"Beyond Compare" 是 Scooter Software, Inc. 的商标。SuperCompare 是独立项目，与 Scooter Software 无任何隶属、背书或赞助关系。与其他对比工具的功能性比较仅为描述用途。

## 参与贡献

见 [CONTRIBUTING.md](CONTRIBUTING.md)（英文）。提交必须按[开发者原创证书（DCO）](https://developercertificate.org/)签署。
