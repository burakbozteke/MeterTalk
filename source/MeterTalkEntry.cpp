#include "MeterTalkController.h"
#include "MeterTalkProcessor.h"
#include "cids.h"
#include "version.h"

#include "public.sdk/source/main/pluginfactory.h"

#define stringPluginName "MeterTalk"

using namespace Steinberg::Vst;
using namespace VST3::MeterTalk;

BEGIN_FACTORY_DEF (stringCompanyName, stringCompanyWeb, stringCompanyEmail)

    DEF_CLASS2 (INLINE_UID_FROM_FUID(kMeterTalkProcessorUID),
                PClassInfo::kManyInstances,
                kVstAudioEffectClass,
                stringPluginName,
                Vst::kDistributable,
                MeterTalkVST3Category,
                stringPluginVersion,
                kVstVersionString,
                MeterTalkProcessor::createInstance)

    DEF_CLASS2 (INLINE_UID_FROM_FUID(kMeterTalkControllerUID),
                PClassInfo::kManyInstances,
                kVstComponentControllerClass,
                stringPluginName "Controller",
                0,
                "",
                stringPluginVersion,
                kVstVersionString,
                MeterTalkController::createInstance)

END_FACTORY
