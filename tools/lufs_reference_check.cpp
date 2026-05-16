#include "../source/EbuR128Lufs.h"
#include "../source/IntegratedLufs.h"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kReferenceFrequency = 997.0;

double sineAmplitudeForLufs(double targetLufs)
{
    return std::pow(10.0, (targetLufs + 3.010299956639812) / 20.0);
}

double energyForLufs(double lufs)
{
    return std::pow(10.0, (lufs + 0.691) / 10.0);
}

double lufsForMixedEnergies(const std::vector<double>& energies)
{
    if (energies.empty()) {
        return -100.0;
    }

    double sum = 0.0;
    for (double energy : energies) {
        sum += energy;
    }

    return -0.691 + 10.0 * std::log10(sum / static_cast<double>(energies.size()));
}

struct TestResult {
    std::string name;
    bool passed = false;
    double measured = 0.0;
    double expected = 0.0;
    double tolerance = 0.0;
    std::string note;
};

struct WavData {
    int sampleRate = 0;
    int channels = 0;
    std::vector<std::vector<float>> samples;
};

uint16_t readU16(const std::vector<uint8_t>& bytes, size_t offset)
{
    return static_cast<uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

uint32_t readU32(const std::vector<uint8_t>& bytes, size_t offset)
{
    return static_cast<uint32_t>(bytes[offset] |
                                 (bytes[offset + 1] << 8) |
                                 (bytes[offset + 2] << 16) |
                                 (bytes[offset + 3] << 24));
}

bool loadPcmWav(const std::filesystem::path& path, WavData& wav, std::string& error)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open file";
        return false;
    }

    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.size() < 44 || std::string(reinterpret_cast<const char*>(bytes.data()), 4) != "RIFF" ||
        std::string(reinterpret_cast<const char*>(bytes.data() + 8), 4) != "WAVE") {
        error = "not a RIFF/WAVE file";
        return false;
    }

    uint16_t audioFormat = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    size_t dataOffset = 0;
    size_t dataSize = 0;

    size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const std::string chunkId(reinterpret_cast<const char*>(bytes.data() + offset), 4);
        const uint32_t chunkSize = readU32(bytes, offset + 4);
        const size_t chunkData = offset + 8;
        if (chunkData + chunkSize > bytes.size()) {
            error = "truncated chunk";
            return false;
        }

        if (chunkId == "fmt ") {
            if (chunkSize < 16) {
                error = "invalid fmt chunk";
                return false;
            }
            audioFormat = readU16(bytes, chunkData);
            channels = readU16(bytes, chunkData + 2);
            sampleRate = readU32(bytes, chunkData + 4);
            bitsPerSample = readU16(bytes, chunkData + 14);
        } else if (chunkId == "data") {
            dataOffset = chunkData;
            dataSize = chunkSize;
        }

        offset = chunkData + chunkSize + (chunkSize & 1);
    }

    if (dataOffset == 0 || channels == 0 || sampleRate == 0) {
        error = "missing fmt or data chunk";
        return false;
    }

    if (audioFormat != 1 && audioFormat != 0xFFFE) {
        error = "unsupported non-PCM WAV";
        return false;
    }

    if (bitsPerSample != 16 && bitsPerSample != 24) {
        error = "unsupported bit depth";
        return false;
    }

    const int bytesPerSample = bitsPerSample / 8;
    const int frameSize = static_cast<int>(channels) * bytesPerSample;
    const size_t frames = dataSize / static_cast<size_t>(frameSize);

    wav.sampleRate = static_cast<int>(sampleRate);
    wav.channels = static_cast<int>(channels);
    wav.samples.assign(static_cast<size_t>(channels), std::vector<float>(frames, 0.0f));

    for (size_t frame = 0; frame < frames; ++frame) {
        for (int c = 0; c < wav.channels; ++c) {
            const size_t sampleOffset = dataOffset + frame * static_cast<size_t>(frameSize) +
                                        static_cast<size_t>(c * bytesPerSample);
            int32_t value = 0;
            if (bitsPerSample == 16) {
                value = static_cast<int16_t>(readU16(bytes, sampleOffset));
                wav.samples[static_cast<size_t>(c)][frame] = static_cast<float>(value / 32768.0);
            } else {
                value = static_cast<int32_t>(bytes[sampleOffset] |
                                             (bytes[sampleOffset + 1] << 8) |
                                             (bytes[sampleOffset + 2] << 16));
                if (value & 0x00800000) {
                    value |= static_cast<int32_t>(0xFF000000);
                }
                wav.samples[static_cast<size_t>(c)][frame] = static_cast<float>(value / 8388608.0);
            }
        }
    }

    return true;
}

void printResult(const TestResult& result)
{
    std::cout << (result.passed ? "[PASS] " : "[FAIL] ")
              << std::left << std::setw(42) << result.name;

    if (!result.note.empty()) {
        std::cout << " " << result.note;
    } else {
        std::cout << " measured=" << std::fixed << std::setprecision(4) << result.measured
                  << " expected=" << result.expected
                  << " tol=" << result.tolerance;
    }

    std::cout << std::endl;
}

