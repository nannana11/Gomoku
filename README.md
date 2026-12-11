# 智能五子棋

基于 C++17 和 Qt 6 Widgets 的离线五子棋。采用 15×15 无禁手规则，五连及以上获胜。支持三档难度、局面评估、落子提示、悔棋、认输和 JSON 棋谱复盘。

![Windows ONNX 正式版对弈界面，右侧对弈伙伴为奶龙](docs/assets/desktop-onnx.png)

上图为加载奶龙伙伴素材后的正式版实际界面。

## 快速运行 Windows 正式版

完整解压 `Gomoku-ONNX-Windows-x64.zip` 后运行 `gomoku.exe`。底栏显示「正式」，应用自动加载包内的训练权重。首次运行所需的 Visual C++ 运行库和对弈操作见 [使用说明](docs/使用说明.md)。从源码生成便携包见 [正式验收与打包](#正式验收与打包)。

## 快速运行 Windows 模拟版

如果已经拿到 `Gomoku-Mock-Windows-x64.zip`，解压完整目录后运行 `gomoku.exe`。底栏显示「模拟」，电脑使用内置 Mock 引擎。可在「棋谱复盘」导入 [示例棋谱](examples/demo-game.json)。

从源码打包需要 Qt 6 Widgets、与 Qt 配套的 MinGW-w64，以及 CMake 和 Ninja。在仓库根目录执行以下命令，并按本机安装位置替换工具路径。成功后，便携包位于 `dist/Gomoku-Mock-Windows-x64.zip`。

```powershell
./scripts/package-mock-windows.ps1 `
  -QtRoot 'D:/Toolchains/Qt/6.8.3/mingw_64' `
  -MingwBin 'D:/Toolchains/Qt/Tools/mingw1310_64/bin' `
  -CMakeBin 'D:/Toolchains/GCC/mingw64/bin'
```

加上 `-Screenshots` 可在有中文字体的环境中同时输出两种窗口尺寸的截图。操作细节见 [使用说明](docs/使用说明.md)。

## 棋盘伙伴

右侧角色卡会响应新局、持续思考、悔棋和终局。开启「播放动作」时，AI 赢棋和玩家赢棋会全屏播放约 3 秒的胜负动画，可按 Esc 跳过。进入复盘会暂停反馈。角色依据实际棋局事件切换，胜率用于局面分析。

公开便携包内置原创纸兔、溪獭和 8 个提示音。「设置 → 角色互动」可调整动画和音量。正式版也可通过程序旁的 `mascot-local/manifest.json` 加载奶龙等本地媒体。 [使用说明](docs/使用说明.md) · [素材来源与本地清单](resources/mascot/SOURCES.md)

## 验收记录

棋盘伙伴首版通过正式 Release 8 项与 Mock Release 9 项回归，并验证 Windows 便携包启动和高 DPI 全屏反馈。正式引擎的历次基准及 PyTorch 数值对照进度见验收记录。 [棋盘伙伴验收](docs/棋盘伙伴验收.md) · [引擎验收记录](docs/验收记录.md)

## 文件结构

```text
Gomoku/
├── src/                  Qt 界面、回合控制、规则、棋谱与 AI 适配
├── external/gomoku_ai/    C++ 接口、Mock 引擎和 ONNX 引擎
├── ai_engine/            训练权重、独立引擎与共用 Alpha-Beta 搜索
├── resources/             Qt 内嵌界面和棋盘伙伴素材
├── docs/                  计划书、接口、验收记录和使用说明
├── design/                早期 HTML 交互原型
├── examples/              示例棋谱
├── tests/                 自动化测试与合成用例生成脚本
├── scripts/               Windows 构建与打包
├── models/                本地替换模型和 PyTorch 对照数据的交接目录
├── build/                 本地构建、SDK、合成数据和历史产物
│   ├── deps/              ONNX Runtime SDK 与原始下载包
│   ├── fixtures/          已生成的合成模型和对照数据
│   └── archive/           旧构建目录和早期验证二进制
├── build-preview/         本地解压的界面预览程序
└── dist/                  Windows 便携包、诊断包和实际 Qt 截图
```

源码、文档、示例、生成脚本及 `ai_engine/gomoku_model.onnx` 由 Git 跟踪。本地构建目录、发布包及 `models/` 中的替换模型和对照数据通过 `.gitignore` 排除。`build/archive/` 中的旧 CMake 缓存保存了归档前的绝对路径。重新验证时配置新的 `build/mock` 或 `build/onnx`。

## 构建与测试

需要 Qt 6.5 及以上、CMake 3.21 及以上和兼容的 C++17 编译器。本地验收使用 Windows x64、Qt 6.8.3、MinGW-w64 13.1、CMake 4.4.3 和 Ninja 1.13.2。工具链的 `bin` 目录应在 `PATH` 中。Qt 6.8.3 的 Windows `moc` 在本机中文绝对路径下无法生成文件，使用 ASCII 源码和构建路径，或使用[打包脚本](#快速运行-windows-模拟版)自动暂存。CMake 直接配置时默认使用 Mock 引擎，正式构建显式设置 `GOMOKU_USE_MOCK=OFF`。

```powershell
cmake -S . -B build/mock -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64
cmake --build build/mock --parallel
ctest --test-dir build/mock --output-on-failure
```

只构建标准 C++ 引擎演示时，配置 `-DGOMOKU_BUILD_DESKTOP=OFF`。Mock 演示运行 `gomoku_demo.exe`，正式演示加上模型文件路径。

## 正式模型接入

仓库已包含 AI 团队交付的 [训练权重](ai_engine/gomoku_model.onnx)。新配置的正式构建默认自动暂存这份权重，Qt 通过仓库内置的 ONNX 推理引擎加载。收到同一检查点导出的 `pytorch-reference.gmkref` 后，将它放到 [models/](models/README.md) 进行数值对照。

内置 CPU 推理引擎按 [接口](docs/interface.md) 接收局面，并按 [模型协议](docs/protocal.md) 校验 `input`、`policy_logits`、`value` 的类型与维度。安装或解压同一平台的 CPU ONNX Runtime C/C++ SDK，SDK 根目录应包含 `include/` 与 `lib/`。Windows 的 Microsoft CPU 发行物还依赖对应的 [Visual C++ 运行库](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist)。

```powershell
cmake -S . -B build/onnx -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64 `
  -DGOMOKU_USE_MOCK=OFF `
  -DGOMOKU_ONNXRUNTIME_ROOT=C:/sdk/onnxruntime-cpu `
  "-DGOMOKU_MODEL_FILE=$PWD/ai_engine/gomoku_model.onnx"
cmake --build build/onnx --parallel
ctest --test-dir build/onnx --output-on-failure
./build/onnx/gomoku_demo.exe ./build/onnx/models/gomoku_model.onnx
```

`GOMOKU_MODEL_FILE` 在新配置中可省略。复用旧构建目录时，显式传入模型路径可更新已有 CMake 缓存。应用默认从可执行文件旁的 `models/gomoku_model.onnx` 加载，也可用 `--model` 指定。CMake 会在构建及安装时同步指定权重和 ONNX Runtime DLL。接入其他兼容引擎时，可传 `GOMOKU_ENGINE_SOURCES` 或 `GOMOKU_ENGINE_LIBRARIES`，按需再传模型、头文件和运行库路径。所用库需要匹配应用的编译器、架构与 C++ ABI。

桌面正式引擎和独立引擎共用 [Alpha-Beta 搜索](ai_engine/alpha_beta_search.cpp)。桌面版使用真实 ONNX 模型的策略输出作为搜索根节点的候选排序先验，并用价值输出换算当前执子方的胜率估计。三档均优先处理一步成五和必堵点。

| 难度 | 正式桌面版落子策略 |
| --- | --- |
| 简单 | ONNX 策略直出，前四手在策略概率接近最高值的候选中采样。 |
| 中等 | 在单步预算内执行深度 2 的 Alpha-Beta 搜索。 |
| 困难 | 在单步预算内依次搜索深度 2、4、6，采用最近一轮完成的结果。 |

预算内未完成首轮搜索时使用模型策略。Alpha-Beta 候选显示名次，模型策略直出可以显示归一化推荐权重。局面估计与探索到的搜索倾向分别展示。唯一必堵点在补充估计失败后仍返回合法落子。接口、取消和估计来源见 [现行接口](docs/interface.md)，模型张量和训练约定见 [模型协议](docs/protocal.md)。

## 正式验收与打包

在目标 CPU 的 Release 构建中执行实战基准。数值对照命令还需要训练方用同一检查点的 PyTorch 前向输出生成参考文件，格式见 [模型对照数据](docs/模型对照数据.md)。

```powershell
./build/onnx/gomoku_acceptance.exe --model ai_engine/gomoku_model.onnx --games 100 --seed 124
./build/onnx/verify_onnx_outputs.exe ai_engine/gomoku_model.onnx models/pytorch-reference.gmkref
```

数值工具分别检查两个输出的最大绝对误差是否严格小于 `1e-5`。实战工具让 AI 黑白各执 50 局，从实际棋局抽样验证困难档的 500、1000、1500 ms 预算，并报告墙钟耗时、引擎耗时及失败盘面。固定种子控制对手走法和抽样，模型策略直出时的开局采样使用独立随机数。

以下命令生成 Windows x64 正式候选包，默认使用 `ai_engine/gomoku_model.onnx`。可用 `-ModelFile` 指定替换权重。脚本为 Qt 和 ONNX SDK 创建 ASCII 暂存路径，校对包内模型的 SHA-256，再从 ZIP 解压副本验证默认模型加载、电脑应手和 Qt 窗口绘制。

```powershell
./scripts/package-windows.ps1 `
  -QtRoot 'D:/Toolchains/Qt/6.8.3/mingw_64' `
  -MingwBin 'D:/Toolchains/Qt/Tools/mingw1310_64/bin' `
  -CMakeBin 'D:/Toolchains/GCC/mingw64/bin' `
  -OnnxRuntimeRoot 'build/deps/ort-1.20.1'
```

正式包输出为 `dist/Gomoku-ONNX-Windows-x64.zip`。可用 `-VcRuntimeDir <目录>` 指定微软允许随应用部署的 x64 运行库 DLL。目标 Windows 电脑完整解压后，可运行 `gomoku.exe --smoke-test -platform windows` 复核部署。棋力对照见 [实验报告](docs/棋力对照实验.md)，正式候选核对见 [V1.0 收尾验收](docs/V1.0收尾验收.md)。

合成回归数据可用下列命令生成。将目录设为 `GOMOKU_TEST_FIXTURE_DIR`，并将其 `canonical.onnx` 设为 `GOMOKU_MODEL_FILE`，即可运行契约、数值、超时取消和人机界面测试。用同一份文件验证打包时，传入 `-TestFixture -FixtureDir`，产物位于 `dist/diagnostics`，应用内显示「合成诊断」。

```powershell
python tests/fixtures/make_onnx_fixtures.py build/fixtures/onnx-regression
python tests/fixtures/make_onnx_reference_fixtures.py build/fixtures/onnx-regression
python tests/fixtures/make_onnx_deadline_fixture.py build/fixtures/onnx-regression
```

## 项目资料

- [V1.0 开发计划](docs/智能五子棋_前后端开发方案计划书_V1.0.md)
- [验收记录](docs/验收记录.md)
- [资源与依赖](docs/资源与依赖.md)
