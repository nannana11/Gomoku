#include "gomoku_ai.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>

using namespace gomoku;

namespace {

int index(Move move)
{
    assert(move.row >= 0 && move.row < BOARD_SIZE);
    assert(move.col >= 0 && move.col < BOARD_SIZE);
    return move.row * BOARD_SIZE + move.col;
}

void legal(const AIRequest& request, const AIResponse& response)
{
    if (!response.ok) {
        std::cerr << response.error_msg << '\n';
    }
    assert(response.ok);
    assert(request.board[index(response.best_move)] == 0);
    assert(response.top_moves.size() <= static_cast<std::size_t>(request.top_k));
    assert(response.win_rate >= 0 && response.win_rate <= 1);
    std::set<int> seen;
    double previous = 1.0;
    for (const auto& candidate : response.top_moves) {
        const int at = index({candidate.row, candidate.col});
        assert(request.board[at] == 0);
        assert(seen.insert(at).second);
        assert(candidate.prob >= 0 && candidate.prob <= previous);
        previous = candidate.prob;
    }
}

} // namespace

int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto fixtures = std::filesystem::path(argv[1]);
    GomokuAI engine;
    AIRequest request;
    const auto uninitialized = engine.think(request);
    assert(!uninitialized.ok && uninitialized.failure == AIFailure::Model);
    assert(uninitialized.estimate_source == EstimateSource::Unavailable);
    for (const auto player : {Player::BLACK, Player::WHITE}) {
        for (const auto difficulty : {Difficulty::EASY, Difficulty::MEDIUM, Difficulty::HARD}) {
            AIRequest onlyBlock;
            onlyBlock.current_player = player;
            onlyBlock.difficulty = difficulty;
            onlyBlock.time_budget_ms = 1;
            const int opponent = 3 - static_cast<int>(player);
            for (const int col : {0, 1, 2, 4, 5}) onlyBlock.board[col] = opponent;
            const auto block = engine.think(onlyBlock);
            legal(onlyBlock, block);
            assert(index(block.best_move) == 3);
            assert(block.failure == AIFailure::None);
            assert(block.candidate_source == CandidateSource::Tactical);
            assert(block.estimate_source == EstimateSource::Unavailable);
            assert(block.top_moves.size() == 1 && block.top_moves.front().prob == 0.0);
        }
    }
    const auto invalidValueModel = fixtures / "invalid_value.onnx";
    if (std::filesystem::exists(invalidValueModel)) {
        assert(engine.init(invalidValueModel.u8string()));
        request.board[112] = 1;
        const auto failedValue = engine.think(request);
        assert(!failedValue.ok && failedValue.failure == AIFailure::Model);

        AIRequest onlyBlock;
        for (const int col : {0, 1, 2, 4, 5}) onlyBlock.board[col] = 2;
        const auto block = engine.think(onlyBlock);
        legal(onlyBlock, block);
        assert(index(block.best_move) == 3);
        assert(block.failure == AIFailure::None);
        assert(block.candidate_source == CandidateSource::Tactical);
        assert(block.estimate_source == EstimateSource::Unavailable);
        request.board.fill(0);
    }
    assert(!engine.init((fixtures / "missing.onnx").u8string()));
    assert(!engine.last_error().empty());
    assert(!engine.init((fixtures / "wrong_input.onnx").u8string()));
    assert(engine.last_error().find("input") != std::string::npos);
    if (!engine.init((fixtures / "canonical.onnx").u8string())) {
        std::cerr << engine.last_error() << '\n';
        return 1;
    }

    request.board[0] = 1;
    request.board[10] = 2;
    request.board[112] = 1;
    request.board[224] = 2;
    request.difficulty = Difficulty::EASY;
    auto result = engine.think(request);
    legal(request, result);
    assert(index(result.best_move) == 223);
    assert(result.win_rate == 0.625);
    assert(result.estimate_source == EstimateSource::Model);
    assert(result.candidate_source == CandidateSource::ModelPolicy);
    assert(result.completed_depth == 0 && result.search_trend == SearchTrend::None);
    assert(result.search_nodes == 1);
    assert(result.top_moves.size() == 3);
    assert(index({result.top_moves.front().row, result.top_moves.front().col}) == 223);

    request.top_k = BOARD_CELLS;
    const auto distribution = engine.think(request).top_moves;
    assert(distribution.size() == BOARD_CELLS - 4);
    double probabilityTotal = 0;
    for (const auto& candidate : distribution)
        probabilityTotal += candidate.prob;
    assert(std::abs(probabilityTotal - 1.0) < 1e-12);
    assert(distribution.front().prob == result.top_moves.front().prob);
    request.top_k = 3;

    AIRequest openThree;
    for (int col = 6; col <= 8; ++col) {
        openThree.board[6 * BOARD_SIZE + col] = 1;
        openThree.board[col] = 2;
    }
    openThree.board[112] = 2;
    openThree.board.back() = 2;
    for (const auto difficulty : {Difficulty::MEDIUM, Difficulty::HARD}) {
        openThree.difficulty = difficulty;
        result = engine.think(openThree);
        legal(openThree, result);
        assert(result.search_nodes > 1);
        assert(result.best_move.row == 6 && (result.best_move.col == 5 || result.best_move.col == 9));
        assert(result.estimate_source == EstimateSource::Model && result.win_rate == 0.375);
        assert(result.search_trend == SearchTrend::Advantage);
        assert(result.completed_depth >= 2 && result.completed_depth <= 6);
        if (difficulty == Difficulty::MEDIUM) assert(result.completed_depth == 2);
        assert(result.candidate_source == CandidateSource::AlphaBetaOrder);
        assert(!result.top_moves.empty());
        assert(index({result.top_moves.front().row, result.top_moves.front().col}) == index(result.best_move));
        for (const auto& candidate : result.top_moves) assert(candidate.prob == 0.0);
    }
    openThree.use_policy_prior = false;
    const auto noPrior = engine.think(openThree);
    legal(openThree, noPrior);
    assert(noPrior.estimate_source == EstimateSource::Model && noPrior.win_rate == 0.375);
    assert(noPrior.candidate_source == CandidateSource::AlphaBetaOrder);

    request.current_player = Player::WHITE;
    request.difficulty = Difficulty::EASY;
    result = engine.think(request);
    legal(request, result);
    assert(index(result.best_move) == 223);
    assert(result.win_rate == 0.375);
    assert(result.estimate_source == EstimateSource::Model);
    assert(result.search_nodes == 1);

    request.board[224] = 0;
    request.board[50] = 2;
    result = engine.think(request);
    legal(request, result);
    assert(index(result.best_move) == 224);
    assert(result.win_rate == 0.4375);

    request.difficulty = Difficulty::HARD;
    request.time_budget_ms = 250;
    result = engine.think(request);
    legal(request, result);
    assert(result.search_nodes > 1);
    const int hardElapsed = result.elapsed_ms;
    const int hardNodes = result.search_nodes;
    request.time_budget_ms = 1;
    result = engine.think(request);
    if (result.ok) {
        legal(request, result);
        assert(result.win_rate == 0.4375);
        if (result.search_nodes == 1) {
            assert(index(result.best_move) == 224);
        }
    } else {
        assert(result.failure == AIFailure::Timeout);
        assert(result.error_msg.find("ONNX 根节点推理超过思考时限") != std::string::npos);
    }

    request.board.fill(0);
    request.current_player = Player::BLACK;
    request.difficulty = Difficulty::HARD;
    for (int col = 0; col < 4; ++col) {
        request.board[5 * BOARD_SIZE + col] = 1;
        request.board[11 * BOARD_SIZE + col + 1] = 2;
    }
    result = engine.think(request);
    legal(request, result);
    assert(result.best_move.row == 5 && result.best_move.col == 4);
    assert(result.win_rate == 1 && result.search_nodes == 0);
    assert(result.estimate_source == EstimateSource::Tactical && result.candidate_source == CandidateSource::Tactical);
    for (int col = 0; col < 4; ++col) {
        request.board[5 * BOARD_SIZE + col] = 0;
    }
    request.board[11 * BOARD_SIZE] = 1;
    result = engine.think(request);
    legal(request, result);
    assert(result.best_move.row == 11 && result.best_move.col == 5);
    assert(result.candidate_source == CandidateSource::Tactical);
    assert(result.estimate_source == EstimateSource::Model || result.estimate_source == EstimateSource::Unavailable);

    request.board[11 * BOARD_SIZE] = 0;
    for (auto difficulty : {Difficulty::EASY, Difficulty::MEDIUM, Difficulty::HARD}) {
        request.difficulty = difficulty;
        result = engine.think(request);
        legal(request, result);
        assert(result.win_rate == 0 && result.search_nodes == 0);
        assert(result.estimate_source == EstimateSource::Tactical && result.candidate_source == CandidateSource::Tactical);
        assert(result.top_moves.size() == 2);
        assert(index({result.top_moves[0].row, result.top_moves[0].col}) == 11 * BOARD_SIZE);
        assert(index({result.top_moves[1].row, result.top_moves[1].col}) == 11 * BOARD_SIZE + 5);
    }

    request.board[11 * BOARD_SIZE] = 2;
    assert(engine.think(request).failure == AIFailure::InvalidRequest);
    request.board.fill(1);
    assert(engine.think(request).failure == AIFailure::InvalidRequest);

    request.board.fill(0);
    request.time_budget_ms = 1000;
    request.top_k = BOARD_CELLS;
    request.difficulty = Difficulty::EASY;
    for (int sample = 0; sample < 20; ++sample) {
        result = engine.think(request);
        legal(request, result);
        double selected = -1.0;
        for (const auto& candidate : result.top_moves) {
            if (index({candidate.row, candidate.col}) == index(result.best_move))
                selected = candidate.prob;
        }
        assert(selected >= result.top_moves.front().prob - 0.05);
    }

    const auto unicodePath = fixtures / std::filesystem::u8path("动态棋局.onnx");
    assert(engine.init(unicodePath.u8string()));
    request.top_k = 0;
    request.difficulty = Difficulty::MEDIUM;
    request.board[0] = 1;
    request.board[10] = 2;
    request.board[112] = 1;
    request.board[224] = 2;
    result = engine.think(request);
    legal(request, result);
    assert(result.win_rate == 0.625);
    assert(result.search_nodes > 1);
    assert(result.top_moves.empty());
    std::cout << "formal fixture assertions passed (HARD " << hardElapsed << " ms, " << hardNodes << " nodes)\n";
}
