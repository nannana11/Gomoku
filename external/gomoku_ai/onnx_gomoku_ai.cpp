#include "gomoku_ai.h"

// Supply Windows SDK spellings missing in the strict-mode MinGW headers.
#if defined(__MINGW32__)
#include <specstrings.h>
#ifndef _stdcall
#define _stdcall __stdcall
#endif
#ifndef _Frees_ptr_opt_
#define _Frees_ptr_opt_
#endif
#endif
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace gomoku {
namespace {

using Board = std::array<int, BOARD_CELLS>;
using Clock = std::chrono::steady_clock;

constexpr int empty = static_cast<int>(Player::EMPTY);
constexpr int black = static_cast<int>(Player::BLACK);
constexpr int white = static_cast<int>(Player::WHITE);
constexpr const char* inputName = "input";
constexpr const char* policyName = "policy_logits";
constexpr const char* valueName = "value";
constexpr std::array<int64_t, 4> inputShape{1, 3, BOARD_SIZE, BOARD_SIZE};
constexpr std::array<Move, 4> directions{{{1, 0}, {0, 1}, {1, 1}, {1, -1}}};

void initializeRuntimeApi()
{
    static const auto* api = [] {
        const auto* base = OrtGetApiBase();
        const auto* compatible = base ? base->GetApi(ORT_API_VERSION) : nullptr;
        if (compatible) {
            Ort::InitApi(compatible);
        }
        return compatible;
    }();
    if (!api) {
        throw std::runtime_error("ONNX Runtime 与构建使用的 API 版本不兼容。请检查程序目录中的推理运行库。");
    }
}

int other(int player)
{
    return player == black ? white : black;
}

Move coordinates(int index)
{
    return {index / BOARD_SIZE, index % BOARD_SIZE};
}

bool inside(int row, int col)
{
    return row >= 0 && row < BOARD_SIZE && col >= 0 && col < BOARD_SIZE;
}

bool formsFive(const Board& board, int index, int player)
{
    const auto [row, col] = coordinates(index);
    for (const auto [dr, dc] : directions) {
        int length = 1;
        for (int sign : {-1, 1}) {
            const auto rowStep = sign * dr;
            const auto colStep = sign * dc;
            int r = row + rowStep;
            int c = col + colStep;
            while (inside(r, c) && board[r * BOARD_SIZE + c] == player) {
                ++length;
                r += rowStep;
                c += colStep;
            }
        }
        if (length >= 5) {
            return true;
        }
    }
    return false;
}

template<std::size_t Size>
void checkTensor(const Ort::TypeInfo& type, const std::array<int64_t, Size>& tail, const char* name)
{
    const auto tensor = type.GetTensorTypeAndShapeInfo();
    const auto shape = tensor.GetShape();
    const bool validBatch = !shape.empty() && (shape.front() == 1 || shape.front() == -1);
    if (tensor.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || !validBatch ||
        shape.size() != Size + 1 || !std::equal(tail.begin(), tail.end(), shape.begin() + 1)) {
        throw std::runtime_error(std::string("模型张量形状或类型不符合协议：") + name);
    }
}

void validateModel(const Ort::Session& session)
{
    if (session.GetInputCount() != 1 || session.GetOutputCount() != 2) {
        throw std::runtime_error("模型必须包含一个输入和两个输出。");
    }

    Ort::AllocatorWithDefaultOptions allocator;
    const auto name = session.GetInputNameAllocated(0, allocator);
    if (!name || std::string_view(name.get()) != inputName) {
        throw std::runtime_error("模型输入节点必须命名为 input。");
    }
    checkTensor(session.GetInputTypeInfo(0), std::array<int64_t, 3>{3, BOARD_SIZE, BOARD_SIZE}, inputName);

    bool foundPolicy = false;
    bool foundValue = false;
    for (std::size_t i = 0; i < session.GetOutputCount(); ++i) {
        const auto output = session.GetOutputNameAllocated(i, allocator);
        const std::string_view outputName = output ? output.get() : "";
        if (outputName == policyName) {
            checkTensor(session.GetOutputTypeInfo(i), std::array<int64_t, 1>{BOARD_CELLS}, policyName);
            foundPolicy = true;
        } else if (outputName == valueName) {
            checkTensor(session.GetOutputTypeInfo(i), std::array<int64_t, 1>{1}, valueName);
            foundValue = true;
        }
    }
    if (!foundPolicy || !foundValue) {
        throw std::runtime_error("模型输出必须命名为 policy_logits 和 value。");
    }
}

struct Prior {
    int index;
    double probability;
};

struct Evaluation {
    double value;
    std::vector<Prior> priors;
};

class RunDeadline {
public:
    explicit RunDeadline(Clock::time_point stopAt)
        : stopAt_(stopAt), timer_([this] {
            std::unique_lock lock(mutex_);
            if (!finished_.wait_until(lock, stopAt_, [this] { return done_; })) {
                // The ONNX API supports signaling termination from another thread.
                if (auto* status = Ort::GetApi().RunOptionsSetTerminate(options_)) {
                    Ort::GetApi().ReleaseStatus(status);
                }
            }
        })
    {
    }

    ~RunDeadline()
    {
        {
            std::lock_guard lock(mutex_);
            done_ = true;
        }
        finished_.notify_one();
        timer_.join();
    }

    const Ort::RunOptions& options() const { return options_; }
    bool expired() const { return Clock::now() >= stopAt_; }

private:
    Clock::time_point stopAt_;
    Ort::RunOptions options_;
    std::mutex mutex_;
    std::condition_variable finished_;
    bool done_ = false;
    std::thread timer_;
};

class Network {
public:
    explicit Network(Ort::Session& session, const RunDeadline* deadline)
        : session_(session), deadline_(deadline),
          memory_(Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)),
          input_(Ort::Value::CreateTensor<float>(memory_, features_.data(), features_.size(),
              inputShape.data(), inputShape.size()))
    {
    }

    std::optional<Evaluation> evaluate(const Board& board, int player)
    {
        if (deadline_ && deadline_->expired()) {
            return std::nullopt;
        }
        const auto started = Clock::now();
        const auto opponent = other(player);
        for (int i = 0; i < BOARD_CELLS; ++i) {
            features_[i] = static_cast<float>(board[i] == player);
            features_[BOARD_CELLS + i] = static_cast<float>(board[i] == opponent);
            features_[2 * BOARD_CELLS + i] = static_cast<float>(board[i] == empty);
        }

        constexpr std::array<const char*, 2> outputs{policyName, valueName};
        const Ort::RunOptions unlimited{nullptr};
        const auto& options = deadline_ ? deadline_->options() : unlimited;
        std::vector<Ort::Value> values;
        try {
            values = session_.Run(options, &inputName, &input_, 1, outputs.data(), outputs.size());
        } catch (const Ort::Exception&) {
            if (deadline_ && deadline_->expired()) {
                return std::nullopt;
            }
            throw;
        }
        if (deadline_ && deadline_->expired()) {
            return std::nullopt;
        }
        if (values[0].GetTensorTypeAndShapeInfo().GetShape() != std::vector<int64_t>{1, BOARD_CELLS} ||
            values[1].GetTensorTypeAndShapeInfo().GetShape() != std::vector<int64_t>{1, 1}) {
            throw std::runtime_error("模型本次推理输出的张量形状不符合协议。");
        }

        const double value = values[1].GetTensorData<float>()[0];
        if (!std::isfinite(value) || value < -1.000001 || value > 1.000001) {
            throw std::runtime_error("模型输出了无效的局面估值。");
        }

        const float* logits = values[0].GetTensorData<float>();
        Evaluation evaluation{std::clamp(value, -1.0, 1.0), {}};
        evaluation.priors.reserve(BOARD_CELLS);
        double peak = -std::numeric_limits<double>::infinity();
        for (int i = 0; i < BOARD_CELLS; ++i) {
            if (board[i] != empty) {
                continue;
            }
            if (!std::isfinite(logits[i])) {
                throw std::runtime_error("模型输出了无效的策略分数。");
            }
            peak = std::max(peak, static_cast<double>(logits[i]));
            evaluation.priors.push_back({i, logits[i]});
        }
        double total = 0.0;
        for (auto& prior : evaluation.priors) {
            prior.probability = std::exp(prior.probability - peak);
            total += prior.probability;
        }
        for (auto& prior : evaluation.priors) {
            prior.probability /= total;
        }
        longestEvaluation_ = std::max(longestEvaluation_, Clock::now() - started);
        return evaluation;
    }

    bool fitsBefore(Clock::time_point deadline) const
    {
        return Clock::now() + longestEvaluation_ + std::chrono::milliseconds(1) < deadline;
    }

private:
    Ort::Session& session_;
    const RunDeadline* deadline_;
    std::array<float, 3 * BOARD_CELLS> features_{};
    Ort::MemoryInfo memory_;
    Ort::Value input_;
    Clock::duration longestEvaluation_{};
};

struct Node {
    struct Edge {
        int index;
        double prior;
        int visits = 0;
        double valueSum = 0;
        std::unique_ptr<Node> child;

        double mean() const { return visits == 0 ? 0.0 : valueSum / visits; }
    };

    std::vector<Edge> edges;
    std::optional<double> terminalValue;
    int visits = 0;
};

void expand(Node& node, const Evaluation& eval)
{
    node.edges.reserve(eval.priors.size());
    for (const auto& [index, probability] : eval.priors) {
        node.edges.push_back({index, probability, 0, 0.0, nullptr});
    }
}

Node::Edge& selectEdge(Node& node)
{
    const double exploration = 1.45 * std::sqrt(node.visits + 1.0);
    const auto score = [exploration](const Node::Edge& edge) {
        return edge.mean() + exploration * edge.prior / (1.0 + edge.visits);
    };
    return *std::max_element(node.edges.begin(), node.edges.end(), [&](const auto& left, const auto& right) {
        return score(left) < score(right);
    });
}

bool simulate(Node& root, const Board& initial, int player, int stones, Network& network,
    Clock::time_point deadline, int& nodes)
{
    struct Step { Node* parent; Node::Edge* edge; };
    std::array<Step, BOARD_CELLS> path;
    int depth = 0;
    Board board = initial;
    Node* current = &root;
    double leafValue = 0.0;
    for (;;) {
        auto& edge = selectEdge(*current);
        path[depth++] = {current, &edge};
        board[edge.index] = player;
        ++stones;
        if (!edge.child) {
            auto child = std::make_unique<Node>();
            if (formsFive(board, edge.index, player)) {
                child->terminalValue = -1.0;
            } else if (stones == BOARD_CELLS) {
                child->terminalValue = 0.0;
            } else {
                if (!network.fitsBefore(deadline)) {
                    return false;
                }
                const auto eval = network.evaluate(board, other(player));
                if (!eval) {
                    return false;
                }
                expand(*child, *eval);
                leafValue = eval->value;
            }
            current = child.get();
            edge.child = std::move(child);
            ++nodes;
            break;
        }
        current = edge.child.get();
        if (current->terminalValue) {
            break;
        }
        player = other(player);
    }

    if (current->terminalValue) {
        leafValue = *current->terminalValue;
    }
    ++current->visits;
    // Each stored edge value is from the player who chose that edge.
    while (depth > 0) {
        const auto [parent, edge] = path[--depth];
        leafValue = -leafValue;
        ++parent->visits;
        ++edge->visits;
        edge->valueSum += leafValue;
    }
    return true;
}

struct Choice {
    int index;
    double probability;
    double openingValue;
};

std::vector<Choice> policyChoices(const Evaluation& evaluation)
{
    std::vector<Choice> choices;
    choices.reserve(evaluation.priors.size());
    for (const auto& [index, probability] : evaluation.priors) {
        choices.push_back({index, probability, probability});
    }
    return choices;
}

std::vector<Choice> searchChoices(const Node& root)
{
    std::vector<Choice> choices;
    for (const auto& edge : root.edges) {
        if (edge.visits > 0) {
            choices.push_back({edge.index, static_cast<double>(edge.visits) / root.visits, (edge.mean() + 1.0) / 2.0});
        }
    }
    return choices;
}

void rank(std::vector<Choice>& choices)
{
    std::stable_sort(choices.begin(), choices.end(), [](const Choice& left, const Choice& right) {
        return left.probability > right.probability;
    });
}

int selectOpening(const std::vector<Choice>& choices, double margin, double temperature)
{
    const auto best = std::max_element(choices.begin(), choices.end(), [](const Choice& left, const Choice& right) {
        return left.openingValue < right.openingValue;
    });
    std::vector<double> weights;
    weights.reserve(choices.size());
    for (const auto& choice : choices) {
        const double scaled = choice.probability / choices.front().probability;
        const bool safe = choice.openingValue >= best->openingValue - margin;
        weights.push_back(safe ? std::pow(scaled, 1.0 / temperature) : 0.0);
    }
    thread_local std::mt19937 random(std::random_device{}());
    std::discrete_distribution<std::size_t> pick(weights.begin(), weights.end());
    return choices[pick(random)].index;
}

void setMove(AIResponse& response, int index, const std::vector<Choice>& choices, int topK)
{
    response.ok = true;
    response.best_move = coordinates(index);
    const int count = std::clamp(topK, 0, static_cast<int>(choices.size()));
    response.top_moves.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto cell = coordinates(choices[i].index);
        response.top_moves.push_back({cell.row, cell.col, choices[i].probability});
    }
}

