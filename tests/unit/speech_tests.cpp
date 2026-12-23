#include "core/compute_device.hpp"
#include "core/file_download.hpp"
#include "speech/audio_clip.hpp"
#include "speech/russian_letters.hpp"
#include "speech/speech_model.hpp"
#include "speech/text.hpp"
#include "speech/vocabulary.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace rtx::speech;
using rtx::core::ComputeDevice;
using rtx::core::curlArguments;
using rtx::core::describeCurlFailure;
using rtx::core::FileDownload;
using rtx::core::findComputeDevice;
using rtx::core::formatSize;
using rtx::core::GpuDescription;
using rtx::core::makeComputeDevices;
using rtx::core::matchGpu;

namespace {

// A square wave: `background` everywhere, `level` between 20 % and 70 % of the time.
AudioClip makeClip(double seconds, float level, float background = 0.0005F) {
    const auto size = static_cast<std::size_t>(seconds * kSampleRate);
    AudioClip clip;
    for (std::size_t i = 0; i < size; ++i) {
        const float amplitude = i >= size / 5 && i < size * 7 / 10 ? level : background;
        clip.samples.push_back((i / 40) % 2 == 0 ? amplitude : -amplitude);
    }
    return clip;
}

// An empty directory that is removed afterwards.
class TemporaryDirectory {
public:
    // The name is random because CTest may run several tests at the same time.
    TemporaryDirectory()
        : path_(std::filesystem::temp_directory_path() /
                ("rtx-viewer-speech-tests моделі " + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(path_);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    TemporaryDirectory(TemporaryDirectory&&) = delete;
    TemporaryDirectory& operator=(TemporaryDirectory&&) = delete;
    ~TemporaryDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

    void write(const std::string& name, std::size_t bytes) const {
        std::ofstream(path_ / name, std::ios::binary) << std::string(bytes, 'x');
    }

private:
    std::filesystem::path path_;
};

}  // namespace

TEST_CASE("clips that are too short or silent are not usable", "[speech]") {
    CHECK(judgeClip({}) == ClipVerdict::TooShort);
    CHECK(judgeClip(makeClip(0.2, 0.5F)) == ClipVerdict::TooShort);
    CHECK(judgeClip(makeClip(1.0, 0.0F)) == ClipVerdict::Silent);
    CHECK(judgeClip(makeClip(1.0, 0.004F, 0.004F)) == ClipVerdict::Silent);  // even noise
    CHECK(judgeClip(makeClip(1.0, 0.05F, 0.05F)) == ClipVerdict::Usable);    // no pause
    CHECK(judgeClip(makeClip(1.0, 0.001F)) == ClipVerdict::Silent);
    CHECK(judgeClip(makeClip(1.0, 0.1F)) == ClipVerdict::Usable);
    CHECK(judgeClip(makeClip(1.0, 0.01F)) == ClipVerdict::Usable);  // quiet speech
    CHECK(makeClip(2.0, 0.1F).seconds() == 2.0);

    AudioClip click = makeClip(1.0, 0.0005F);
    for (std::size_t i = 100; i < 400; ++i) {
        click.samples[i] = 0.5F;
    }
    CHECK(judgeClip(click) == ClipVerdict::Silent);
}

TEST_CASE("trimming keeps UTF-8 text intact", "[speech]") {
    CHECK(trimmed("  \t\r\n ").empty());
    CHECK(trimmed(" Привіт, світе \n") == "Привіт, світе");
}

TEST_CASE("Russian letters are recognised, Ukrainian ones are not", "[speech]") {
    for (const char* letter : {"ё", "ъ", "ы", "э", "Ё", "Ъ", "Ы", "Э"}) {
        CAPTURE(letter);
        CHECK(hasRussianLetter(letter));
        CHECK(hasRussianLetter(std::string{"ви в"} + letter + "беретеся"));
        CHECK(hasRussianLetter(std::string_view{letter}.substr(1), letter[0]));
    }
    CHECK_FALSE(hasRussianLetter("абвгґдеєжзиіїйклмнопрстуфхцчшщьюя"));
    CHECK_FALSE(hasRussianLetter("АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ"));
    CHECK_FALSE(hasRussianLetter("з'їзд, об’єкт — Vulkan swapchain"));
    CHECK_FALSE(hasRussianLetter(""));
    CHECK_FALSE(hasRussianLetter("", '\xD1'));
    CHECK_FALSE(hasRussianLetter("\x8F", '\xD1'));  // я
}

TEST_CASE("the vocabulary has one term per line", "[speech]") {
    const Vocabulary v = parseVocabulary(
        "\xEF\xBB\xBF# comment\r\nHIPRT\r\n\r\n  ray tracing  # note\r\nHIPRT\nсцена");
    CHECK(v.terms == std::vector<std::string>{"HIPRT", "ray tracing", "сцена"});
    CHECK(v.prompt() == "HIPRT, ray tracing, сцена.");
    CHECK(parseVocabulary("").prompt().empty());
    CHECK(parseVocabulary("# only a comment").terms.empty());
}

TEST_CASE("a missing vocabulary file is an error", "[speech]") {
    const TemporaryDirectory directory;
    CHECK_FALSE(loadVocabulary(directory.path() / "missing.txt"));
    std::ofstream(directory.path() / "terms.txt") << "Vulkan\nviewport\n";
    const auto v = loadVocabulary(directory.path() / "terms.txt");
    REQUIRE(v);
    CHECK(v->terms.size() == 2);
}

TEST_CASE("speech devices: discrete GPUs, integrated GPUs, CPU", "[speech]") {
    const std::array gpus = {
        GpuDescription{.name = "Integrated", .discrete = false, .integrated = true},
        GpuDescription{.name = "Big", .discrete = true, .integrated = false},
        GpuDescription{.name = "Software", .discrete = false, .integrated = false},
        GpuDescription{.name = "Big", .discrete = true, .integrated = false},
    };
    const auto devices = makeComputeDevices(gpus);
    REQUIRE(devices.size() == 4);
    CHECK(devices[0].name == "Big");
    CHECK(devices[0].occurrence == 0);
    CHECK(devices[1].name == "Big");
    CHECK(devices[1].occurrence == 1);
    CHECK(devices[2].name == "Integrated");
    CHECK(devices[3].kind == ComputeDevice::Kind::Cpu);

    // The recogniser may list the GPUs in another order.
    const std::vector<std::string> names{"Integrated", "Big", "Big"};
    CHECK(matchGpu(devices[0], names) == 1);
    CHECK(matchGpu(devices[1], names) == 2);
    CHECK(matchGpu(devices[2], names) == 0);
    CHECK_FALSE(matchGpu(devices[3], names));
    CHECK_FALSE(matchGpu(devices[1], std::span{names}.first(2)));

    CHECK(findComputeDevice(devices, "integ") == 2);
    CHECK(findComputeDevice(devices, "CPU") == 3);
    CHECK_FALSE(findComputeDevice(devices, "nothing"));
    CHECK_FALSE(findComputeDevice(devices, ""));
    CHECK(makeComputeDevices({}).size() == 1);
}

TEST_CASE("the model list has known models first, then other files", "[speech]") {
    const TemporaryDirectory directory;
    const auto known = listModels(directory.path() / "missing");
    REQUIRE(known.size() >= 2);
    CHECK(std::ranges::none_of(known, &ModelInfo::installed));
    CHECK(defaultModel(known) == 0);

    directory.write("ggml-zeta.bin", 10);
    directory.write("ggml-alpha.bin", 10);
    directory.write("ggml-.bin", 10);
    directory.write("readme.txt", 10);
    directory.write("ggml-beta.bin.part", 10);
    directory.write(known[0].fileName(), 10);  // wrong size: incomplete or damaged
    const auto models = listModels(directory.path());
    REQUIRE(models.size() == known.size() + 2);
    CHECK_FALSE(models[0].installed);
    CHECK(models[known.size()].name == "alpha");
    CHECK(models[known.size()].installed);
    CHECK_FALSE(models[known.size()].downloadable);
    CHECK(models[known.size() + 1].name == "zeta");
    CHECK(defaultModel(models) == known.size());
    CHECK(findModel(models, "zeta") == known.size() + 1);
    CHECK_FALSE(findModel(models, "omega"));
}

TEST_CASE("downloads use HTTPS and a pinned revision", "[speech]") {
    const auto models = listModels({});
    const std::string url = remoteFile(models[0], "models").url;
    CHECK(url.starts_with("https://huggingface.co/ggerganov/whisper.cpp/resolve/"));
    CHECK(url.ends_with("/ggml-large-v3-turbo-q5_0.bin"));
    CHECK(url.find("/main/") == std::string::npos);
    CHECK(formatSize(models[0].bytes) == "574 MB");

    const auto arguments = curlArguments(url, "models/x.part");
    CHECK(arguments.front() == "-q");
    CHECK(arguments.back() == url);
    CHECK(std::ranges::count(arguments, "=https") == 2);
    CHECK_FALSE(describeCurlFailure(6).empty());
    CHECK(describeCurlFailure(99).find("99") != std::string::npos);
}

TEST_CASE("a complete partial file becomes the model without a network", "[speech]") {
    const TemporaryDirectory directory;
    const ModelInfo model{
        .name = "tiny", .note = {}, .bytes = 100, .installed = false, .downloadable = true};
    directory.write("ggml-tiny.bin.part", 100);
    FileDownload download;
    CHECK(download.state() == FileDownload::State::Idle);
    download.start(remoteFile(model, directory.path()));
    CHECK(download.state() == FileDownload::State::Finished);
    CHECK(std::filesystem::exists(directory.path() / "ggml-tiny.bin"));
    CHECK_FALSE(std::filesystem::exists(directory.path() / "ggml-tiny.bin.part"));
}

TEST_CASE("a download without enough disk space fails before it starts", "[speech]") {
    const TemporaryDirectory directory;
    const ModelInfo model{.name = "huge",
                          .note = {},
                          .bytes = std::uintmax_t{1} << 60U,
                          .installed = false,
                          .downloadable = true};
    FileDownload download;
    download.start(remoteFile(model, directory.path()));
    CHECK(download.state() == FileDownload::State::Failed);
    CHECK(download.error().find("disk space") != std::string::npos);
}
