#include "gomoku_ai.h"

// Match the inference engine's compatibility with the strict-mode MinGW headers.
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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::size_t boardCells = gomoku::BOARD_CELLS;
constexpr std::size_t inputFloats = 3 * boardCells;
constexpr std::size_t recordFloats = inputFloats + boardCells + 1;
constexpr std::size_t floatBytes = 4;
constexpr std::string_view referenceMagic = "GMKREF01";
constexpr std::uint32_t minimumSamples = 100;
constexpr double tolerance = 1e-5;
constexpr const char* inputName = "input";
constexpr std::array<const char*, 2> outputNames{"policy_logits", "value"};
constexpr std::array<int64_t, 4> inputShape{1, 3, gomoku::BOARD_SIZE, gomoku::BOARD_SIZE};
static_assert(sizeof(float) == floatBytes && std::numeric_limits<float>::is_iec559,
    "The reference dossier requires IEEE-754 binary32 floats.");

std::uint32_t decodeU32(const unsigned char* bytes)
{
    return static_cast<std::uint32_t>(bytes[0])
        | (static_cast<std::uint32_t>(bytes[1]) << 8)
        | (static_cast<std::uint32_t>(bytes[2]) << 16)
        | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::uint32_t readHeader(std::ifstream& file, const std::filesystem::path& referencePath)
{
    std::array<char, referenceMagic.size()> magic{};
    std::array<unsigned char, 4> countBytes{};
    if (!file.read(magic.data(), magic.size())
        || std::string_view(magic.data(), magic.size()) != referenceMagic
        || !file.read(reinterpret_cast<char*>(countBytes.data()), countBytes.size())) {
        throw std::runtime_error("Invalid reference header. Expected GMKREF01 and a little-endian sample count.");
    }

    const auto count = decodeU32(countBytes.data());
    if (count < minimumSamples) {
        throw std::runtime_error("The reference dossier must contain at least 100 samples.");
    }
    const auto expectedSize = magic.size() + countBytes.size()
        + static_cast<std::uintmax_t>(count) * recordFloats * floatBytes;
    if (std::filesystem::file_size(referencePath) != expectedSize) {
        throw std::runtime_error("Reference file size does not match its declared sample count.");
    }
    return count;
}

void readRecord(std::ifstream& file, std::array<float, recordFloats>& record, std::uint32_t sample)
{
    std::array<unsigned char, recordFloats * floatBytes> bytes{};
    const std::string context = "Reference sample " + std::to_string(sample);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        throw std::runtime_error(context + " could not be read.");
    }
    for (std::size_t i = 0; i < record.size(); ++i) {
        const auto bits = decodeU32(bytes.data() + i * floatBytes);
        std::memcpy(&record[i], &bits, floatBytes);
    }

    for (std::size_t cell = 0; cell < boardCells; ++cell) {
        int activeChannels = 0;
        for (std::size_t plane = 0; plane < 3; ++plane) {
            const float feature = record[plane * boardCells + cell];
            if (feature != 0.0f && feature != 1.0f) {
                throw std::runtime_error(context + " has a non-binary input value at cell " + std::to_string(cell));
            }
            activeChannels += feature == 1.0f;
        }
        if (activeChannels != 1) {
            throw std::runtime_error(context + " must have exactly one active plane at cell " + std::to_string(cell));
        }
    }

    if (!std::all_of(record.begin() + inputFloats, record.end(), [](float value) { return std::isfinite(value); })) {
        throw std::runtime_error(context + " contains a non-finite reference output.");
    }
}

void requireTensor(const Ort::TypeInfo& type, const std::vector<int64_t>& dimensions, const char* name)
{
    const auto info = type.GetTensorTypeAndShapeInfo();
    auto shape = info.GetShape();
    if (!shape.empty() && shape.front() == -1) {
        shape.front() = 1;
    }
    if (shape != dimensions || info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
        throw std::runtime_error(std::string("Unexpected tensor type or dimensions: ") + name);
    }
}

void requireModelContract(const Ort::Session& session)
{
    if (session.GetInputCount() != 1 || session.GetOutputCount() != outputNames.size()) {
        throw std::runtime_error("The model must expose one input and two outputs.");
    }

    Ort::AllocatorWithDefaultOptions allocator;
    const auto input = session.GetInputNameAllocated(0, allocator);
    if (!input || std::string_view(input.get()) != inputName) {
        throw std::runtime_error("The model input must be named input.");
    }
    requireTensor(session.GetInputTypeInfo(0), {inputShape.begin(), inputShape.end()}, inputName);

    std::array<bool, outputNames.size()> found{};
    for (std::size_t i = 0; i < outputNames.size(); ++i) {
        const auto output = session.GetOutputNameAllocated(i, allocator);
        const std::string_view name = output ? output.get() : "";
        for (std::size_t j = 0; j < outputNames.size(); ++j) {
            if (name == outputNames[j]) {
                requireTensor(session.GetOutputTypeInfo(i), {1, j == 0 ? gomoku::BOARD_CELLS : 1}, outputNames[j]);
                found[j] = true;
                break;
            }
        }
    }
    if (!found[0] || !found[1]) {
        throw std::runtime_error("The model outputs must be named policy_logits and value.");
    }
}

