#pragma once

#include "public.sdk/source/vst/vstaudioeffect.h"
#include "SpeechManager.h"
#include "EbuR128Lufs.h"
#include "IntegratedLufs.h"
#include "PeakMeter.h"

#include <atomic>
#include <thread>

namespace VST3 {
namespace MeterTalk {

class MeterTalkProcessor : public Steinberg::Vst::AudioEffect {
public:
    MeterTalkProcessor();
    virtual ~MeterTalkProcessor();

    static Steinberg::FUnknown* createInstance(void* /*context*/) {
        return (Steinberg::Vst::IAudioProcessor*)new MeterTalkProcessor;
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API terminate() override;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement* inputs,
                                                     Steinberg::int32 numIns,
                                                     Steinberg::Vst::SpeakerArrangement* outputs,
                                                     Steinberg::int32 numOuts) override;

    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API setupProcessing(Steinberg::Vst::ProcessSetup& newSetup) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;

private:
    void startBetaCheck();
    void stopBetaCheck();
    void betaCheckLoop();
    bool performBetaCheck();
    void copyAudioToOutput(Steinberg::Vst::ProcessData& data);
    void clearAudioOutput(Steinberg::Vst::ProcessData& data);

    EbuR128Lufs m_lufsProcessor;
    IntegratedLufs m_integratedLufs;
    PeakMeter m_peakMeter;
    SpeechManager m_speechManager;

    // Parameters
    int m_announcementMode;
    int m_readoutContent;
    float m_announcementIntervalMs;
    float m_peakThresholdDb;
    float m_peakFloorDb;
    bool m_speakNowArmed;
    bool m_speakIntegratedArmed;
    bool m_resetIntegratedArmed;

    std::atomic<bool> m_betaCheckRunning;
    std::atomic<bool> m_betaAllowed;
    std::atomic<bool> m_betaCheckCompleted;
    std::thread m_betaCheckThread;
};

} // namespace MeterTalk
} // namespace VST3