void forceMove(AIResponse& response, const std::vector<int>& cells, int topK)
{
    const double probability = 1.0 / cells.size();
    std::vector<Choice> choices;
    choices.reserve(cells.size());
    for (int index : cells) {
        choices.push_back({index, probability, 0.0});
    }
    setMove(response, cells.front(), choices, topK);
}

AIResponse predict(Ort::Session& session, const AIRequest& request, Clock::time_point started)
{
    const int player = static_cast<int>(request.current_player);
    if (player != black && player != white) {
        throw std::invalid_argument("执子方必须为黑棋或白棋。");
    }
    switch (request.difficulty) {
    case Difficulty::EASY:
    case Difficulty::MEDIUM:
    case Difficulty::HARD:
        break;
    default:
        throw std::invalid_argument("AI 难度无效。");
    }
    if (request.time_budget_ms <= 0) {
        throw std::invalid_argument("思考时限必须大于零。");
    }
    const auto& board = request.board;
    if (std::any_of(board.begin(), board.end(), [](int cell) { return cell < empty || cell > white; })) {
        throw std::invalid_argument("棋盘包含未知棋子编码。");
    }
    const int stones = BOARD_CELLS - static_cast<int>(std::count(board.begin(), board.end(), empty));
    if (stones == BOARD_CELLS) {
        throw std::invalid_argument("棋盘已满。");
    }

    std::vector<int> immediateWins;
    std::vector<int> mustBlock;
    for (int i = 0; i < BOARD_CELLS; ++i) {
        if (board[i] == empty) {
            if (formsFive(board, i, player)) {
                immediateWins.push_back(i);
            } else if (formsFive(board, i, other(player))) {
                mustBlock.push_back(i);
            }
        } else if (formsFive(board, i, board[i])) {
            throw std::invalid_argument("棋局已分出胜负。");
        }
    }

    AIResponse response;
    if (!immediateWins.empty()) {
        response.win_rate = 1.0;
        forceMove(response, immediateWins, request.top_k);
        return response;
    }
    if (mustBlock.size() > 1) {
        // A single move cannot cover multiple distinct winning points.
        response.win_rate = 0.0;
        forceMove(response, mustBlock, request.top_k);
        return response;
    }

    const auto budget = std::chrono::milliseconds(request.time_budget_ms);
    const auto cleanupAllowance = std::min(std::chrono::milliseconds(20), budget / 4);
    const auto searchDeadline = started + budget - cleanupAllowance;
    std::optional<RunDeadline> deadline;
    if (request.difficulty == Difficulty::HARD) {
        deadline.emplace(searchDeadline);
    }
    Network network(session, deadline ? &*deadline : nullptr);
    const auto evaluation = network.evaluate(board, player);
    if (!evaluation) {
        throw std::runtime_error("ONNX 根节点推理超过思考时限。");
    }
    response.win_rate = (evaluation->value + 1.0) / 2.0;
    response.search_nodes = 1;
    if (!mustBlock.empty()) {
        forceMove(response, mustBlock, request.top_k);
        return response;
    }

    std::vector<Choice> choices;
    if (request.difficulty == Difficulty::HARD) {
        Node root;
        expand(root, *evaluation);
        constexpr int maxSimulations = 800;
        for (int i = 0; i < maxSimulations && network.fitsBefore(searchDeadline); ++i) {
            if (!simulate(root, board, player, stones, network, searchDeadline, response.search_nodes)) {
                break;
            }
        }
        choices = searchChoices(root);
    }
    if (choices.empty()) {
        choices = policyChoices(*evaluation);
    }

    rank(choices);
    int best = choices.front().index;
    if (stones < 4) {
        const bool easy = request.difficulty == Difficulty::EASY;
        best = selectOpening(choices, easy ? 0.05 : 0.03, easy ? 1.5 : 0.8);
    }
    setMove(response, best, choices, request.top_k);
    return response;
}

} // namespace

