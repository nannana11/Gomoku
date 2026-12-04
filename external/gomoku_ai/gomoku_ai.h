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