struct Comparison {
    double maximum = 0.0;
    std::uintmax_t finiteCount = 0;
    std::uintmax_t nonFiniteCount = 0;
    std::uint32_t maxSample = 0;
    std::size_t maxIndex = 0;
    std::uint32_t firstNonFiniteSample = 0;
    std::size_t firstNonFiniteIndex = 0;

    void compare(const float* actual, const float* expected, std::size_t count, std::uint32_t sample)
    {
        for (std::size_t i = 0; i < count; ++i) {
            if (!std::isfinite(actual[i])) {
                if (++nonFiniteCount == 1) {
                    firstNonFiniteSample = sample;
                    firstNonFiniteIndex = i;
                }
                continue;
            }

            const double delta = std::abs(static_cast<double>(actual[i]) - static_cast<double>(expected[i]));
            if (++finiteCount == 1 || delta > maximum) {
                maximum = delta;
                maxSample = sample;
                maxIndex = i;
            }
        }
    }

    bool passed() const { return finiteCount != 0 && nonFiniteCount == 0 && maximum < tolerance; }

    void print(const char* name) const
    {
        std::cout << name << ": max_abs_error=";
        if (finiteCount != 0) {
            std::cout << maximum << " (sample " << maxSample << ", index " << maxIndex << ')';
        } else {
            std::cout << "unavailable";
        }
        std::cout << ", non_finite_outputs=" << nonFiniteCount;
        if (nonFiniteCount != 0) {
            std::cout << " (first at sample " << firstNonFiniteSample << ", index " << firstNonFiniteIndex << ')';
        }
        std::cout << '\n';
    }
};

int verify(const std::filesystem::path& modelPath, const std::filesystem::path& referencePath)
{
    std::ifstream reference(referencePath, std::ios::binary);
    if (!reference) {
        throw std::runtime_error("Could not open the reference dossier.");
    }
    const auto count = readHeader(reference, referencePath);

    const auto* runtime = OrtGetApiBase();
    const auto* api = runtime->GetApi(ORT_API_VERSION);
    if (!api) {
        throw std::runtime_error("The loaded ONNX Runtime does not support the SDK API. Use the matching runtime shipped with this tool.");
    }
    Ort::InitApi(api);
    const Ort::Env environment(ORT_LOGGING_LEVEL_WARNING, "GomokuNumericalCheck");
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);
    Ort::Session session(environment, modelPath.c_str(), options);
    requireModelContract(session);

    Comparison policy;
    Comparison value;
    std::array<float, recordFloats> record{};
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const auto input = Ort::Value::CreateTensor<float>(memory, record.data(), inputFloats,
        inputShape.data(), inputShape.size());
    const std::vector<int64_t> policyShape{1, gomoku::BOARD_CELLS};
    const std::vector<int64_t> valueShape{1, 1};
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto sample = i + 1;
        readRecord(reference, record, sample);
        const auto outputs = session.Run(Ort::RunOptions{nullptr}, &inputName, &input, 1,
            outputNames.data(), outputNames.size());
        if (outputs[0].GetTensorTypeAndShapeInfo().GetShape() != policyShape
            || outputs[1].GetTensorTypeAndShapeInfo().GetShape() != valueShape) {
            throw std::runtime_error("The model returned unexpected output shapes for sample " + std::to_string(sample));
        }
        policy.compare(outputs[0].GetTensorData<float>(), record.data() + inputFloats, boardCells, sample);
        value.compare(outputs[1].GetTensorData<float>(), record.data() + inputFloats + boardCells, 1, sample);
    }

    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10)
              << "onnxruntime=" << runtime->GetVersionString() << ", samples=" << count
              << ", threshold=1e-5 (strictly less)\n";
    policy.print(outputNames[0]);
    value.print(outputNames[1]);
    const bool passed = policy.passed() && value.passed();
    std::cout << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[])
#else
int main(int argc, char* argv[])
#endif
{
    if (argc != 3) {
        std::cerr << "Usage: verify_onnx_outputs MODEL.onnx REFERENCE.gmkref\n";
        return 2;
    }

    try {
        return verify(std::filesystem::path(argv[1]), std::filesystem::path(argv[2]));
    } catch (const std::exception& error) {
        std::cerr << "Numerical check could not run: " << error.what() << '\n';
        return 2;
    }
}
