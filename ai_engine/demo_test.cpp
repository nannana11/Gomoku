#include "gomoku_ai.h"

#include <cassert>
#include <iostream>
#include <string>

void test_difficulty(const gomoku::GomokuAI& ai, gomoku::Difficulty diff, const std::string& name) {
    gomoku::AIRequest req;
    req.current_player = gomoku::Player::WHITE;
    req.difficulty = diff;
    req.time_budget_ms = 800;
    req.top_k = 3;
    // 模拟开局 2 手后的局面
    req.board[7 * gomoku::BOARD_SIZE + 7] = 1;
    req.board[7 * gomoku::BOARD_SIZE + 8] = 2;
    req.board[8 * gomoku::BOARD_SIZE + 7] = 1;

    auto resp = ai.think(req);
    assert(resp.ok);
    assert(resp.best_move.row >= 0 && resp.best_move.row < gomoku::BOARD_SIZE);
    assert(resp.best_move.col >= 0 && resp.best_move.col < gomoku::BOARD_SIZE);
    assert(req.board[resp.best_move.row * gomoku::BOARD_SIZE + resp.best_move.col] == 0);
    assert(resp.win_rate >= 0.0 && resp.win_rate <= 1.0);
    assert(!resp.top_moves.empty());

    std::cout << "[Difficulty " << name << "] move=(" << resp.best_move.row
              << ", " << resp.best_move.col << "), win_rate=" << resp.win_rate
              << ", nodes=" << resp.search_nodes
              << ", elapsed=" << resp.elapsed_ms << "ms\n";
}

int main() {
    gomoku::GomokuAI ai;
    assert(ai.init("gomoku_model.onnx"));

    // 1. 三档难度全量测试（EASY / MEDIUM / HARD）
    test_difficulty(ai, gomoku::Difficulty::EASY, "EASY");
    test_difficulty(ai, gomoku::Difficulty::MEDIUM, "MEDIUM");
    test_difficulty(ai, gomoku::Difficulty::HARD, "HARD");

    // 2. 战术兜底测试：黑棋已有 4 连，必须一步成五
    gomoku::AIRequest win_req;
    win_req.current_player = gomoku::Player::BLACK;
    win_req.difficulty = gomoku::Difficulty::HARD;
    for (int c = 5; c < 9; ++c) {
        win_req.board[7 * gomoku::BOARD_SIZE + c] = 1;
    }
    auto win_resp = ai.think(win_req);
    assert(win_resp.ok);
    assert(win_resp.best_move.row == 7 &&
           (win_resp.best_move.col == 4 || win_resp.best_move.col == 9));
    std::cout << "[Tactical Win] move=(" << win_resp.best_move.row
              << ", " << win_resp.best_move.col << ")\n";

    // 3. 战术兜底测试：白棋必须堵黑棋 4 连
    gomoku::AIRequest block_req = win_req;
    block_req.current_player = gomoku::Player::WHITE;
    block_req.difficulty = gomoku::Difficulty::MEDIUM;
    block_req.board[7 * gomoku::BOARD_SIZE + 4] = 2;
    auto block_resp = ai.think(block_req);
    assert(block_resp.ok);
    assert(block_resp.best_move.row == 7 && block_resp.best_move.col == 9);
    std::cout << "[Tactical Block 4] move=(" << block_resp.best_move.row
              << ", " << block_resp.best_move.col << ")\n";

    // 4. 战术兜底测试：黑棋中心活三 (_XXX_)，白棋必须立即堵住一端
    gomoku::AIRequest live3_req;
    live3_req.current_player = gomoku::Player::WHITE;
    live3_req.difficulty = gomoku::Difficulty::HARD;
    live3_req.board[7 * gomoku::BOARD_SIZE + 6] = 1;
    live3_req.board[7 * gomoku::BOARD_SIZE + 7] = 1;
    live3_req.board[7 * gomoku::BOARD_SIZE + 8] = 1;
    auto live3_resp = ai.think(live3_req);
    assert(live3_resp.ok);
    assert(live3_resp.best_move.row == 7 &&
           (live3_resp.best_move.col == 5 || live3_resp.best_move.col == 9));
    std::cout << "[Tactical Block Live-3] move=(" << live3_resp.best_move.row
              << ", " << live3_resp.best_move.col << ")\n";

    std::cout << "All 3 difficulty levels and tactical tests passed!\n";
    return 0;
}
