#pragma once

#include <array>
#include <vector>

namespace VST3 {
namespace MeterTalk {

class IntegratedLufs {
public:
    IntegratedLufs();

    void initialize(int numChannels, double sampleRate);
    void reset();
    void setMeasuring(bool measuring);
    bool isMeasuring() const;
    void processBlock(float** inputs, int numChannels, int numSamples);
    bool hasResult() const;
    double getIntegratedLufs() const;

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
    void pushFrameEnergy(double energy);
    void finalizeBlock();
    void computeIntegrated();

    static constexpr int kMaxChannels = 2;
    static constexpr double kSilenceLufs = -100.0;

    std::array<Biquad, kMaxChannels> m_preFilters;
    std::array<Biquad, kMaxChannels> m_hpfFilters;
    std::vector<double> m_windowEnergy;
    std::vector<double> m_blockMeanEnergies;

    int m_numChannels;
    double m_sampleRate;
    int m_windowSize;
    int m_hopSize;
    int m_windowIndex;
    int m_windowFill;
    int m_hopCounter;
    double m_windowSum;
    bool m_measuring;
    bool m_hasResult;
    double m_integratedLufs;
};

} // namespace MeterTalk
} // namespace VST3