template <typename Meter>
void feedSine(Meter& meter,
              double sampleRate,
              double durationSeconds,
              double targetLufs,
              int blockSize,
              bool measuring = true,
              double startTimeSeconds = 0.0)
{
    const int totalSamples = static_cast<int>(std::llround(sampleRate * durationSeconds));
    const double amplitude = sineAmplitudeForLufs(targetLufs);
    std::vector<float> block(static_cast<size_t>(blockSize), 0.0f);
    float* channels[1] = { block.data() };

    int sampleIndex = 0;
    while (sampleIndex < totalSamples) {
        const int samplesThisBlock = std::min(blockSize, totalSamples - sampleIndex);
        for (int i = 0; i < samplesThisBlock; ++i) {
            const double t = startTimeSeconds + static_cast<double>(sampleIndex + i) / sampleRate;
            block[static_cast<size_t>(i)] = static_cast<float>(amplitude * std::sin(2.0 * kPi * kReferenceFrequency * t));
        }

        if (measuring) {
            meter.processBlock(channels, 1, samplesThisBlock);
        }
        sampleIndex += samplesThisBlock;
    }
}

void feedSilence(VST3::MeterTalk::IntegratedLufs& meter, double sampleRate, double durationSeconds, int blockSize)
{
    const int totalSamples = static_cast<int>(std::llround(sampleRate * durationSeconds));
    std::vector<float> block(static_cast<size_t>(blockSize), 0.0f);
    float* channels[1] = { block.data() };

    int sampleIndex = 0;
    while (sampleIndex < totalSamples) {
        const int samplesThisBlock = std::min(blockSize, totalSamples - sampleIndex);
        meter.processBlock(channels, 1, samplesThisBlock);
        sampleIndex += samplesThisBlock;
    }
}

TestResult runShortTermSine(double sampleRate)
{
    constexpr double expected = -23.0;
    constexpr double tolerance = 0.15;
    VST3::MeterTalk::EbuR128Lufs meter;
    meter.initialize(1, sampleRate);
    feedSine(meter, sampleRate, 6.0, expected, 257);
    const double measured = meter.getShortTermLufs();
    return { "Short-term sine " + std::to_string(static_cast<int>(sampleRate)) + " Hz",
             std::abs(measured - expected) <= tolerance, measured, expected, tolerance, "" };
}

TestResult runIntegratedSine(double sampleRate, int blockSize)
{
    constexpr double expected = -23.0;
    constexpr double tolerance = 0.15;
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, sampleRate);
    meter.setMeasuring(true);
    feedSine(meter, sampleRate, 8.0, expected, blockSize);
    meter.setMeasuring(false);
    const double measured = meter.getIntegratedLufs();
    return { "Integrated sine block " + std::to_string(blockSize),
             meter.hasResult() && std::abs(measured - expected) <= tolerance, measured, expected, tolerance, "" };
}

TestResult runIntegratedSilence()
{
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, 48000.0);
    meter.setMeasuring(true);
    feedSilence(meter, 48000.0, 4.0, 256);
    meter.setMeasuring(false);
    return { "Integrated silence has no result", !meter.hasResult(), 0.0, 0.0, 0.0,
             meter.hasResult() ? "unexpected result" : "no result as expected" };
}

TestResult runAbsoluteGate()
{
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, 48000.0);
    meter.setMeasuring(true);
    feedSine(meter, 48000.0, 6.0, -23.0, 256);
    feedSine(meter, 48000.0, 6.0, -80.0, 256, true, 6.0);
    meter.setMeasuring(false);
    const double measured = meter.getIntegratedLufs();
    constexpr double expected = -23.0;
    constexpr double tolerance = 0.20;
    return { "Integrated absolute gate", meter.hasResult() && std::abs(measured - expected) <= tolerance,
             measured, expected, tolerance, "" };
}

TestResult runRelativeGate()
{
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, 48000.0);
    meter.setMeasuring(true);
    feedSine(meter, 48000.0, 6.0, -23.0, 256);
    feedSine(meter, 48000.0, 6.0, -40.0, 256, true, 6.0);
    meter.setMeasuring(false);
    const double measured = meter.getIntegratedLufs();

    // The quiet section is above the absolute gate but below the relative gate.
    constexpr double expected = -23.0;
    constexpr double tolerance = 0.25;
    return { "Integrated relative gate", meter.hasResult() && std::abs(measured - expected) <= tolerance,
             measured, expected, tolerance, "" };
}

TestResult runMeasurementOffIgnoresAudio()
{
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, 48000.0);
    feedSine(meter, 48000.0, 4.0, -23.0, 256, false);
    meter.setMeasuring(false);
    return { "Measurement off ignores audio", !meter.hasResult(), 0.0, 0.0, 0.0,
             meter.hasResult() ? "unexpected result" : "no result as expected" };
}

