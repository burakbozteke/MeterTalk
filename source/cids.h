#pragma once

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace VST3 {
namespace MeterTalk {

static const Steinberg::FUID kMeterTalkProcessorUID (0x12345678, 0x9ABCDEF0, 0x11223344, 0x556677A0);
static const Steinberg::FUID kMeterTalkControllerUID (0x12345678, 0x9ABCDEF0, 0x11223344, 0x556677A1);

#define MeterTalkVST3Category "Fx|Analyzer"

enum MeterTalkParams {
    kAnnouncementModeId = 100,
    kAnnouncementIntervalId = 101,
    kReadoutContentId = 102,
    kSpeakNowId = 103,
    kPeakThresholdId = 104,
    kPeakFloorId = 105,
    kIntegratedMeasureId = 106,
    kSpeakIntegratedId = 107,
    kResetIntegratedId = 108
};

} // namespace MeterTalk
} // namespace VST3
