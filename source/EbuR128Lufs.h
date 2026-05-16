#pragma once

#include <array>
#include <vector>
#include <cmath>

namespace VST3 {
namespace MeterTalk {

class EbuR128Lufs {
public:
    EbuR128Lufs();
    ~EbuR128Lufs();

    void initialize(int numChannels, double sampleRate);
    void processBlock(float** inputs, int numChannels, int numSamples);
    double getShortTermLufs() const;
    void reset();

private:
    class Biquad {
    public:
        void setCoefficients(double b0, double b1, double b2, double a1, double a2);
        void reset();
        double process(double x);

    private:
        double m_b0 = 1.0;
        double m_b1 = 0.0;
        double m_b2 = 0.0;
        double m_a1 = 0.0;
        double m_a2 = 0.0;
        double m_x1 = 0.0;
        double m_x2 = 0.0;
        double m_y1 = 0.0;
        double m_y2 = 0.0;
    };

    void updateFilters(double sampleRate);
    double channelWeight(int channel) const;

    static constexpr int kMaxChannels = 2;
    static constexpr double kShortTermWindowSeconds = 3.0;
    static constexpr double kSilenceLufs = -100.0;

    std::array<Biquad, kMaxChannels> m_preFilters;
    std::array<Biquad, kMaxChannels> m_hpfFilters;
    std::vector<double> m_energyWindow;

    int m_windowIndex;
    int m_windowSize;
    int m_numChannels;
    double m_sampleRate;
    double m_runningEnergy;
    double m_currentLufs;
};

} // namespace MeterTalk
} // namespace VST3