struct GomokuAI::Impl {
    std::optional<Ort::Env> environment;
    std::optional<Ort::Session> session;
    std::string lastError;
};

GomokuAI::~GomokuAI()
{
    delete impl_;
}

bool GomokuAI::init(const std::string& modelPath)
{
    if (!impl_) {
        impl_ = new Impl;
    }
    try {
        if (modelPath.empty()) {
            throw std::invalid_argument("未提供 ONNX 模型文件路径。");
        }
        const auto path = std::filesystem::u8path(modelPath);
        if (!std::filesystem::is_regular_file(path)) {
            throw std::invalid_argument("找不到 ONNX 模型文件：" + modelPath);
        }
        if (!impl_->environment) {
            initializeRuntimeApi();
            impl_->environment.emplace(ORT_LOGGING_LEVEL_WARNING, "gomoku");
            impl_->environment->DisableTelemetryEvents();
        }
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(1);
        options.SetInterOpNumThreads(1);
        options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        Ort::Session session(*impl_->environment, path.c_str(), options);
        validateModel(session);
        impl_->session.emplace(std::move(session));
        impl_->lastError.clear();
        return true;
    } catch (const std::exception& error) {
        impl_->lastError = error.what();
    } catch (...) {
        impl_->lastError = "加载 ONNX 模型时发生未知错误。";
    }
    return false;
}

std::string GomokuAI::last_error() const
{
    return impl_ ? impl_->lastError : std::string{};
}

AIResponse GomokuAI::think(const AIRequest& req) const
{
    const auto started = Clock::now();
    AIResponse response;
    try {
        if (!impl_ || !impl_->session) {
            throw std::runtime_error("ONNX 引擎尚未初始化。");
        }
        response = predict(*impl_->session, req, started);
    } catch (const std::exception& error) {
        response.error_msg = error.what();
    } catch (...) {
        response.error_msg = "ONNX 推理时发生未知错误。";
    }
    response.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count());
    return response;
}

} // namespace gomoku
