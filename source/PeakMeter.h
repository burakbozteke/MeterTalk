#pragma once

#include <array>
#include <algorithm>
#include <cmath>

namespace VST3 {
namespace MeterTalk {

class PeakMeter {
public:
    PeakMeter()
        : m_samplePeakDb(kSilenceDb),
          m_truePeakDb(kSilenceDb)
    {
        initializeOversamplingCoefficients();
        reset();
    }

    void reset()
    {
        m_samplePeakDb = kSilenceDb;
        m_truePeakDb = kSilenceDb;
        for (auto& channelHistory : m_history) {
            channelHistory.fill(0.0);
        }
        m_historyIndex.fill(0);
        m_historyFilled.fill(false);
    }

    void processBlock(float** inputs, int numChannels, int numSamples)
    {
        if (!inputs || numChannels <= 0 || numSamples <= 0) {
            m_samplePeakDb = kSilenceDb;
            m_truePeakDb = kSilenceDb;
            return;
        }

        const int channelsToProcess = std::min(numChannels, kMaxChannels);
        double samplePeak = 0.0;
        double truePeak = 0.0;

        for (int c = 0; c < channelsToProcess; ++c) {
            if (!inputs[c]) {
                continue;
            }

            for (int i = 0; i < numSamples; ++i) {
                const float current = inputs[c][i];
                samplePeak = std::max(samplePeak, static_cast<double>(std::abs(current)));

                pushHistory(c, static_cast<double>(current));
                truePeak = std::max(truePeak, static_cast<double>(std::abs(current)));

                if (m_historyFilled[static_cast<size_t>(c)]) {
                    for (int phase = 1; phase < kOversampleFactor; ++phase) {
                        truePeak = std::max(truePeak, std::abs(processOversampledPhase(c, phase)));
                    }
                }
            }
        }

        m_samplePeakDb = amplitudeToDb(samplePeak);
        m_truePeakDb = amplitudeToDb(truePeak);
    }

    double getPeakDb() const
    {
        return m_truePeakDb;
    }

    double getSamplePeakDb() const
    {
        return m_samplePeakDb;
    }

private:
    static constexpr int kMaxChannels = 2;
    static constexpr int kOversampleFactor = 4;
    static constexpr int kTapsPerPhase = 16;
    static constexpr int kFilterTaps = kOversampleFactor * kTapsPerPhase;
    static constexpr double kSilenceDb = -100.0;
    static constexpr double kPi = 3.14159265358979323846264338327950288;

    static double amplitudeToDb(double amplitude)
    {
        if (amplitude <= 0.0) {
            return kSilenceDb;
        }

        return 20.0 * std::log10(amplitude);
    }

    static double sinc(double x)
    {
        if (std::abs(x) < 1.0e-12) {
            return 1.0;
        }

        return std::sin(kPi * x) / (kPi * x);
    }

    void initializeOversamplingCoefficients()
    {
        std::array<double, kFilterTaps> taps {};
        const double cutoff = 1.0 / static_cast<double>(kOversampleFactor);
        const double center = static_cast<double>(kFilterTaps - 1) * 0.5;
        double sum = 0.0;

        for (int n = 0; n < kFilterTaps; ++n) {
            const double x = static_cast<double>(n) - center;
            const double window = 0.5 - 0.5 * std::cos((2.0 * kPi * static_cast<double>(n)) /
                                                       static_cast<double>(kFilterTaps - 1));
            taps[static_cast<size_t>(n)] = cutoff * sinc(cutoff * x) * window;
            sum += taps[static_cast<size_t>(n)];
        }

        if (sum != 0.0) {
            for (double& tap : taps) {
                tap /= sum;
            }
        }

        for (int phase = 0; phase < kOversampleFactor; ++phase) {
            for (int k = 0; k < kTapsPerPhase; ++k) {
                m_phaseCoefficients[static_cast<size_t>(phase)][static_cast<size_t>(k)] =
                    taps[static_cast<size_t>(phase + k * kOversampleFactor)] * static_cast<double>(kOversampleFactor);
            }
        }
    }

    void pushHistory(int channel, double sample)
    {
        const size_t c = static_cast<size_t>(channel);
        m_history[c][static_cast<size_t>(m_historyIndex[c])] = sample;
        m_historyIndex[c] = (m_historyIndex[c] + 1) % kTapsPerPhase;
        if (m_historyIndex[c] == 0) {
            m_historyFilled[c] = true;
        }
    }

    double processOversampledPhase(int channel, int phase) const
    {
        const size_t c = static_cast<size_t>(channel);
        double y = 0.0;
        int historyIndex = m_historyIndex[c];

        for (int k = 0; k < kTapsPerPhase; ++k) {
            historyIndex = (historyIndex - 1 + kTapsPerPhase) % kTapsPerPhase;
            y += m_phaseCoefficients[static_cast<size_t>(phase)][static_cast<size_t>(k)] *
                 m_history[c][static_cast<size_t>(historyIndex)];
        }

        return y;
    }

    double m_samplePeakDb;
    double m_truePeakDb;
    std::array<std::array<double, kTapsPerPhase>, kMaxChannels> m_history;
    std::array<int, kMaxChannels> m_historyIndex;
    std::array<bool, kMaxChannels> m_historyFilled;
    std::array<std::array<double, kTapsPerPhase>, kOversampleFactor> m_phaseCoefficients;
};

} // namespace MeterTalk
} // namespace VST3
