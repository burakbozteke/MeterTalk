#pragma once

#include "CTRLSpeech.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <string>
#include <condition_variable>
#include <chrono>

namespace VST3 {
namespace MeterTalk {

class SpeechManager {
public:
    SpeechManager();
    ~SpeechManager();

    void initialize();
    void terminate();

    // To be called from Audio Thread (lock-free)
    void updateMeters(double peakDb, double lufsDb);
    void updateParameters(int announcementMode, int readoutContent, float intervalMs, float peakThreshDb, float peakFloorDb);
    void requestManualReadout();
    void updateIntegratedResult(bool hasResult, double integratedLufs);
    void requestIntegratedReadout();
    void requestIntegratedResetNotice();
    void updateBetaAvailability(bool available, bool checked);
    void requestBetaRetryNotice();

private:
    bool initializeSpeech();
    void threadLoop();
    bool speakIfChanged(const std::wstring& msg);
    bool speakManual(const std::wstring& msg);
    std::wstring formatDb(double val, bool isLufs);
    std::wstring formatIntegratedDb(double val);
    std::wstring formatReadout(double peakDb, double lufsDb, int readoutContent);

    std::atomic<bool> m_running;

    // Real-time lock-free exchange variables
    std::atomic<double> m_currentPeak;
    std::atomic<double> m_currentLufs;

    std::atomic<int> m_announcementMode;
    std::atomic<int> m_readoutContent;
    std::atomic<float> m_announcementIntervalMs;
    std::atomic<float> m_peakThresholdDb;
    std::atomic<float> m_peakFloorDb;
    std::atomic<unsigned int> m_manualReadoutRequest;
    std::atomic<bool> m_hasIntegratedResult;
    std::atomic<double> m_integratedLufs;
    std::atomic<unsigned int> m_integratedReadoutRequest;
    std::atomic<unsigned int> m_integratedResetNoticeRequest;
    std::atomic<bool> m_betaAvailable;
    std::atomic<bool> m_betaChecked;
    std::atomic<unsigned int> m_betaStatusSerial;
    std::atomic<unsigned int> m_betaRetryNoticeRequest;

    std::thread m_workerThread;

    // State for announcements
    double m_lastAnnouncedPeak;
    double m_lastAnnouncedLufs;
    std::chrono::steady_clock::time_point m_lastLufsTime;
    std::wstring m_lastSpokenMessage;
};

} // namespace MeterTalk
} // namespace VST3