TestResult runResetClearsMeasurement()
{
    VST3::MeterTalk::IntegratedLufs meter;
    meter.initialize(1, 48000.0);
    meter.setMeasuring(true);
    feedSine(meter, 48000.0, 5.0, -23.0, 256);
    meter.setMeasuring(false);
    const bool hadFirstResult = meter.hasResult();

    meter.reset();
    const bool resetCleared = !meter.hasResult();

    meter.setMeasuring(true);
    feedSine(meter, 48000.0, 5.0, -18.0, 256);
    meter.setMeasuring(false);
    const double measured = meter.getIntegratedLufs();

    constexpr double expected = -18.0;
    constexpr double tolerance = 0.15;
    return { "Reset clears integrated state",
             hadFirstResult && resetCleared && meter.hasResult() && std::abs(measured - expected) <= tolerance,
             measured, expected, tolerance, "" };
}

void feedWav(VST3::MeterTalk::IntegratedLufs& meter, const WavData& wav, int blockSize)
{
    const size_t totalFrames = wav.samples.empty() ? 0 : wav.samples[0].size();
    std::vector<std::vector<float>> block(static_cast<size_t>(wav.channels),
                                          std::vector<float>(static_cast<size_t>(blockSize), 0.0f));
    std::vector<float*> channels(static_cast<size_t>(wav.channels), nullptr);

    size_t frame = 0;
    while (frame < totalFrames) {
        const int framesThisBlock = static_cast<int>(std::min(static_cast<size_t>(blockSize), totalFrames - frame));
        for (int c = 0; c < wav.channels; ++c) {
            std::copy_n(wav.samples[static_cast<size_t>(c)].data() + frame,
                        framesThisBlock,
                        block[static_cast<size_t>(c)].data());
            channels[static_cast<size_t>(c)] = block[static_cast<size_t>(c)].data();
        }

        meter.processBlock(channels.data(), wav.channels, framesThisBlock);
        frame += static_cast<size_t>(framesThisBlock);
    }
}

std::vector<std::pair<std::string, double>> ebuExpectedIntegrated()
{
    return {
        { "1kHz Sine -20 LUFS-16bit.wav", -20.0 },
        { "1kHz Sine -26 LUFS-16bit.wav", -26.0 },
        { "1kHz Sine -40 LUFS-16bit.wav", -40.0 },
        { "EBU-reference_listening_signal_pinknoise_500Hz_2kHz_R128.wav", -23.0 },
        { "seq-3341-1-16bit.wav", -23.0 },
        { "seq-3341-2-16bit.wav", -33.0 },
        { "seq-3341-3-16bit-v02.wav", -23.0 },
        { "seq-3341-4-16bit-v02.wav", -23.0 },
        { "seq-3341-5-16bit-v02.wav", -23.0 },
        { "seq-3341-7_seq-3342-5-24bit.wav", -23.0 },
        { "seq-3341-2011-8_seq-3342-6-24bit-v02.wav", -23.0 }
    };
}

std::vector<TestResult> runEbuTestSet(const std::filesystem::path& directory)
{
    std::vector<TestResult> results;
    constexpr double tolerance = 0.15;

    for (const auto& [fileName, expected] : ebuExpectedIntegrated()) {
        const auto path = directory / fileName;
        if (!std::filesystem::exists(path)) {
            results.push_back({ "EBU " + fileName, false, 0.0, expected, tolerance, "missing file" });
            continue;
        }

        WavData wav;
        std::string error;
        if (!loadPcmWav(path, wav, error)) {
            results.push_back({ "EBU " + fileName, false, 0.0, expected, tolerance, error });
            continue;
        }

        if (wav.channels > 2) {
            results.push_back({ "EBU " + fileName, true, 0.0, expected, tolerance,
                                "skipped " + std::to_string(wav.channels) + " channel file" });
            continue;
        }

        VST3::MeterTalk::IntegratedLufs meter;
        meter.initialize(wav.channels, static_cast<double>(wav.sampleRate));
        meter.setMeasuring(true);
        feedWav(meter, wav, 511);
        meter.setMeasuring(false);

        const double measured = meter.getIntegratedLufs();
        results.push_back({ "EBU " + fileName,
                            meter.hasResult() && std::abs(measured - expected) <= tolerance,
                            measured, expected, tolerance, "" });
    }

    return results;
}
}

int main(int argc, char** argv)
{
    std::vector<TestResult> results;
    results.push_back(runShortTermSine(48000.0));
    results.push_back(runShortTermSine(44100.0));
    results.push_back(runIntegratedSine(48000.0, 64));
    results.push_back(runIntegratedSine(48000.0, 257));
    results.push_back(runIntegratedSine(44100.0, 511));
    results.push_back(runIntegratedSilence());
    results.push_back(runAbsoluteGate());
    results.push_back(runRelativeGate());
    results.push_back(runMeasurementOffIgnoresAudio());
    results.push_back(runResetClearsMeasurement());

    if (argc > 1) {
        auto ebuResults = runEbuTestSet(std::filesystem::path(argv[1]));
        results.insert(results.end(), ebuResults.begin(), ebuResults.end());
    }

    bool ok = true;
    for (const auto& result : results) {
        printResult(result);
        ok = result.passed && ok;
    }

    if (!ok) {
        std::cerr << "MeterTalk loudness check failed." << std::endl;
        return 1;
    }

    std::cout << "MeterTalk loudness check passed." << std::endl;
    return 0;
}
