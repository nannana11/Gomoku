#include "gomoku_ai.h"

#include <cassert>
#include <iostream>

int main() {
    gomoku::GomokuAI ai;
    assert(ai.init("gomoku_model.onnx"));

    // 1. 空棋盘测试（前 4 手安全采样）
    gomoku::AIRequest req;
    req.current_player = gomoku::Player::BLACK;
    req.difficulty = gomoku::Difficulty::HARD;
    req.top_k = 3;

    auto resp = ai.think(req);
    assert(resp.ok);
    assert(resp.best_move.row >= 0 && resp.best_move.row < gomoku::BOARD_SIZE);
    assert(resp.best_move.col >= 0 && resp.best_move.col < gomoku::BOARD_SIZE);
    std::cout << "[Test 1] Empty board best move: (" << resp.best_move.row
              << ", " << resp.best_move.col << "), win_rate=" << resp.win_rate
              << ", elapsed=" << resp.elapsed_ms << "ms\n";

    // 2. 战术兜底测试：黑棋已有 4 连，必须一步成五
    gomoku::AIRequest win_req;
    win_req.current_player = gomoku::Player::BLACK;
    for (int c = 5; c < 9; ++c) {
        win_req.board[7 * gomoku::BOARD_SIZE + c] = 1;
    }
    auto win_resp = ai.think(win_req);
    assert(win_resp.ok);
    assert(win_resp.best_move.row == 7 &&
           (win_resp.best_move.col == 4 || win_resp.best_move.col == 9));
    std::cout << "[Test 2] Immediate win move: (" << win_resp.best_move.row
              << ", " << win_resp.best_move.col << ")\n";

    // 3. 战术兜底测试：白棋必须堵黑棋 4 连
    gomoku::AIRequest block_req = win_req;
    block_req.current_player = gomoku::Player::WHITE;
    block_req.board[7 * gomoku::BOARD_SIZE + 4] = 2; // 堵住一头，另一头 (7, 9) 必堵
    auto block_resp = ai.think(block_req);
    assert(block_resp.ok);
    assert(block_resp.best_move.row == 7 && block_resp.best_move.col == 9);
    std::cout << "[Test 3] Mandatory block move: (" << block_resp.best_move.row
              << ", " << block_resp.best_move.col << ")\n";

    std::cout << "All Day-1 baseline tests passed!\n";
    return 0;
}
