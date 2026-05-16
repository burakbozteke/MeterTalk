#include "MeterTalkController.h"
#include "cids.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"

#include <cstdio>
#include <algorithm>

using namespace Steinberg;

namespace VST3 {
namespace MeterTalk {

namespace {
constexpr int32 kStateVersion = 1;

bool readValue(IBStream* stream, void* value, int32 size)
{
    int32 read = 0;
    return stream && stream->read(value, size, &read) == kResultOk && read == size;
}
}

tresult PLUGIN_API MeterTalkController::initialize (FUnknown* context)
{
    tresult result = EditController::initialize (context);
    if (result != kResultOk)
    {
        return result;
    }

    // Announcement Mode: Off, Periodic, On Significant Change
    parameters.addParameter (STR16 ("Announcement Mode"), STR16 (""), 2, 0.0,
                             Vst::ParameterInfo::kCanAutomate, kAnnouncementModeId);

    // Announcement Interval
    // Range [1s, 300s]. Stored as normalized [0, 1].
    parameters.addParameter (STR16 ("Announcement Interval"), STR16 ("s"), 0, 0.0301, // (10-1)/(300-1)
                             Vst::ParameterInfo::kCanAutomate, kAnnouncementIntervalId);

    // Readout Content: LUFS only, Peak only, Peak and LUFS
    parameters.addParameter (STR16 ("Readout Content"), STR16 (""), 2, 1.0,
                             Vst::ParameterInfo::kCanAutomate, kReadoutContentId);

    // Speak Now: automation/MIDI friendly manual readout trigger.
    parameters.addParameter (STR16 ("Speak Now"), STR16 (""), 1, 0,
                             Vst::ParameterInfo::kCanAutomate, kSpeakNowId);

    // Peak Threshold
    // Range [0.1dB, 12dB]. Stored as normalized [0, 1].
    parameters.addParameter (STR16 ("Peak Change Threshold"), STR16 ("dB"), 0, 0.2437, // (3.0-0.1)/(12.0-0.1)
                             Vst::ParameterInfo::kCanAutomate, kPeakThresholdId);

    // Peak Floor
    // Range [-100dB, 0dB]. Stored as normalized [0, 1].
    parameters.addParameter (STR16 ("Peak Silence Below"), STR16 ("dB"), 0, 0.4, // Default -60dB
                             Vst::ParameterInfo::kCanAutomate, kPeakFloorId);

    parameters.addParameter (STR16 ("Integrated Measure"), STR16 (""), 1, 0,
                             Vst::ParameterInfo::kCanAutomate, kIntegratedMeasureId);

    parameters.addParameter (STR16 ("Speak Integrated LUFS"), STR16 (""), 1, 0,
                             Vst::ParameterInfo::kCanAutomate, kSpeakIntegratedId);

    parameters.addParameter (STR16 ("Reset Integrated LUFS"), STR16 (""), 1, 0,
                             Vst::ParameterInfo::kCanAutomate, kResetIntegratedId);

    return kResultOk;
}

tresult PLUGIN_API MeterTalkController::terminate ()
{
    return EditController::terminate ();
}

tresult PLUGIN_API MeterTalkController::setComponentState (IBStream* state)
{
    if (!state)
        return kResultFalse;

    int32 version = 0;
    int32 announcementMode = 0;
    int32 readoutContent = 2;
    float intervalMs = 10000.0f;
    float peakThresholdDb = 3.0f;
    float peakFloorDb = -60.0f;

    if (!readValue(state, &version, sizeof(version)) ||
        !readValue(state, &announcementMode, sizeof(announcementMode)) ||
        !readValue(state, &readoutContent, sizeof(readoutContent)) ||
        !readValue(state, &intervalMs, sizeof(intervalMs)) ||
        !readValue(state, &peakThresholdDb, sizeof(peakThresholdDb)) ||
        !readValue(state, &peakFloorDb, sizeof(peakFloorDb))) {
        return kResultFalse;
    }

    if (version > kStateVersion) {
        return kResultFalse;
    }

    setParamNormalized(kAnnouncementModeId, plainParamToNormalized(kAnnouncementModeId, announcementMode));
    setParamNormalized(kAnnouncementIntervalId, plainParamToNormalized(kAnnouncementIntervalId, intervalMs / 1000.0f));
    setParamNormalized(kReadoutContentId, plainParamToNormalized(kReadoutContentId, readoutContent));
    setParamNormalized(kPeakThresholdId, plainParamToNormalized(kPeakThresholdId, peakThresholdDb));
    setParamNormalized(kPeakFloorId, plainParamToNormalized(kPeakFloorId, peakFloorDb));

    return kResultOk;
}

tresult PLUGIN_API MeterTalkController::getParamStringByValue(Vst::ParamID tag,
                                                              Vst::ParamValue valueNormalized,
                                                              Vst::String128 string)
{
    switch (tag) {
        case kAnnouncementModeId: {
            int mode = static_cast<int>(valueNormalized * 2.0 + 0.5);
            const char* text = mode <= 0 ? "Off" : (mode == 1 ? "Periodic" : "On Significant Change");
            UString(string, 128).fromAscii(text);
            return kResultOk;
        }
        case kReadoutContentId: {
            int content = static_cast<int>(valueNormalized * 2.0 + 0.5);
            const char* text = content <= 0 ? "LUFS only" : (content == 1 ? "Peak only" : "Peak and LUFS");
            UString(string, 128).fromAscii(text);
            return kResultOk;
        }
        case kAnnouncementIntervalId: {
            double seconds = 1.0 + valueNormalized * (300.0 - 1.0);
            char text[32];
            std::snprintf(text, sizeof(text), seconds < 10.0 ? "%.1f s" : "%.0f s", seconds);
            UString(string, 128).fromAscii(text);
            return kResultOk;
        }
        case kPeakThresholdId: {
            double db = 0.1 + valueNormalized * (12.0 - 0.1);
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f dB", db);
            UString(string, 128).fromAscii(text);
            return kResultOk;
        }
        case kPeakFloorId: {
            double db = -100.0 + valueNormalized * 100.0;
            char text[32];
            std::snprintf(text, sizeof(text), "%.0f dB", db);
            UString(string, 128).fromAscii(text);
            return kResultOk;
        }
        case kIntegratedMeasureId:
        case kSpeakIntegratedId:
        case kResetIntegratedId:
            UString(string, 128).fromAscii(valueNormalized > 0.5 ? "On" : "Off");
            return kResultOk;
        default:
            break;
    }

    return EditController::getParamStringByValue(tag, valueNormalized, string);
}

Vst::ParamValue PLUGIN_API MeterTalkController::normalizedParamToPlain(Vst::ParamID tag,
                                                                       Vst::ParamValue valueNormalized)
{
    switch (tag) {
        case kAnnouncementModeId:
        case kReadoutContentId:
            return static_cast<Vst::ParamValue>(static_cast<int>(valueNormalized * 2.0 + 0.5));
        case kAnnouncementIntervalId:
            return 1.0 + valueNormalized * (300.0 - 1.0);
        case kPeakThresholdId:
            return 0.1 + valueNormalized * (12.0 - 0.1);
        case kPeakFloorId:
            return -100.0 + valueNormalized * 100.0;
        default:
            return EditController::normalizedParamToPlain(tag, valueNormalized);
    }
}

Vst::ParamValue PLUGIN_API MeterTalkController::plainParamToNormalized(Vst::ParamID tag,
                                                                       Vst::ParamValue plainValue)
{
    switch (tag) {
        case kAnnouncementModeId:
        case kReadoutContentId:
            return std::max(0.0, std::min(2.0, plainValue)) / 2.0;
        case kAnnouncementIntervalId:
            return (std::max(1.0, std::min(300.0, plainValue)) - 1.0) / (300.0 - 1.0);
        case kPeakThresholdId:
            return (std::max(0.1, std::min(12.0, plainValue)) - 0.1) / (12.0 - 0.1);
        case kPeakFloorId:
            return (std::max(-100.0, std::min(0.0, plainValue)) + 100.0) / 100.0;
        default:
            return EditController::plainParamToNormalized(tag, plainValue);
    }
}

} // namespace MeterTalk
} // namespace VST3
