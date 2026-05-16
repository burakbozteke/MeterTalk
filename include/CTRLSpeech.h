#ifndef _CTRLSPEECH_H_
#define _CTRLSPEECH_H_

#define CTRLSPEECH_API

#define CTRLSPEECH_CALL __cdecl

#ifdef __cplusplus
extern "C" {
#endif

#ifndef __cplusplus
#include <stdbool.h>
#include <wchar.h>
#endif


    CTRLSPEECH_API void           CTRLSPEECH_CALL CTRLSpeech_Load(void);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_IsLoaded(void);
    CTRLSPEECH_API void           CTRLSPEECH_CALL CTRLSpeech_Unload(void);
    CTRLSPEECH_API void           CTRLSPEECH_CALL CTRLSpeech_TrySAPI(bool trySAPI);
    CTRLSPEECH_API void           CTRLSPEECH_CALL CTRLSpeech_PreferSAPI(bool preferSAPI);
    CTRLSPEECH_API const wchar_t* CTRLSPEECH_CALL CTRLSpeech_DetectScreenReader(void);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_HasSpeech(void);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_HasBraille(void);

#ifdef __cplusplus
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Output(const wchar_t* str, bool interrupt = false);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Speak(const wchar_t* str, bool interrupt = false);
#else
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Output(const wchar_t* str, bool interrupt);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Speak(const wchar_t* str, bool interrupt);
#endif

    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Braille(const wchar_t* str);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_IsSpeaking(void);
    CTRLSPEECH_API bool           CTRLSPEECH_CALL CTRLSpeech_Silence(void);

#ifdef __cplusplus
}
#endif
#endif
