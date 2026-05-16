#include "SpeechManager.h"
#include "version.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <cmath>
#ifdef _WIN32
#include <objbase.h>
#endif

namespace VST3 {
namespace MeterTalk {

namespace {
std::wstring pluginVersionWide()
{
    const std::string version = stringPluginVersion;
    return std::wstring(version.begin(), version.end());
}
}

SpeechManager::SpeechManager()
    : m_running(false),
      m_currentPeak(-100.0),
      m_currentLufs(-100.0),
      m_announcementMode(0),
      m_readoutContent(2),
      m_announcementIntervalMs(10000.0f),
      m_peakThresholdDb(3.0f),
      m_peakFloorDb(-60.0f),
      m_manualReadoutRequest(0),
      m_hasIntegratedResult(false),
      m_integratedLufs(-100.0),
      m_integratedReadoutRequest(0),
      m_integratedResetNoticeRequest(0),
      m_betaAvailable(false),
      m_betaChecked(false),
      m_betaStatusSerial(0),
      m_betaRetryNoticeRequest(0),
      m_lastAnnouncedPeak(-100.0),
      m_lastAnnouncedLufs(-100.0),
      m_lastLufsTime(std::chrono::steady_clock::now()),
      m_lastSpokenMessage()
{
}

SpeechManager::~SpeechManager()
{
}

void SpeechManager::initialize()
{
    // Don't call CTRLSpeech_Load here to avoid blocking main thread (NVDA conflict)
    m_running = true;
    m_workerThread = std::thread(&SpeechManager::threadLoop, this);
}

void SpeechManager::terminate()
{
    m_running = false;
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void SpeechManager::updateMeters(double peakDb, double lufsDb)
{
    // Called from audio thread - must be wait-free
    m_currentPeak.store(peakDb, std::memory_order_relaxed);
    m_currentLufs.store(lufsDb, std::memory_order_relaxed);
}

void SpeechManager::updateParameters(int announcementMode, int readoutContent, float intervalMs, float peakThreshDb, float peakFloorDb)
{
    // Called from process or controller - must be wait-free
    m_announcementMode.store(announcementMode, std::memory_order_relaxed);
    m_readoutContent.store(readoutContent, std::memory_order_relaxed);
    m_announcementIntervalMs.store(intervalMs, std::memory_order_relaxed);
    m_peakThresholdDb.store(peakThreshDb, std::memory_order_relaxed);
    m_peakFloorDb.store(peakFloorDb, std::memory_order_relaxed);
}

void SpeechManager::requestManualReadout()
{
    m_manualReadoutRequest.fetch_add(1, std::memory_order_relaxed);
}

void SpeechManager::updateIntegratedResult(bool hasResult, double integratedLufs)
{
    m_hasIntegratedResult.store(hasResult, std::memory_order_relaxed);
    m_integratedLufs.store(integratedLufs, std::memory_order_relaxed);
}

void SpeechManager::requestIntegratedReadout()
{
    m_integratedReadoutRequest.fetch_add(1, std::memory_order_relaxed);
}

void SpeechManager::requestIntegratedResetNotice()
{
    m_integratedResetNoticeRequest.fetch_add(1, std::memory_order_relaxed);
}

void SpeechManager::updateBetaAvailability(bool available, bool checked)
{
    m_betaAvailable.store(available, std::memory_order_relaxed);
    m_betaChecked.store(checked, std::memory_order_relaxed);
    m_betaStatusSerial.fetch_add(1, std::memory_order_relaxed);
}

void SpeechManager::requestBetaRetryNotice()
{
    m_betaRetryNoticeRequest.fetch_add(1, std::memory_order_relaxed);
}

bool SpeechManager::initializeSpeech()
{
    // Force CTRLSpeech to use SAPI first. This keeps MeterTalk useful even
    // when a screen-reader driver is not detected by the host process.
    CTRLSpeech_TrySAPI(true);
    CTRLSpeech_PreferSAPI(true);

    if (!CTRLSpeech_IsLoaded()) {
        CTRLSpeech_Load();
    }

    CTRLSpeech_DetectScreenReader();
    return CTRLSpeech_HasSpeech();
}

std::wstring SpeechManager::formatDb(double val, bool isLufs)
{
    std::wstringstream wss;
    if (val <= -99.9) {
        wss << (isLufs ? L"Short term minus infinity" : L"Peak minus infinity");
        return wss.str();
    }

    if (isLufs) wss << L"Short term ";
    else wss << L"Peak ";

    if (val < 0) {
        wss << L"minus ";
        val = -val;
    }

    wss << std::fixed << std::setprecision(1) << val;
    wss << (isLufs ? L" LUFS" : L" dB");
    return wss.str();
}

std::wstring SpeechManager::formatIntegratedDb(double val)
{
    std::wstringstream wss;
    if (val <= -99.9) {
        return L"Integrated minus infinity";
    }

    wss << L"Integrated ";
    if (val < 0) {
        wss << L"minus ";
        val = -val;
    }

    wss << std::fixed << std::setprecision(1) << val << L" LUFS";
    return wss.str();
}

bool SpeechManager::speakIfChanged(const std::wstring& msg)
{
    if (msg.empty() || msg == m_lastSpokenMessage) {
        return false;
    }

    if (CTRLSpeech_Speak(msg.c_str(), true)) {
        m_lastSpokenMessage = msg;
        return true;
    }

    return false;
}

bool SpeechManager::speakManual(const std::wstring& msg)
{
    if (msg.empty()) {
        return false;
    }

    if (CTRLSpeech_Speak(msg.c_str(), true)) {
        m_lastSpokenMessage = msg;
        return true;
    }

    return false;
}

std::wstring SpeechManager::formatReadout(double peakDb, double lufsDb, int readoutContent)
{
    switch (readoutContent) {
        case 0:
            return formatDb(lufsDb, true);
        case 1:
            return formatDb(peakDb, false);
        default:
            return formatDb(peakDb, false) + L", " + formatDb(lufsDb, true);
    }
}

void SpeechManager::threadLoop()
{
#ifdef _WIN32
    HRESULT coResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool comInitialized = SUCCEEDED(coResult);
#endif

    bool speechAvailable = initializeSpeech();
    unsigned int lastManualRequest = m_manualReadoutRequest.load(std::memory_order_relaxed);
    unsigned int lastIntegratedReadoutRequest = m_integratedReadoutRequest.load(std::memory_order_relaxed);
    unsigned int lastIntegratedResetNoticeRequest = m_integratedResetNoticeRequest.load(std::memory_order_relaxed);
    unsigned int lastBetaStatusSerial = m_betaStatusSerial.load(std::memory_order_relaxed);
    unsigned int lastBetaRetryNoticeRequest = m_betaRetryNoticeRequest.load(std::memory_order_relaxed);
    bool lastAnnouncedBetaChecked = false;
    bool lastAnnouncedBetaAvailable = false;

    while (m_running.load()) {
        if (!speechAvailable) {
            speechAvailable = initializeSpeech();
        }

        if (speechAvailable && CTRLSpeech_HasSpeech()) {
            unsigned int betaRetryNoticeRequest = m_betaRetryNoticeRequest.load(std::memory_order_relaxed);
            if (betaRetryNoticeRequest != lastBetaRetryNoticeRequest) {
                speakManual(L"Retrying MeterTalk activation check");
                lastBetaRetryNoticeRequest = betaRetryNoticeRequest;
            }

            unsigned int betaStatusSerial = m_betaStatusSerial.load(std::memory_order_relaxed);
            if (betaStatusSerial != lastBetaStatusSerial) {
                lastBetaStatusSerial = betaStatusSerial;
                const bool betaChecked = m_betaChecked.load(std::memory_order_relaxed);
                const bool betaAvailable = m_betaAvailable.load(std::memory_order_relaxed);
                if (betaChecked && (!lastAnnouncedBetaChecked || betaAvailable != lastAnnouncedBetaAvailable)) {
                    if (betaAvailable) {
                        speakManual(L"MeterTalk " + pluginVersionWide() + L" beta is active!");
                    } else {
                        speakIfChanged(L"This beta version of MeterTalk is no longer available. This version of MeterTalk is not available, please uninstall the product from your computer and contact the developer or check your internet connection.");
                    }
                }
                lastAnnouncedBetaChecked = betaChecked;
                lastAnnouncedBetaAvailable = betaAvailable;
            }

            if (m_betaChecked.load(std::memory_order_relaxed) &&
                !m_betaAvailable.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }

            double curPeak = m_currentPeak.load(std::memory_order_relaxed);
            double curLufs = m_currentLufs.load(std::memory_order_relaxed);
            
            int mode = m_announcementMode.load(std::memory_order_relaxed);
            int content = m_readoutContent.load(std::memory_order_relaxed);
            float pThresh = m_peakThresholdDb.load(std::memory_order_relaxed);
            float pFloor = m_peakFloorDb.load(std::memory_order_relaxed);
            float intervalMs = m_announcementIntervalMs.load(std::memory_order_relaxed);
            unsigned int manualRequest = m_manualReadoutRequest.load(std::memory_order_relaxed);
            unsigned int integratedReadoutRequest = m_integratedReadoutRequest.load(std::memory_order_relaxed);
            unsigned int integratedResetNoticeRequest = m_integratedResetNoticeRequest.load(std::memory_order_relaxed);

            // Apply Peak Floor
            if (curPeak < (double)pFloor) {
                curPeak = -100.0;
            }

            if (manualRequest != lastManualRequest) {
                std::wstring msg = formatReadout(curPeak, curLufs, content);
                speakManual(msg);
                lastManualRequest = manualRequest;
            }

            if (integratedReadoutRequest != lastIntegratedReadoutRequest) {
                if (m_hasIntegratedResult.load(std::memory_order_relaxed)) {
                    std::wstring msg = formatIntegratedDb(m_integratedLufs.load(std::memory_order_relaxed));
                    speakManual(msg);
                } else {
                    speakManual(L"Integrated LUFS has not been calculated yet");
                }
                lastIntegratedReadoutRequest = integratedReadoutRequest;
            }

            if (integratedResetNoticeRequest != lastIntegratedResetNoticeRequest) {
                speakManual(L"Integrated LUFS reset");
                lastIntegratedResetNoticeRequest = integratedResetNoticeRequest;
            }

            if (mode == 1) {
                auto now = std::chrono::steady_clock::now();
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastLufsTime).count();
                if (elapsed >= (long long)intervalMs) {
                    std::wstring msg = formatReadout(curPeak, curLufs, content);
                    if (speakIfChanged(msg)) {
                        m_lastAnnouncedPeak = curPeak;
                        m_lastAnnouncedLufs = curLufs;
                    }
                    m_lastLufsTime = now;
                }
            } else if (mode == 2) {
                bool peakChanged = (content != 0) && std::abs(curPeak - m_lastAnnouncedPeak) >= pThresh;
                bool lufsChanged = (content != 1) && std::abs(curLufs - m_lastAnnouncedLufs) >= 1.0;
                if (peakChanged || lufsChanged) {
                    std::wstring msg = formatReadout(curPeak, curLufs, content);
                    if (speakIfChanged(msg)) {
                        m_lastAnnouncedPeak = curPeak;
                        m_lastAnnouncedLufs = curLufs;
                    }
                }
            }
        }
        
        // Sleep to avoid high CPU usage (rate-limit logic checking)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    CTRLSpeech_Unload();

#ifdef _WIN32
    if (comInitialized) {
        CoUninitialize();
    }
#endif
}

} // namespace MeterTalk
} // namespace VST3
