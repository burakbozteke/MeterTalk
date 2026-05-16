#include "MeterTalkProcessor.h"
#include "cids.h"
#include "version.h"

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <chrono>
#include <sstream>
#include <string>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace VST3 {
namespace MeterTalk {

namespace {
constexpr Steinberg::int32 kStateVersion = 1;
constexpr const char* kBetaVersion = stringPluginVersion;
constexpr const char* kBetaToken = "MeterTalkBeta";
constexpr const wchar_t* kBetaServerHost = L"burakbozteke.com.tr";
constexpr INTERNET_PORT kBetaServerPort = 3169;
constexpr const char* kBetaServerPath = "/check.php";

bool writeValue(Steinberg::IBStream* stream, const void* value, Steinberg::int32 size)
{
    Steinberg::int32 written = 0;
    return stream && stream->write(const_cast<void*>(value), size, &written) == Steinberg::kResultOk && written == size;
}

bool readValue(Steinberg::IBStream* stream, void* value, Steinberg::int32 size)
{
    Steinberg::int32 read = 0;
    return stream && stream->read(value, size, &read) == Steinberg::kResultOk && read == size;
}

std::string sanitizeQueryValue(std::string value)
{
    for (char& ch : value) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' ||
                        ch == '_' || ch == '@';
        if (!ok) {
            ch = '_';
        }
    }
    return value;
}

std::string getEnvValue(const char* name)
{
    char buffer[256] = {};
    DWORD size = GetEnvironmentVariableA(name, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (size == 0 || size >= sizeof(buffer)) {
        return {};
    }
    return buffer;
}

std::string getWindowsUserName()
{
    char buffer[256] = {};
    DWORD size = static_cast<DWORD>(sizeof(buffer));
    if (GetUserNameA(buffer, &size) && size > 0) {
        return std::string(buffer);
    }
    return getEnvValue("USERNAME");
}

std::string getWindowsComputerName()
{
    char buffer[256] = {};
    DWORD size = static_cast<DWORD>(sizeof(buffer));
    if (GetComputerNameA(buffer, &size) && size > 0) {
        return std::string(buffer);
    }
    return getEnvValue("COMPUTERNAME");
}

std::wstring toWide(const std::string& text)
{
    return std::wstring(text.begin(), text.end());
}

#ifdef _WIN32
bool readBetaResponseBodyWinHttp(HINTERNET request, bool& allowed)
{
    char buffer[8] = {};
    DWORD bytesRead = 0;
    if (WinHttpReadData(request, buffer, sizeof(buffer) - 1, &bytesRead) && bytesRead > 0) {
        allowed = (buffer[0] == '1');
        return true;
    }

    return false;
}

#endif
}

MeterTalkProcessor::MeterTalkProcessor()
    : m_announcementMode(0),
      m_readoutContent(2),
      m_announcementIntervalMs(10000.0f),
      m_peakThresholdDb(3.0f),
      m_peakFloorDb(-60.0f),
      m_speakNowArmed(true),
      m_speakIntegratedArmed(true),
      m_resetIntegratedArmed(true),
      m_betaCheckRunning(false),
      m_betaAllowed(false),
      m_betaCheckCompleted(false)
{
    setControllerClass (kMeterTalkControllerUID);
}

MeterTalkProcessor::~MeterTalkProcessor()
{}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::initialize(Steinberg::FUnknown* context)
{
    Steinberg::tresult result = AudioEffect::initialize(context);
    if (result != Steinberg::kResultOk)
        return result;

    addAudioInput(STR16("Stereo In"), Steinberg::Vst::SpeakerArr::kStereo);
    addAudioOutput(STR16("Stereo Out"), Steinberg::Vst::SpeakerArr::kStereo);

    m_speechManager.initialize();
    startBetaCheck();

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::terminate()
{
    stopBetaCheck();
    m_speechManager.terminate();
    return AudioEffect::terminate();
}

void MeterTalkProcessor::startBetaCheck()
{
    m_betaCheckRunning.store(true, std::memory_order_relaxed);
    m_betaAllowed.store(false, std::memory_order_relaxed);
    m_betaCheckCompleted.store(false, std::memory_order_relaxed);
    m_speechManager.updateBetaAvailability(false, false);
    m_betaCheckThread = std::thread(&MeterTalkProcessor::betaCheckLoop, this);
}

void MeterTalkProcessor::stopBetaCheck()
{
    m_betaCheckRunning.store(false, std::memory_order_relaxed);
    if (m_betaCheckThread.joinable()) {
        m_betaCheckThread.join();
    }
}

void MeterTalkProcessor::betaCheckLoop()
{
    bool firstCheck = true;
    while (m_betaCheckRunning.load(std::memory_order_relaxed)) {
        if (!firstCheck && !m_betaAllowed.load(std::memory_order_relaxed)) {
            m_speechManager.requestBetaRetryNotice();
        }

        const bool allowed = performBetaCheck();
        m_betaAllowed.store(allowed, std::memory_order_relaxed);
        m_betaCheckCompleted.store(true, std::memory_order_relaxed);
        m_speechManager.updateBetaAvailability(allowed, true);
        firstCheck = false;

        const int waitTicks = allowed ? 600 : 300;
        for (int i = 0; i < waitTicks && m_betaCheckRunning.load(std::memory_order_relaxed); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

bool MeterTalkProcessor::performBetaCheck()
{
#ifdef _WIN32
    const std::string userName = sanitizeQueryValue(getWindowsUserName());
    const std::string computerName = sanitizeQueryValue(getWindowsComputerName());
    const std::string userProfile = sanitizeQueryValue(getEnvValue("USERPROFILE"));
    const std::string domain = sanitizeQueryValue(getEnvValue("USERDOMAIN"));
    const std::string machine = sanitizeQueryValue(computerName + "_" + userName);

    std::ostringstream path;
    path << kBetaServerPath << "?version=" << kBetaVersion
         << "&token=" << kBetaToken
         << "&machine=" << machine
         << "&user=" << userName
         << "&computer=" << computerName
         << "&domain=" << domain
         << "&profile=" << userProfile
         << "&build=beta";

    HINTERNET session = WinHttpOpen(L"MeterTalk/0.5.0",
                                    WINHTTP_ACCESS_TYPE_NO_PROXY,
                                    WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS,
                                    0);
    if (!session) {
        return false;
    }

    WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000);

    HINTERNET connect = WinHttpConnect(session, kBetaServerHost, kBetaServerPort, 0);
    if (!connect) {
        WinHttpCloseHandle(session);
        return false;
    }

    const std::wstring widePath = toWide(path.str());
    HINTERNET request = WinHttpOpenRequest(connect,
                                           L"GET",
                                           widePath.c_str(),
                                           nullptr,
                                           WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           WINHTTP_FLAG_SECURE);
    if (!request) {
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(request, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    bool allowed = false;
    if (WinHttpSendRequest(request,
                           WINHTTP_NO_ADDITIONAL_HEADERS,
                           0,
                           WINHTTP_NO_REQUEST_DATA,
                           0,
                           0,
                           0)) {
        if (WinHttpReceiveResponse(request, nullptr)) {
            readBetaResponseBodyWinHttp(request, allowed);
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return allowed;
#else
    return false;
#endif
}

void MeterTalkProcessor::copyAudioToOutput(Steinberg::Vst::ProcessData& data)
{
    if (data.numInputs == 0 || data.numOutputs == 0) {
        return;
    }

    Steinberg::Vst::AudioBusBuffers& inBus = data.inputs[0];
    Steinberg::Vst::AudioBusBuffers& outBus = data.outputs[0];
    const Steinberg::int32 channels = std::min(inBus.numChannels, outBus.numChannels);
    for (Steinberg::int32 c = 0; c < channels; c++) {
        if (inBus.channelBuffers32[c] != outBus.channelBuffers32[c]) {
            std::copy(inBus.channelBuffers32[c], inBus.channelBuffers32[c] + data.numSamples, outBus.channelBuffers32[c]);
        }
    }
}

void MeterTalkProcessor::clearAudioOutput(Steinberg::Vst::ProcessData& data)
{
    for (Steinberg::int32 bus = 0; bus < data.numOutputs; ++bus) {
        Steinberg::Vst::AudioBusBuffers& outBus = data.outputs[bus];
        for (Steinberg::int32 c = 0; c < outBus.numChannels; ++c) {
            if (outBus.channelBuffers32[c]) {
                std::fill(outBus.channelBuffers32[c], outBus.channelBuffers32[c] + data.numSamples, 0.0f);
            }
        }
        outBus.silenceFlags = (outBus.numChannels >= 32) ? 0xFFFFFFFFu : ((1u << outBus.numChannels) - 1u);
    }
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::setBusArrangements(Steinberg::Vst::SpeakerArrangement* inputs,
                                                                     Steinberg::int32 numIns,
                                                                     Steinberg::Vst::SpeakerArrangement* outputs,
                                                                     Steinberg::int32 numOuts)
{
    if (numIns > 1 || numOuts > 1)
        return Steinberg::kResultFalse;

    if (numIns == 1 && inputs[0] != Steinberg::Vst::SpeakerArr::kStereo && inputs[0] != Steinberg::Vst::SpeakerArr::kMono)
        return Steinberg::kResultFalse;

    return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::setActive(Steinberg::TBool state)
{
    if (state == Steinberg::kResultTrue) {
        m_lufsProcessor.reset();
        m_integratedLufs.reset();
        m_peakMeter.reset();
        
        m_speechManager.updateParameters(m_announcementMode, m_readoutContent, m_announcementIntervalMs, m_peakThresholdDb, m_peakFloorDb);
    }
    return AudioEffect::setActive(state);
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::setupProcessing(Steinberg::Vst::ProcessSetup& newSetup)
{
    m_lufsProcessor.initialize(2, newSetup.sampleRate); 
    m_integratedLufs.initialize(2, newSetup.sampleRate);

    return AudioEffect::setupProcessing(newSetup);
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::process(Steinberg::Vst::ProcessData& data)
{
    // Interpret parameters
    bool resetSpeakNow = false;
    bool resetSpeakIntegrated = false;
    bool resetIntegratedReset = false;
    if (data.inputParameterChanges) {
        Steinberg::int32 numParamsChanged = data.inputParameterChanges->getParameterCount();
        for (Steinberg::int32 index = 0; index < numParamsChanged; index++) {
            Steinberg::Vst::IParamValueQueue* paramQueue = data.inputParameterChanges->getParameterData(index);
            if (paramQueue) {
                Steinberg::Vst::ParamValue value;
                Steinberg::int32 sampleOffset;
                int numPoints = paramQueue->getPointCount();
                if (paramQueue->getPoint(numPoints - 1, sampleOffset, value) == Steinberg::kResultTrue) {
                    
                    switch (paramQueue->getParameterId()) {
                        case kAnnouncementModeId:
                            m_announcementMode = static_cast<int>(value * 2.0 + 0.5);
                            if (m_announcementMode < 0) m_announcementMode = 0;
                            if (m_announcementMode > 2) m_announcementMode = 2;
                            break;
                        case kAnnouncementIntervalId:
                            m_announcementIntervalMs = (1.0f + static_cast<float>(value) * (300.0f - 1.0f)) * 1000.0f;
                            break;
                        case kReadoutContentId:
                            m_readoutContent = static_cast<int>(value * 2.0 + 0.5);
                            if (m_readoutContent < 0) m_readoutContent = 0;
                            if (m_readoutContent > 2) m_readoutContent = 2;
                            break;
                        case kSpeakNowId:
                            if (value > 0.5 && m_speakNowArmed) {
                                m_speechManager.requestManualReadout();
                                m_speakNowArmed = false;
                                resetSpeakNow = true;
                            } else if (value <= 0.5) {
                                m_speakNowArmed = true;
                            }
                            break;
                        case kPeakThresholdId:
                            m_peakThresholdDb = 0.1f + static_cast<float>(value) * (12.0f - 0.1f);
                            break;
                        case kPeakFloorId:
                            m_peakFloorDb = -100.0f + static_cast<float>(value) * (0.0f - (-100.0f));
                            break;
                        case kIntegratedMeasureId:
                            m_integratedLufs.setMeasuring(value > 0.5);
                            if (value <= 0.5 && m_integratedLufs.hasResult()) {
                                m_speechManager.updateIntegratedResult(true, m_integratedLufs.getIntegratedLufs());
                            }
                            break;
                        case kSpeakIntegratedId:
                            if (value > 0.5 && m_speakIntegratedArmed) {
                                m_speechManager.requestIntegratedReadout();
                                m_speakIntegratedArmed = false;
                                resetSpeakIntegrated = true;
                            } else if (value <= 0.5) {
                                m_speakIntegratedArmed = true;
                            }
                            break;
                        case kResetIntegratedId:
                            if (value > 0.5 && m_resetIntegratedArmed) {
                                m_integratedLufs.reset();
                                m_speechManager.updateIntegratedResult(false, -100.0);
                                m_speechManager.requestIntegratedResetNotice();
                                m_resetIntegratedArmed = false;
                                resetIntegratedReset = true;
                            } else if (value <= 0.5) {
                                m_resetIntegratedArmed = true;
                            }
                            break;
                    }
                }
            }
        }
        
        m_speechManager.updateParameters(m_announcementMode, m_readoutContent, m_announcementIntervalMs, m_peakThresholdDb, m_peakFloorDb);
    }

    if (resetSpeakNow && data.outputParameterChanges) {
        Steinberg::int32 queueIndex = 0;
        Steinberg::Vst::IParamValueQueue* queue = data.outputParameterChanges->addParameterData(kSpeakNowId, queueIndex);
        if (queue) {
            Steinberg::int32 pointIndex = 0;
            queue->addPoint(0, 0.0, pointIndex);
        }
    }
    if ((resetSpeakIntegrated || resetIntegratedReset) && data.outputParameterChanges) {
        Steinberg::int32 queueIndex = 0;
        Steinberg::Vst::IParamValueQueue* queue = data.outputParameterChanges->addParameterData(resetSpeakIntegrated ? kSpeakIntegratedId : kResetIntegratedId, queueIndex);
        if (queue) {
            Steinberg::int32 pointIndex = 0;
            queue->addPoint(0, 0.0, pointIndex);
        }
    }

    if (data.numInputs == 0 || data.numOutputs == 0)
        return Steinberg::kResultOk;

    if (m_betaCheckCompleted.load(std::memory_order_relaxed) &&
        !m_betaAllowed.load(std::memory_order_relaxed)) {
        clearAudioOutput(data);
        return Steinberg::kResultOk;
    }

    Steinberg::Vst::AudioBusBuffers& inBus = data.inputs[0];
    Steinberg::Vst::AudioBusBuffers& outBus = data.outputs[0];

    // Process Meters
    int numChannels = std::min((Steinberg::int32)inBus.numChannels, (Steinberg::int32)2);
    
    // Run EBU short term and Peak processing
    m_peakMeter.processBlock(inBus.channelBuffers32, inBus.numChannels, data.numSamples);
    m_lufsProcessor.processBlock(inBus.channelBuffers32, numChannels, data.numSamples);
    m_integratedLufs.processBlock(inBus.channelBuffers32, numChannels, data.numSamples);
    
    // Update the thread with latest info without blocking
    m_speechManager.updateMeters(m_peakMeter.getPeakDb(), m_lufsProcessor.getShortTermLufs());

    // Passthrough audio
    for (Steinberg::int32 c = 0; c < inBus.numChannels; c++) {
        if (inBus.channelBuffers32[c] != outBus.channelBuffers32[c]) {
            std::copy(inBus.channelBuffers32[c], inBus.channelBuffers32[c] + data.numSamples, outBus.channelBuffers32[c]);
        }
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::setState(Steinberg::IBStream* state)
{
    if (!state) {
        return Steinberg::kResultFalse;
    }

    Steinberg::int32 version = 0;
    Steinberg::int32 announcementMode = 0;
    Steinberg::int32 readoutContent = 2;
    float intervalMs = 10000.0f;
    float peakThresholdDb = 3.0f;
    float peakFloorDb = -60.0f;

    if (!readValue(state, &version, sizeof(version)) ||
        !readValue(state, &announcementMode, sizeof(announcementMode)) ||
        !readValue(state, &readoutContent, sizeof(readoutContent)) ||
        !readValue(state, &intervalMs, sizeof(intervalMs)) ||
        !readValue(state, &peakThresholdDb, sizeof(peakThresholdDb)) ||
        !readValue(state, &peakFloorDb, sizeof(peakFloorDb))) {
        return Steinberg::kResultFalse;
    }

    if (version > kStateVersion) {
        return Steinberg::kResultFalse;
    }

    m_announcementMode = std::max(0, std::min(2, static_cast<int>(announcementMode)));
    m_readoutContent = std::max(0, std::min(2, static_cast<int>(readoutContent)));
    m_announcementIntervalMs = std::max(1000.0f, std::min(300000.0f, intervalMs));
    m_peakThresholdDb = std::max(0.1f, std::min(12.0f, peakThresholdDb));
    m_peakFloorDb = std::max(-100.0f, std::min(0.0f, peakFloorDb));
    m_speakNowArmed = true;

    m_speechManager.updateParameters(m_announcementMode, m_readoutContent, m_announcementIntervalMs, m_peakThresholdDb, m_peakFloorDb);
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API MeterTalkProcessor::getState(Steinberg::IBStream* state)
{
    if (!state) {
        return Steinberg::kResultFalse;
    }

    Steinberg::int32 version = kStateVersion;
    Steinberg::int32 announcementMode = static_cast<Steinberg::int32>(m_announcementMode);
    Steinberg::int32 readoutContent = static_cast<Steinberg::int32>(m_readoutContent);

    if (!writeValue(state, &version, sizeof(version)) ||
        !writeValue(state, &announcementMode, sizeof(announcementMode)) ||
        !writeValue(state, &readoutContent, sizeof(readoutContent)) ||
        !writeValue(state, &m_announcementIntervalMs, sizeof(m_announcementIntervalMs)) ||
        !writeValue(state, &m_peakThresholdDb, sizeof(m_peakThresholdDb)) ||
        !writeValue(state, &m_peakFloorDb, sizeof(m_peakFloorDb))) {
        return Steinberg::kResultFalse;
    }

    return Steinberg::kResultOk;
}

} // namespace MeterTalk
} // namespace VST3
