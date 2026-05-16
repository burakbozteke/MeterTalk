#include "EbuR128Lufs.h"

#include <algorithm>

namespace VST3 {
namespace MeterTalk {

namespace {
constexpr double kPi = 3.14159265358979323846264338327950288;
}

EbuR128Lufs::EbuR128Lufs()
    : m_windowIndex(0),
      m_windowSize(0),
      m_numChannels(0),
      m_sampleRate(48000.0),
      m_runningEnergy(0.0),
      m_currentLufs(kSilenceLufs)
{
}

EbuR128Lufs::~EbuR128Lufs() = default;

void EbuR128Lufs::Biquad::setCoefficients(double b0, double b1, double b2, double a1, double a2)
{
    m_b0 = b0;
    m_b1 = b1;
    m_b2 = b2;
    m_a1 = a1;
    m_a2 = a2;
    reset();
}

void EbuR128Lufs::Biquad::reset()
{
    m_x1 = 0.0;
    m_x2 = 0.0;
    m_y1 = 0.0;
    m_y2 = 0.0;
}

double EbuR128Lufs::Biquad::process(double x)
{
    double y = m_b0 * x + m_b1 * m_x1 + m_b2 * m_x2 - m_a1 * m_y1 - m_a2 * m_y2;
    m_x2 = m_x1;
    m_x1 = x;
    m_y2 = m_y1;
    m_y1 = y;
    return y;
}

void EbuR128Lufs::initialize(int numChannels, double sampleRate)
{
    m_numChannels = std::max(1, std::min(numChannels, kMaxChannels));
    m_sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    m_windowSize = std::max(1, static_cast<int>(std::llround(m_sampleRate * kShortTermWindowSeconds)));
    m_energyWindow.assign(static_cast<size_t>(m_windowSize), 0.0);
    updateFilters(m_sampleRate);
    reset();
}

void EbuR128Lufs::reset()
{
    for (int c = 0; c < kMaxChannels; ++c) {
        m_preFilters[c].reset();
        m_hpfFilters[c].reset();
    }

    std::fill(m_energyWindow.begin(), m_energyWindow.end(), 0.0);
    m_windowIndex = 0;
    m_runningEnergy = 0.0;
    m_currentLufs = kSilenceLufs;
}

void EbuR128Lufs::updateFilters(double fs)
{
    // ITU-R BS.1770 K-weighting: a +4 dB high-frequency shelf followed by
    // the RLB high-pass filter. Coefficients are generated for the active
    // sample rate instead of using 48 kHz constants.
    if (std::abs(fs - 48000.0) < 1.0e-6) {
        // Published BS.1770 48 kHz reference coefficients. Keeping this path
        // exact gives predictable agreement with the EBU Loudness Test Set.
        for (int c = 0; c < kMaxChannels; ++c) {
            m_preFilters[c].setCoefficients(1.53512485958697,
                                            -2.69169618940638,
                                            1.19839281085285,
                                            -1.69065929318241,
                                            0.73248077421585);
            m_hpfFilters[c].setCoefficients(1.0,
                                            -2.0,
                                            1.0,
                                            -1.99004745483398,
                                            0.99007225036621);
        }
        return;
    }

    const double shelfF0 = 1681.974450955533;
    const double shelfQ = 0.7071752369554196;
    const double shelfGainDb = 3.999843853973347;
    const double shelfK = std::tan(kPi * shelfF0 / fs);
    const double shelfVh = std::pow(10.0, shelfGainDb / 20.0);
    const double shelfVb = std::sqrt(shelfVh);
    const double shelfA0 = 1.0 + shelfK / shelfQ + shelfK * shelfK;

    const double preB0 = (shelfVh + shelfVb * shelfK / shelfQ + shelfK * shelfK) / shelfA0;
    const double preB1 = 2.0 * (shelfK * shelfK - shelfVh) / shelfA0;
    const double preB2 = (shelfVh - shelfVb * shelfK / shelfQ + shelfK * shelfK) / shelfA0;
    const double preA1 = 2.0 * (shelfK * shelfK - 1.0) / shelfA0;
    const double preA2 = (1.0 - shelfK / shelfQ + shelfK * shelfK) / shelfA0;

    const double hpF0 = 38.13547087602444;
    const double hpQ = 0.5003270373238773;
    const double hpK = std::tan(kPi * hpF0 / fs);
    const double hpA0 = 1.0 + hpK / hpQ + hpK * hpK;

    const double hpB0 = 1.0 / hpA0;
    const double hpB1 = -2.0 / hpA0;
    const double hpB2 = 1.0 / hpA0;
    const double hpA1 = 2.0 * (hpK * hpK - 1.0) / hpA0;
    const double hpA2 = (1.0 - hpK / hpQ + hpK * hpK) / hpA0;

    for (int c = 0; c < kMaxChannels; ++c) {
        m_preFilters[c].setCoefficients(preB0, preB1, preB2, preA1, preA2);
        m_hpfFilters[c].setCoefficients(hpB0, hpB1, hpB2, hpA1, hpA2);
    }
}

double EbuR128Lufs::channelWeight(int channel) const
{
    // MeterTalk currently exposes mono/stereo buses. BS.1770 weights L/R/C
    // channels as 1.0; surround channels would use higher gains.
    (void)channel;
    return 1.0;
}

void EbuR128Lufs::processBlock(float** inputs, int numChannels, int numSamples)
{
    if (!inputs || numSamples <= 0 || m_windowSize <= 0 || m_energyWindow.empty()) {
        return;
    }

    const int channelsToProcess = std::max(1, std::min({numChannels, m_numChannels, kMaxChannels}));

    for (int i = 0; i < numSamples; ++i) {
        double frameEnergy = 0.0;

        for (int c = 0; c < channelsToProcess; ++c) {
            if (!inputs[c]) {
                continue;
            }

            double sample = static_cast<double>(inputs[c][i]);
            sample = m_preFilters[c].process(sample);
            sample = m_hpfFilters[c].process(sample);
            frameEnergy += channelWeight(c) * sample * sample;
        }

        m_runningEnergy -= m_energyWindow[static_cast<size_t>(m_windowIndex)];
        m_energyWindow[static_cast<size_t>(m_windowIndex)] = frameEnergy;
        m_runningEnergy += frameEnergy;

        ++m_windowIndex;
        if (m_windowIndex >= m_windowSize) {
            m_windowIndex = 0;
        }
    }

    const double meanSquare = m_runningEnergy / static_cast<double>(m_windowSize);
    if (meanSquare > 0.0) {
        m_currentLufs = -0.691 + 10.0 * std::log10(meanSquare);
    } else {
        m_currentLufs = kSilenceLufs;
    }
}

double EbuR128Lufs::getShortTermLufs() const
{
    return m_currentLufs;
}

} // namespace MeterTalk
} // namespace VST3
