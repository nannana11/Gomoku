# 五子棋 AI 引擎接口文档（C++ / Qt 对接规范）

本文档定义 **Qt 前后端** 与 **AI 对弈引擎** 之间的唯一契约。双方按此接口并行开发，后续模型升级（从 Mock 启发式替换为 ONNX + MCTS 神经网络）不改变头文件与调用方式。

---

## 1. 基础游戏规则约定（前后端与 AI 必须严格一致）

1. **棋盘尺寸**：标准 `15 × 15`。
2. **坐标约定**：`row`（行）与 `col`（列）均为 `0 ~ 14` 的整数；`(0, 0)` 为左上角，`(14, 14)` 为右下角。
   - 一维展开索引：`index = row * 15 + col`（范围 `0 ~ 224`）。
3. **棋子编码**：
   - `0`：空位（`EMPTY`）
   - `1`：黑棋（`BLACK`，先手）
   - `2`：白棋（`WHITE`，后手）
4. **胜负与合法性规则**：**无禁手标准五子棋（Freestyle Gomoku）**
   - 任意横、竖、斜方向连续出现 **$\ge 5$ 颗** 同色棋子即判该方胜。
   - 棋盘全部下满（225 子）仍无胜者判平局。
   - 任何空位均为合法落子（黑棋无三三、四四、长连禁手）。
   - 胜负终局判定由前端/裁判模块负责；若传入已满或已分胜负的棋盘，AI 引擎保证不崩溃，若无空位则返回 `ok = false`。

---

## 2. 交付物清单

AI 引擎侧向 Qt 团队交付以下内容：

1. **`gomoku_ai.h`**：唯一的对外头文件（纯标准 C++17，不暴露 PyTorch、ONNX Runtime 或 Qt 依赖）。
2. **引擎实现库**：C++ 编译产物（静态库/动态库或源码模块）及依赖的 ONNX Runtime C++ 运行库。
3. **模型权重文件**：如 `gomoku_model.onnx`（在软件启动初始化时加载）。
4. **`demo_test.cpp`**：最小命令行测试示例，用于验证编译链接与单步推理正常。

---

## 3. 核心 C++ 接口定义（`gomoku_ai.h`）

```cpp
#pragma once
#include <array>
#include <string>
#include <vector>

namespace gomoku {

constexpr int BOARD_SIZE = 15;
constexpr int BOARD_CELLS = BOARD_SIZE * BOARD_SIZE; // 225

enum class Player : int {
    EMPTY = 0,
    BLACK = 1,
    WHITE = 2
};

enum class Difficulty : int {
    EASY = 0,    // 入门：浅层规则/高温度采样，适合新手体验
    MEDIUM = 1,  // 中等：轻量策略网络直出或极浅 MCTS，反应极快
    HARD = 2     // 困难：完整策略+价值网络 + MCTS 联合搜索
};

struct Move {
    int row = -1; // 0 ~ 14
    int col = -1; // 0 ~ 14
};

struct CandidateMove {
    int row = -1;
    int col = -1;
    double prob = 0.0; // 归一化推荐度 [0.0, 1.0]，可用于 UI“AI 提示/热力图”
};

struct AIRequest {
    // 15x15 棋盘按行展开，index = row * 15 + col
    // 取值必须为 0 (EMPTY), 1 (BLACK), 2 (WHITE)
    std::array<int, BOARD_CELLS> board{};

    // 当前轮到 AI 执哪一色落子（必须为 BLACK 或 WHITE）
    Player current_player = Player::BLACK;

    // 难度档位
    Difficulty difficulty = Difficulty::HARD;

    // 单步最大思考时间（毫秒）。HARD 模式下建议 500 ~ 1500 ms
    int time_budget_ms = 1000;

    // 希望额外返回的候选着法数量（用于 UI 提示/复盘）；0 表示不需要
    int top_k = 3;
};

struct AIResponse {
    bool ok = false;                     // true 表示成功给出合法落子
    std::string error_msg;               // ok == false 时的错误原因

    Move best_move;                      // 保证合法：0 <= row,col < 15 且对应位置为 EMPTY
    double win_rate = 0.5;               // current_player 视角的胜率估计 [0.0, 1.0]
    std::vector<CandidateMove> top_moves;// 按推荐度降序排列，最多 top_k 个

    // 调试与界面展示用统计信息
    int elapsed_ms = 0;                  // 本次推理实际耗时（毫秒）
    int search_nodes = 0;                // MCTS 实际搜索节点数（直出模式为 1）
};

class GomokuAI {
public:
    GomokuAI() = default;
    ~GomokuAI();

    // 禁止拷贝，避免重复管理底层推理 Session
    GomokuAI(const GomokuAI&) = delete;
    GomokuAI& operator=(const GomokuAI&) = delete;

    // 初始化并加载 .onnx 模型权重。
    // 注意：程序启动时调用一次即可，切勿每走一步都重新 init。
    bool init(const std::string& model_path);

    // 获取最近一次 init 失败的错误信息
    std::string last_error() const;

    // 核心决策接口（无状态、只读依赖 req）：给定当前局面，返回最优落子与胜率
    AIResponse think(const AIRequest& req) const;

private:
    struct Impl;
    Impl* impl_ = nullptr; // PIMPL 模式隐藏底层模型与 MCTS 实现细节
};

} // namespace gomoku
```

