#pragma once
#include <cstdint>

/*
    Definiciones minimas de la interfaz binaria (ABI) de plugins VST 2.x
    necesarias para cargar efectos de audio. Escritas para RosaCaster a partir del
    comportamiento publico y documentado de la interfaz; no contienen codigo del SDK.
    Solo se usa lo necesario para un host de efectos (sin MIDI ni instrumentos).
*/

namespace rosa::vst2
{
#if defined(_WIN32)
 #define ROSA_VSTCALL __cdecl
#else
 #define ROSA_VSTCALL
#endif

struct Effect;

using HostCallback        = intptr_t (ROSA_VSTCALL*) (Effect*, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);
using DispatcherProc      = intptr_t (ROSA_VSTCALL*) (Effect*, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);
using ProcessProc         = void     (ROSA_VSTCALL*) (Effect*, float** inputs, float** outputs, int32_t sampleFrames);
using ProcessDoubleProc   = void     (ROSA_VSTCALL*) (Effect*, double** inputs, double** outputs, int32_t sampleFrames);
using SetParameterProc    = void     (ROSA_VSTCALL*) (Effect*, int32_t index, float value);
using GetParameterProc    = float    (ROSA_VSTCALL*) (Effect*, int32_t index);
using EntryProc           = Effect*  (ROSA_VSTCALL*) (HostCallback);

constexpr int32_t kMagic = ('V' << 24) | ('s' << 16) | ('t' << 8) | 'P';

struct Effect
{
    int32_t magic;
    DispatcherProc dispatcher;
    ProcessProc processAccumulating;   // obsoleto
    SetParameterProc setParameter;
    GetParameterProc getParameter;
    int32_t numPrograms;
    int32_t numParams;
    int32_t numInputs;
    int32_t numOutputs;
    int32_t flags;
    intptr_t hostReserved1;            // uso del host (guardamos el puntero de nuestra instancia)
    intptr_t hostReserved2;
    int32_t initialDelay;
    int32_t realQualities;
    int32_t offQualities;
    float ioRatio;
    void* object;
    void* user;
    int32_t uniqueID;
    int32_t version;
    ProcessProc processReplacing;
    ProcessDoubleProc processDoubleReplacing;
    char future[56];
};

struct Rect
{
    int16_t top, left, bottom, right;
};

struct TimeInfo
{
    double samplePos;
    double sampleRate;
    double nanoSeconds;
    double ppqPos;
    double tempo;
    double barStartPos;
    double cycleStartPos;
    double cycleEndPos;
    int32_t timeSigNumerator;
    int32_t timeSigDenominator;
    int32_t smpteOffset;
    int32_t smpteFrameRate;
    int32_t samplesToNextClock;
    int32_t flags;
};

// Banderas del efecto
enum : int32_t
{
    flagHasEditor      = 1 << 0,
    flagCanReplacing   = 1 << 4,
    flagProgramChunks  = 1 << 5,
    flagIsSynth        = 1 << 8,
};

// Banderas de TimeInfo
enum : int32_t
{
    timeTransportPlaying = 1 << 1,
    timeTempoValid       = 1 << 10,
    timeSigValid         = 1 << 13,
};

// Codigos que el host envia al plugin
enum : int32_t
{
    opOpen = 0,
    opClose = 1,
    opSetProgram = 2,
    opGetProgram = 3,
    opGetParamName = 8,
    opSetSampleRate = 10,
    opSetBlockSize = 11,
    opMainsChanged = 12,
    opEditGetRect = 13,
    opEditOpen = 14,
    opEditClose = 15,
    opEditIdle = 19,
    opGetChunk = 23,
    opSetChunk = 24,
    opGetPlugCategory = 35,
    opGetEffectName = 45,
    opGetVendorString = 47,
    opGetProductString = 48,
    opCanDo = 51,
    opGetVstVersion = 58,
    opStartProcess = 71,
    opStopProcess = 72,
};

// Codigos que el plugin envia al host
enum : int32_t
{
    hostAutomate = 0,
    hostVersion = 1,
    hostCurrentId = 2,
    hostIdle = 3,
    hostWantMidi = 6,
    hostGetTime = 7,
    hostProcessEvents = 8,
    hostIOChanged = 13,
    hostNeedIdle = 14,
    hostSizeWindow = 15,
    hostGetSampleRate = 16,
    hostGetBlockSize = 17,
    hostGetInputLatency = 18,
    hostGetOutputLatency = 19,
    hostGetCurrentProcessLevel = 23,
    hostGetAutomationState = 24,
    hostGetVendorString = 32,
    hostGetProductString = 33,
    hostGetVendorVersion = 34,
    hostCanDo = 37,
    hostGetLanguage = 38,
    hostGetDirectory = 41,
    hostUpdateDisplay = 42,
    hostBeginEdit = 43,
    hostEndEdit = 44,
};

constexpr int32_t categoryShell = 10;
} // namespace rosa::vst2
