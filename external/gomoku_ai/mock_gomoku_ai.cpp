#include "gomoku_ai.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace gomoku {
namespace {

using Board = std::array<int, BOARD_CELLS>;
using Clock = std::chrono::steady_clock;

constexpr int empty = static_cast<int>(Player::EMPTY);
constexpr int black = static_cast<int>(Player::BLACK);
constexpr int white = static_cast<int>(Player::WHITE);
constexpr double winScore = 900.0;
constexpr std::array<Move, 4> directions{{{1, 0}, {0, 1}, {1, 1}, {1, -1}}};

bool onBoard(int row, int col)
{
    return row >= 0 && row < BOARD_SIZE && col >= 0 && col < BOARD_SIZE;
}

struct Run {
    int length = 1;
    int openEnds = 0;
};

Run runThrough(const Board& board, Move move, Move direction, int player)
{
    Run run;
    for (int sign : {-1, 1}) {
        const int rowStep = sign * direction.row;
        const int colStep = sign * direction.col;
        int row = move.row + rowStep;
        int col = move.col + colStep;
        while (onBoard(row, col) && board[row * BOARD_SIZE + col] == player) {
            ++run.length;
            row += rowStep;
            col += colStep;
        }
        if (onBoard(row, col) && board[row * BOARD_SIZE + col] == empty) {
            ++run.openEnds;
        }
    }
    return run;
}

double potential(const Board& board, Move move, int player)
{
    constexpr std::array<double, 5> closed{{0.0, 0.0, 2.0, 9.0, 54.0}};
    constexpr std::array<double, 5> open{{0.0, 0.0, 6.0, 26.0, 185.0}};
    double score = 0.0;
    for (Move direction : directions) {
        const Run run = runThrough(board, move, direction, player);
        if (run.length >= 5) {
            return winScore;
        }
        if (run.openEnds == 1) {
            score += closed[run.length];
        } else if (run.openEnds == 2) {
            score += open[run.length];
        }
    }
    return score;
}

struct ScoredMove {
    Move move;
    double score;
};

struct Strength {
    double defenseWeight;
    double centerWeight;
    double temperature;
};

constexpr std::array<Strength, 3> strengths{{
    {0.32, 1.15, 14.0},
    {0.76, 0.85, 9.0},
    {1.04, 0.65, 6.0},
}};

} // namespace

struct GomokuAI::Impl {};

GomokuAI::~GomokuAI()
{
    delete impl_;
}

bool GomokuAI::init(const std::string&)
{
    if (!impl_) {
        impl_ = new Impl;
    }
    return true;
}

std::string GomokuAI::last_error() const
{
    return {};
}

AIResponse GomokuAI::think(const AIRequest& req) const
{
    const auto started = Clock::now();
    AIResponse response;
    const auto fail = [&](const char* message) {
        response.error_msg = message;
        response.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count());
        return response;
    };

    if (!impl_) {
        return fail("模拟引擎尚未初始化。");
    }
    const int player = static_cast<int>(req.current_player);
    if (player != black && player != white) {
        return fail("执子方必须为黑棋或白棋。");
    }
    const int level = static_cast<int>(req.difficulty);
    if (level < 0 || level >= static_cast<int>(strengths.size()) || req.time_budget_ms <= 0) {
        return fail("难度或思考时限超出有效范围。");
    }
    if (std::any_of(req.board.begin(), req.board.end(), [](int cell) { return cell < empty || cell > white; })) {
        return fail("棋盘包含未知棋子编码。");
    }
    if (std::none_of(req.board.begin(), req.board.end(), [](int cell) { return cell == empty; })) {
        return fail("棋盘已满。");
    }

    for (int index = 0; index < BOARD_CELLS; ++index) {
        const int cell = req.board[index];
        if (cell == empty) {
            continue;
        }
        const Move move{index / BOARD_SIZE, index % BOARD_SIZE};
        const auto winning = [&](Move direction) { return runThrough(req.board, move, direction, cell).length >= 5; };
        if (std::any_of(directions.begin(), directions.end(), winning)) {
            return fail("棋局已分出胜负。");
        }
    }

    const int opponent = player == black ? white : black;
    const Strength strength = strengths[level];
    const auto deadline = started + std::chrono::milliseconds(req.time_budget_ms);
    constexpr int center = BOARD_SIZE / 2;
    std::vector<ScoredMove> moves;
    moves.reserve(BOARD_CELLS);
    double bestAttack = 0.0;
    double bestDefense = 0.0;
    for (int index = 0; index < BOARD_CELLS; ++index) {
        if (req.board[index] != empty) {
            continue;
        }
        if (!moves.empty() && Clock::now() >= deadline) {
            break;
        }
        const Move move{index / BOARD_SIZE, index % BOARD_SIZE};
        const double attack = potential(req.board, move, player);
        const double defense = potential(req.board, move, opponent);
        bestAttack = std::max(bestAttack, attack);
        bestDefense = std::max(bestDefense, defense);
        const auto distance = std::abs(move.row - center) + std::abs(move.col - center);
        double score = attack + defense * strength.defenseWeight - distance * strength.centerWeight;
        if (attack == winScore) {
            score += 2400.0;
        } else if (defense == winScore) {
            score += 1200.0;
        }
        moves.push_back({move, score});
    }

    std::stable_sort(moves.begin(), moves.end(), [](const ScoredMove& lhs, const ScoredMove& rhs) {
        return lhs.score > rhs.score;
    });
    const ScoredMove& best = moves.front();
    response.ok = true;
    response.best_move = best.move;
    response.win_rate = 0.5 + 0.45 * std::tanh((bestAttack - bestDefense) / 220.0);
    response.search_nodes = 1;

    const auto count = std::min(static_cast<int>(moves.size()), std::max(0, req.top_k));
    if (count > 0) {
        const auto weight = [&](const ScoredMove& move) {
            return std::exp((move.score - best.score) / strength.temperature);
        };
        double totalWeight = 0.0;
        for (const auto& move : moves) {
            totalWeight += weight(move);
        }
        response.top_moves.reserve(count);
        for (int i = 0; i < count; ++i) {
            const ScoredMove& candidate = moves[i];
            response.top_moves.push_back({candidate.move.row, candidate.move.col, weight(candidate) / totalWeight});
        }
    }

    response.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count());
    return response;
}

} // namespace gomoku