---

## 4. 接口行为与边界保证

1. **无状态设计（Stateless）**
   - `think(req)` 不在内部保存上一局或上一手的棋盘历史。
   - 前端实现**悔棋、重新开局、切换人机先后手、残局导入**时，只需直接构造最新棋盘传入 `req.board` 和 `req.current_player`，不会发生状态不同步。
2. **输入校验与容错**
   - 若 `current_player` 不是 `BLACK` / `WHITE`，或 `board` 中存在非法值（非 `0/1/2`），或棋盘已无空位，返回 `ok = false` 并附带 `error_msg`，不抛出未捕获异常。
3. **落子合法性硬保证**
   - 只要 `ok == true`，引擎保证 `best_move` 及 `top_moves` 中的每个坐标均满足 `0 <= row, col < 15` 且 `req.board[row * 15 + col] == 0`。
4. **超时保护**
   - `think(req)` 内部严格遵守 `time_budget_ms` 上限（允许极小毫秒级误差），不会因搜索过深导致前端长期卡死。

---

## 5. Qt 端集成与线程调用规范（必读）

1. **严禁在 Qt 主线程（GUI 线程）同步调用 `think()`**
   - AI 搜索耗时通常在几十毫秒到 1 秒左右，如果在主线程直接调用会导致窗口无响应。
   - **推荐方式**：使用 `QtConcurrent::run` 或 `QThread` 在工作线程中执行 `ai.think(req)`，完成后通过 `Signal / Slot`（或 `QFutureWatcher`）把 `AIResponse` 传回主线程更新棋盘 UI。
2. **模型单例初始化**
   - 在主程序启动阶段实例化一个 `GomokuAI` 对象并调用 `init("models/gomoku_model.onnx")`，整个应用生命周期内复用该实例。
3. **UI 可直接利用的附加字段**
   - `win_rate`：可用于绘制实时“AI 胜率条”（注意这是 `current_player` 的胜率；若要固定显示“黑棋胜率”，当 `current_player == WHITE` 时取 `1.0 - win_rate` 即可）。
   - `top_moves`：可用于实现“AI 提示”或“复盘推荐落点”功能。

---

## 6. 并行开发与联调里程碑

- **阶段 1（Day 1 联调版）**：AI 侧先提供基于 `gomoku_ai.h` 的纯 C++ 启发式/随机基线实现（`init()` 可直接返回 `true`）。Qt 侧即可完成棋盘交互、异步线程调用、胜负判定、悔棋、胜率条和提示 UI 的全部开发。
- **阶段 2（正式模型接入）**：AI 侧完成 ExIt/AlphaZero 模型训练并导出 `.onnx`，将 C++ 引擎底层替换为 ONNX Runtime + MCTS 实现并交付权重文件。Qt 侧无需修改调用代码，重新链接即可上线完整棋力。
