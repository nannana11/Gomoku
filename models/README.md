# 正式模型交接

默认训练权重已随仓库放在 [ai_engine/gomoku_model.onnx](../ai_engine/gomoku_model.onnx)。本目录用于接收 PyTorch 对照数据和本地替换权重。

| 文件 | 用途 |
| --- | --- |
| `gomoku_model.onnx` | 可选的本地替换权重。构建或打包时指定该文件，部署后的相对路径仍是 `models/gomoku_model.onnx`。 |
| `pytorch-reference.gmkref` | 用同一训练检查点生成的 PyTorch 对照输出，用于数值一致性验收。 |

当前打包流程按单文件 ONNX 部署。交付时请导出内嵌权重的模型，输入和输出遵循[模型协议](../docs/protocal.md)。PyTorch 对照数据按[模型对照数据说明](../docs/模型对照数据.md)生成。

本目录的模型文件和对照数据由 `.gitignore` 排除。合成测试模型放在 `build/fixtures/`。构建、验收和打包命令见 [项目 README](../README.md#正式验收与打包)。
