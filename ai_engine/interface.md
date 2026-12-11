# 五子棋 AI 引擎接口文档（C++ / Qt 对接规范）

本文档定义 Qt 桌面端与 C++17 AI 引擎的现行调用契约。桌面正式版使用 ONNX Runtime 和共用的 Alpha-Beta 搜索。请求和响应在原字段之后新增带默认值的字段，旧调用代码可重新编译。接入单独构建的 C++ 引擎库时，须使用同版本头文件重新构建，结构体扩展改变了二进制布局。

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
   - 前端/裁判模块执行终局判定。桌面正式引擎拒绝满盘和已成五的棋盘，返回 `ok = false`。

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
#include <atomic>
#include <memory>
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
    MEDIUM = 1,  // 中等：策略先验与两层 Alpha-Beta
    HARD = 2     // 困难：在时限内迭代加深 Alpha-Beta
};

enum class EstimateSource { Heuristic, Model, Tactical, Unavailable };
enum class CandidateSource { HeuristicOrder, ModelPolicy, AlphaBetaOrder, Tactical };
enum class SearchTrend { None, Advantage, Disadvantage };
enum class AIFailure { None, Cancelled, Timeout, Model, InvalidRequest };

struct Move {
    int row = -1; // 0 ~ 14
    int col = -1; // 0 ~ 14
};

struct CandidateMove {
    int row = -1;
    int col = -1;
    double prob = 0.0; // ModelPolicy 时为归一化策略概率，其他来源按列表顺序解释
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

    std::shared_ptr<const std::atomic_bool> cancel; // true 时停止本次请求
    bool use_policy_prior = true;                 // Alpha-Beta 根节点按模型策略辅助排序
};

struct AIResponse {
    bool ok = false;                     // true 表示成功给出合法落子
    std::string error_msg;               // ok == false 时的错误原因

    Move best_move;                      // 保证合法：0 <= row,col < 15 且对应位置为 EMPTY
    double win_rate = 0.5;               // current_player 视角，Unavailable 时忽略
    std::vector<CandidateMove> top_moves;// 按推荐度降序排列，最多 top_k 个

    // 调试与界面展示用统计信息
    int elapsed_ms = 0;                  // 本次推理实际耗时（毫秒）
    int search_nodes = 0;                // 访问的 Alpha-Beta 搜索节点数

    EstimateSource estimate_source = EstimateSource::Heuristic;
    CandidateSource candidate_source = CandidateSource::HeuristicOrder;
    SearchTrend search_trend = SearchTrend::None;
    AIFailure failure = AIFailure::None;
    int completed_depth = 0;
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
    Impl* impl_ = nullptr; // PIMPL 模式隐藏底层模型与搜索实现细节
};

} // namespace gomoku
```

---

## 4. 接口行为与边界保证

1. **无状态设计（Stateless）**
   - `think(req)` 不在内部保存上一局或上一手的棋盘历史。
   - 前端实现**悔棋、重新开局、切换人机先后手、残局导入**时，只需直接构造最新棋盘传入 `req.board` 和 `req.current_player`，不会发生状态不同步。
2. **输入校验与容错**
   - 执子方、难度、预算、棋盘编码或终局状态无效时，桌面正式版返回 `ok = false`、`AIFailure::InvalidRequest` 和 `error_msg`。
3. **落子合法性硬保证**
   - 只要 `ok == true`，引擎保证 `best_move` 及 `top_moves` 中的每个坐标均满足 `0 <= row, col < 15` 且 `req.board[row * 15 + col] == 0`。
4. **确定性战术**
   - 己方一步成五优先，返回 `Tactical` 估计 1.0。无己方成五且对手有多个独立成五点时，返回一个合法防守点和确定性败势 0.0。
   - 唯一必堵点可直接交付。省出的预算允许在最多约 20 ms 内补充模型估计，超时或推理失败时保留必堵点并标记 `Unavailable`。
5. **时限、取消与错误**
   - `time_budget_ms` 以单调时钟计时。搜索超时采用最后一次完整迭代，首轮没完成时采用已获得的模型策略。根节点推理失败时返回 `Timeout` 或 `Model`，确定性必堵点按上述规则降级。
   - 可选 `cancel` 指向请求级原子标记。调用方置位后，搜索与 ONNX 推理协作停止。普通请求返回 `Cancelled`。已确定的必堵点可仍作为成功结果返回，应用层丢弃已失效请求的所有回传。
   - `use_policy_prior` 默认启用。实验关掉它只移除 Alpha-Beta 根节点候选的模型先验，保留同一模型、策略直出回退和局面估计。

---

## 5. Qt 端集成与线程调用规范（必读）

1. **严禁在 Qt 主线程（GUI 线程）同步调用 `think()`**
   - AI 搜索耗时通常在几十毫秒到 1 秒左右，如果在主线程直接调用会导致窗口无响应。
   - 桌面版由 `AIService` 在单一 `QThread` 串行执行。无效请求的取消标记及时置位，控制器仍以请求编号、棋局编号及局面版本过滤回传。
   - 预算和关闭均为协作式。系统调度、正在初始化的模型和个别底层算子的取消点会影响实际返回时间。退出时等待线程安全完成，运行超过退出等待窗口时会记录诊断。
2. **模型单例初始化**
   - 在主程序启动阶段实例化一个 `GomokuAI` 对象并调用 `init("models/gomoku_model.onnx")`，整个应用生命周期内复用该实例。
3. **UI 可直接利用的附加字段**
   - `estimate_source` 为 `Model` 或 `Tactical` 时，`win_rate` 以 `current_player` 为视角。执白时，黑方显示 `1.0 - win_rate`。模型值是未校准局面估计。历史分析保留分析手数，`Unavailable` 或启发式结果显示「暂无估计」。
   - `search_trend` 独立于 `win_rate`。搜索有利或不利是一种战术提示，受候选截断和深度限制。数值 100% 与 0% 的确定性战术只在相应规则可直接证明时使用。
   - `top_moves` 有序、去重、合法，数量最多为 `top_k`。`ModelPolicy` 的 `prob` 是合法空位上的模型策略权重。`AlphaBetaOrder` 首项是完成搜索选出的点，后续为启发式候选顺序。战术、启发式和搜索候选按名次显示。开局采样可能让 `best_move` 与模型首项不同。
   - `search_nodes` 在桌面正式版计入成功的 ONNX 根评估和已访问的 Alpha-Beta 节点，包括未完成的迭代。`completed_depth` 为最后完成的搜索层数。独立引擎在开局和部分战术上有额外快捷策略，正式交付结果以桌面构建为基准。

---

## 6. 历史联调里程碑

- **阶段 1（Day 1 联调版）**：AI 侧先提供基于 `gomoku_ai.h` 的纯 C++ 启发式/随机基线实现（`init()` 可直接返回 `true`）。Qt 侧即可完成棋盘交互、异步线程调用、胜负判定、悔棋、胜率条和提示 UI 的全部开发。
- **阶段 2（首次正式模型接入）**：团队交付 ExIt/AlphaZero 训练权重，桌面推理使用 ONNX Runtime 和 PUCT MCTS。V1.0 收尾的现行推理协议见 [模型协议](protocal.md)。
