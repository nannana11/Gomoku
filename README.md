# 智能五子棋

基于 C++17 和 Qt 6 Widgets 的离线五子棋。采用 15×15 无禁手规则，五连及以上获胜。支持三档难度、局面评估、落子提示、悔棋、认输和 JSON 棋谱复盘。

![Qt 模拟版实际运行界面](docs/assets/desktop-mock.png)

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

## 当前验收状态

本地 Release 回归中，Mock 构建通过 8 项测试，使用合成模型的 ONNX 构建通过 12 项测试。正式版本待训练权重及 PyTorch 对照数据交付后，执行数值一致性、100 局合法性、推理预算和 Windows 部署验证。[验收记录](docs/验收记录.md)

## 文件结构

```text
Gomoku/
├── src/                  Qt 界面、回合控制、规则、棋谱与 AI 适配
├── external/gomoku_ai/    C++ 接口、Mock 引擎和 ONNX 引擎
├── resources/             Qt 内嵌界面素材
├── docs/                  计划书、接口、验收记录和使用说明
├── design/                早期 HTML 交互原型
├── examples/              示例棋谱
├── tests/                 自动化测试与合成用例生成脚本
├── scripts/               Windows 构建与打包
├── models/                正式模型与 PyTorch 对照数据的交接目录
├── build/                 本地构建、SDK、合成数据和历史产物
│   ├── deps/              ONNX Runtime SDK 与原始下载包
│   ├── fixtures/          已生成的合成模型和对照数据
│   └── archive/           旧构建目录和早期验证二进制
├── build-preview/         本地解压的界面预览程序
└── dist/                  Windows 便携包、诊断包和实际 Qt 截图
```

源码、文档、示例和生成脚本属于 Git 提交范围。本地构建目录、发布包、模型权重和对照数据通过 `.gitignore` 排除。`build/archive/` 中的旧 CMake 缓存保存了归档前的绝对路径。重新验证时配置新的 `build/mock` 或 `build/onnx`。

## 构建与测试

需要 Qt 6.5 及以上、CMake 3.21 及以上和兼容的 C++17 编译器。本地验收使用 Windows x64、Qt 6.8.3、MinGW-w64 13.1、CMake 4.4.3 和 Ninja 1.13.2。工具链的 `bin` 目录应在 `PATH` 中。Qt 6.8.3 的 Windows `moc` 在本机中文绝对路径下无法生成文件，使用 ASCII 源码和构建路径，或使用[打包脚本](#快速运行-windows-模拟版)自动暂存。

```powershell
cmake -S . -B build/mock -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64
cmake --build build/mock --parallel
ctest --test-dir build/mock --output-on-failure
```

只构建标准 C++ 引擎演示时，配置 `-DGOMOKU_BUILD_DESKTOP=OFF`。Mock 演示运行 `gomoku_demo.exe`，正式演示加上模型文件路径。

## 正式模型接入

把队友交付的 `gomoku_model.onnx` 和 `pytorch-reference.gmkref` 放在 [models/](models/README.md)，再执行下方的正式构建与验收命令。

内置 CPU 推理引擎按 [接口](docs/interface.md) 接收局面，并按 [模型协议](docs/protocal.md) 校验 `input`、`policy_logits`、`value` 的类型与维度。安装或解压同一平台的 CPU ONNX Runtime C/C++ SDK，SDK 根目录应包含 `include/` 与 `lib/`。Windows 的 Microsoft CPU 发行物还依赖对应的 [Visual C++ 运行库](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist)。

```powershell
cmake -S . -B build/onnx -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64 `
  -DGOMOKU_USE_MOCK=OFF `
  -DGOMOKU_ONNXRUNTIME_ROOT=C:/sdk/onnxruntime-cpu `
  "-DGOMOKU_MODEL_FILE=$PWD/models/gomoku_model.onnx"
cmake --build build/onnx --parallel
ctest --test-dir build/onnx --output-on-failure
./build/onnx/gomoku_demo.exe ./build/onnx/models/gomoku_model.onnx
```

`GOMOKU_MODEL_FILE` 可省略，应用默认从可执行文件旁的 `models/gomoku_model.onnx` 加载，也可用 `--model` 指定。CMake 会在构建及安装时同步指定权重和 ONNX Runtime DLL。如选择团队提供的兼容引擎，可传 `GOMOKU_ENGINE_SOURCES` 或 `GOMOKU_ENGINE_LIBRARIES`，按需再传 `GOMOKU_ENGINE_INCLUDE_DIRS` 和 `GOMOKU_ENGINE_RUNTIME_FILES`。该库需要匹配应用的编译器、架构与 C++ ABI。

简单与中等使用单次前向，困难使用 PUCT MCTS。开局采样只用于前四手，后续选最高分落点。正式权重交付后，按计划使用真实模型完成一致性、棋力和预算验收。

## 正式验收与打包

拿到训练权重后，先在目标 CPU 的 Release 构建中执行数值对照和实战基准。参考文件由训练方用同一检查点的 PyTorch 前向输出生成，格式见 [模型对照数据](docs/模型对照数据.md)。

```powershell
./build/onnx/verify_onnx_outputs.exe models/gomoku_model.onnx models/pytorch-reference.gmkref
./build/onnx/gomoku_acceptance.exe --model models/gomoku_model.onnx --games 100 --seed 124
```

数值工具分别检查两个输出的最大绝对误差是否严格小于 `1e-5`。实战工具让 AI 黑白各执 50 局，从实际棋局抽样验证困难档的 500、1000、1500 ms 预算，并报告墙钟耗时、引擎耗时及失败盘面。固定种子控制对手走法和抽样，模型的开局采样仍按协议执行。

通过后可在当前工作区直接生成 Windows x64 正式包。脚本为 Qt 和 ONNX SDK 创建 ASCII 暂存路径，校对包内模型的 SHA-256，再从 ZIP 解压副本验证默认模型加载、电脑应手和 Qt 窗口绘制。

```powershell
./scripts/package-windows.ps1 `
  -QtRoot 'D:/Toolchains/Qt/6.8.3/mingw_64' `
  -MingwBin 'D:/Toolchains/Qt/Tools/mingw1310_64/bin' `
  -CMakeBin 'D:/Toolchains/GCC/mingw64/bin' `
  -OnnxRuntimeRoot 'build/deps/ort-1.20.1' `
  -ModelFile 'models/gomoku_model.onnx'
```

正式包输出为 `dist/Gomoku-ONNX-Windows-x64.zip`。在目标 Windows 机器完整解压后，可运行 `gomoku.exe --smoke-test -platform windows` 复核部署。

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
