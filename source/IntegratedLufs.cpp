#include "IntegratedLufs.h"

#include <algorithm>
#include <cmath>

namespace VST3 {
namespace MeterTalk {

namespace {
constexpr double kPi = 3.14159265358979323846264338327950288;

double energyToLufs(double energy)
{
    return energy > 0.0 ? -0.691 + 10.0 * std::log10(energy) : -100.0;
}
}

IntegratedLufs::IntegratedLufs()
    : m_numChannels(0),
      m_sampleRate(48000.0),
      m_windowSize(0),
      m_hopSize(0),
      m_windowIndex(0),
      m_windowFill(0),
      m_hopCounter(0),
      m_windowSum(0.0),
      m_measuring(false),
      m_hasResult(false),
      m_integratedLufs(kSilenceLufs)
{
}

void IntegratedLufs::Biquad::setCoefficients(double b0, double b1, double b2, double a1, double a2)
{
    m_b0 = b0;
    m_b1 = b1;
    m_b2 = b2;
    m_a1 = a1;
    m_a2 = a2;
    reset();
}

void IntegratedLufs::Biquad::reset()
{
    m_x1 = 0.0;
    m_x2 = 0.0;
    m_y1 = 0.0;
    m_y2 = 0.0;
}

double IntegratedLufs::Biquad::process(double x)
{
    double y = m_b0 * x + m_b1 * m_x1 + m_b2 * m_x2 - m_a1 * m_y1 - m_a2 * m_y2;
    m_x2 = m_x1;
    m_x1 = x;
    m_y2 = m_y1;
    m_y1 = y;
    return y;
}

void IntegratedLufs::initialize(int numChannels, double sampleRate)
{
    m_numChannels = std::max(1, std::min(numChannels, kMaxChannels));
    m_sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    m_windowSize = std::max(1, static_cast<int>(std::llround(m_sampleRate * 0.400)));
    m_hopSize = std::max(1, static_cast<int>(std::llround(m_sampleRate * 0.100)));
    m_windowEnergy.assign(static_cast<size_t>(m_windowSize), 0.0);
    m_blockMeanEnergies.reserve(432000); // 12 hours at 100 ms hops.
    updateFilters(m_sampleRate);
    reset();
}

void IntegratedLufs::reset()
{
    for (int c = 0; c < kMaxChannels; ++c) {
        m_preFilters[c].reset();
        m_hpfFilters[c].reset();
    }

    std::fill(m_windowEnergy.begin(), m_windowEnergy.end(), 0.0);
    m_blockMeanEnergies.clear();
    m_windowIndex = 0;
    m_windowFill = 0;
    m_hopCounter = 0;
    m_windowSum = 0.0;
    m_hasResult = false;
    m_integratedLufs = kSilenceLufs;
}

void IntegratedLufs::setMeasuring(bool measuring)
{
    if (m_measuring == measuring) {
        return;
    }

    m_measuring = measuring;
    if (!m_measuring) {
        computeIntegrated();
    }
}

bool IntegratedLufs::isMeasuring() const
{
    return m_measuring;
}

bool IntegratedLufs::hasResult() const
{
    return m_hasResult;
}

double IntegratedLufs::getIntegratedLufs() const
{
    return m_integratedLufs;
}

void IntegratedLufs::updateFilters(double fs)
{
    if (std::abs(fs - 48000.0) < 1.0e-6) {
        for (int c = 0; c < kMaxChannels; ++c) {
            m_preFilters[c].setCoefficients(1.53512485958697, -2.69169618940638, 1.19839281085285,
                                            -1.69065929318241, 0.73248077421585);
            m_hpfFilters[c].setCoefficients(1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621);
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

void IntegratedLufs::pushFrameEnergy(double energy)
{
    m_windowSum -= m_windowEnergy[static_cast<size_t>(m_windowIndex)];
    m_windowEnergy[static_cast<size_t>(m_windowIndex)] = energy;
    m_windowSum += energy;

    m_windowIndex = (m_windowIndex + 1) % m_windowSize;
    m_windowFill = std::min(m_windowFill + 1, m_windowSize);

    if (m_windowFill == m_windowSize) {
        ++m_hopCounter;
        if (m_hopCounter >= m_hopSize) {
            m_hopCounter = 0;
            finalizeBlock();
        }
    }
}

void IntegratedLufs::finalizeBlock()
{
    if (m_blockMeanEnergies.size() < m_blockMeanEnergies.capacity()) {
        m_blockMeanEnergies.push_back(m_windowSum / static_cast<double>(m_windowSize));
    }
}

void IntegratedLufs::computeIntegrated()
{
    if (m_blockMeanEnergies.empty()) {
        m_hasResult = false;
        m_integratedLufs = kSilenceLufs;
        return;
    }

    double absoluteSum = 0.0;
    int absoluteCount = 0;
    for (double energy : m_blockMeanEnergies) {
        if (energyToLufs(energy) > -70.0) {
            absoluteSum += energy;
            ++absoluteCount;
        }
    }

    if (absoluteCount == 0) {
        m_hasResult = false;
        m_integratedLufs = kSilenceLufs;
        return;
    }

    const double absoluteMean = absoluteSum / static_cast<double>(absoluteCount);
    const double relativeGate = energyToLufs(absoluteMean) - 10.0;

    double relativeSum = 0.0;
    int relativeCount = 0;
    for (double energy : m_blockMeanEnergies) {
        const double loudness = energyToLufs(energy);
        if (loudness > -70.0 && loudness > relativeGate) {
            relativeSum += energy;
            ++relativeCount;
        }
    }

    if (relativeCount == 0) {
        m_hasResult = false;
        m_integratedLufs = kSilenceLufs;
        return;
    }

    m_integratedLufs = energyToLufs(relativeSum / static_cast<double>(relativeCount));
    m_hasResult = true;
}

void IntegratedLufs::processBlock(float** inputs, int numChannels, int numSamples)
{
    if (!m_measuring || !inputs || numSamples <= 0 || m_windowSize <= 0) {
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
            frameEnergy += sample * sample;
        }
        pushFrameEnergy(frameEnergy);
    }
}

} // namespace MeterTalk
} // namespace VST3
