#pragma once
#include <cstdint>

#if defined(_WIN32)
  #define VST_EXPORT extern "C" __declspec(dllexport)
  #define VSTCALLBACK __cdecl
#else
  #define VST_EXPORT extern "C" __attribute__((visibility("default")))
  #define VSTCALLBACK
#endif

struct AEffect;
typedef intptr_t (VSTCALLBACK *audioMasterCallback)(AEffect* effect, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);
typedef intptr_t (VSTCALLBACK *AEffectDispatcherProc)(AEffect* effect, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);
typedef void (VSTCALLBACK *AEffectProcessProc)(AEffect* effect, float** inputs, float** outputs, int32_t sampleFrames);
typedef void (VSTCALLBACK *AEffectProcessDoubleProc)(AEffect* effect, double** inputs, double** outputs, int32_t sampleFrames);
typedef void (VSTCALLBACK *AEffectSetParameterProc)(AEffect* effect, int32_t index, float parameter);
typedef float (VSTCALLBACK *AEffectGetParameterProc)(AEffect* effect, int32_t index);

struct ERect {
    int16_t top;
    int16_t left;
    int16_t bottom;
    int16_t right;
};

struct AEffect {
    int32_t magic;
    AEffectDispatcherProc dispatcher;
    AEffectProcessProc process;
    AEffectSetParameterProc setParameter;
    AEffectGetParameterProc getParameter;
    int32_t numPrograms;
    int32_t numParams;
    int32_t numInputs;
    int32_t numOutputs;
    int32_t flags;
    intptr_t resvd1;
    intptr_t resvd2;
    int32_t initialDelay;
    int32_t realQualities;
    int32_t offQualities;
    float ioRatio;
    void* object;
    void* user;
    int32_t uniqueID;
    int32_t version;
    AEffectProcessProc processReplacing;
    AEffectProcessDoubleProc processDoubleReplacing;
    char future[56];
};

enum VstConstants {
    kEffectMagic         = 0x56737450, // 'VstP'
    effFlagsHasEditor    = 1 << 0,
    effFlagsCanReplacing = 1 << 4,
    kPlugCategEffect     = 1,
    audioMasterAutomate  = 0,
    audioMasterVersion   = 1,
    effOpen              = 0,
    effClose             = 1,
    effSetProgram        = 2,
    effGetProgram        = 3,
    effGetProgramName    = 5,
    effGetParamLabel     = 6,
    effGetParamDisplay   = 7,
    effGetParamName      = 8,
    effSetSampleRate     = 10,
    effSetBlockSize      = 11,
    effMainsChanged      = 12,
    effEditGetRect       = 13,
    effEditOpen          = 14,
    effEditClose         = 15,
    effEditIdle          = 19,
    effGetPlugCategory   = 35,
    effGetEffectName     = 45,
    effGetVendorString   = 47,
    effGetProductString  = 48,
    effGetVendorVersion  = 49,
    effCanDo             = 51,
    effGetVstVersion     = 58,
    effStartProcess      = 71,
    effStopProcess       = 72
};
