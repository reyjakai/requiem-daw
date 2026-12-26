// RequiemDAW Native Windows Live VST2 + VST3 Audio, MIDI, State & Native GUI Host
// - Supports both 64-bit VST2 (.dll) and VST3 (.vst3 single-file or bundle directory)
// - Dedicated COM STA thread per plugin for async loading & live same-instance GUI
// - Non-blocking TryEnterCriticalSection audio callback (zero UI/audio lockups)
// - Real MIDI note-on/off/all-notes-off queuing + host tempo/transport context
// - State chunk save/restore (compatible with FL Studio Fruity Wrapper TLV blobs)

#include <windows.h>
#include <objbase.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define REQ_MAX_VSTS           32
#define REQ_VST_MAX_MIDI       256
#define REQ_VST_MAX_CH         64
#define REQ_VST_MAX_BLK        2048
#define REQ_VST_MAX_PARAMS     256
#define REQ_VST_PARAM_NAME_MAX 128
#define REQ_VST_PARAM_Q_CAP    256
#define REQ_VST_PARAM_Q_MASK   (REQ_VST_PARAM_Q_CAP - 1)

// Status codes returned by req_vst_status(handle)
#define REQ_VST_ST_NONE    0
#define REQ_VST_ST_LOADING 1
#define REQ_VST_ST_READY   2
#define REQ_VST_ST_ERROR   3

// ============================================================================
// VST2 C ABI Structures (64-bit)
// ============================================================================

typedef intptr_t (*req_vst2_host_cb_t)(void *effect, int32_t opcode, int32_t index, intptr_t value, void *ptr, float opt);

typedef struct ReqVst2AEffect {
    int32_t magic;
    intptr_t (*dispatcher)(struct ReqVst2AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt);
    void (*process)(struct ReqVst2AEffect *e, float **in, float **out, int32_t frames);
    void (*set_param)(struct ReqVst2AEffect *e, int32_t idx, float val);
    float (*get_param)(struct ReqVst2AEffect *e, int32_t idx);
    int32_t num_programs;
    int32_t num_params;
    int32_t num_inputs;
    int32_t num_outputs;
    int32_t flags;
    intptr_t resvd1;
    intptr_t resvd2;
    int32_t initial_delay;
    int32_t real_qualities;
    int32_t off_qualities;
    float io_ratio;
    void *object;
    void *user;
    int32_t unique_id;
    int32_t version;
    void (*process_replacing)(struct ReqVst2AEffect *e, float **in, float **out, int32_t frames);
    void (*process_double)(struct ReqVst2AEffect *e, double **in, double **out, int32_t frames);
} ReqVst2AEffect;

typedef ReqVst2AEffect *(*req_vst2_entry_t)(req_vst2_host_cb_t cb);

typedef struct ReqVst2Rect {
    int16_t top;
    int16_t left;
    int16_t bottom;
    int16_t right;
} ReqVst2Rect;

typedef struct ReqVst2MidiEvent {
    int32_t type;             // 1 = kVstMidiType
    int32_t byteSize;         // sizeof(ReqVst2MidiEvent)
    int32_t deltaFrames;
    int32_t flags;
    int32_t noteLength;
    int32_t noteOffset;
    char    midiData[4];
    char    detune;
    char    noteOffVelocity;
    char    reserved1;
    char    reserved2;
} ReqVst2MidiEvent;

typedef struct ReqVst2Events {
    int32_t numEvents;
    intptr_t reserved;
    void *events[REQ_VST_MAX_MIDI];
} ReqVst2Events;

typedef struct ReqVst2TimeInfo {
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
} ReqVst2TimeInfo;

// ============================================================================
// VST3 COM ABI Structures (Steinberg VST3 SDK 3.7+ on Windows x86_64)
// ============================================================================

typedef uint8_t Vst3TUID[16];
typedef int32_t tresult;
#define kResultOk      0
#define kResultFalse   1
#define kNoInterface   ((tresult)0x80004002)
#define kInvalidArg    ((tresult)0x80070057)
#define kNotImplemented ((tresult)0x80004001)

// Windows COM_COMPATIBLE=1 TUID byte layout (little-endian for l1 and both 16-bit halves of l2)
#define VST3_UID_BYTES(l1, l2, l3, l4) { \
    (uint8_t)(((uint32_t)(l1)) & 0xFFu), \
    (uint8_t)((((uint32_t)(l1)) >> 8) & 0xFFu), \
    (uint8_t)((((uint32_t)(l1)) >> 16) & 0xFFu), \
    (uint8_t)((((uint32_t)(l1)) >> 24) & 0xFFu), \
    (uint8_t)((((uint32_t)(l2)) >> 16) & 0xFFu), \
    (uint8_t)((((uint32_t)(l2)) >> 24) & 0xFFu), \
    (uint8_t)(((uint32_t)(l2)) & 0xFFu), \
    (uint8_t)((((uint32_t)(l2)) >> 8) & 0xFFu), \
    (uint8_t)((((uint32_t)(l3)) >> 24) & 0xFFu), \
    (uint8_t)((((uint32_t)(l3)) >> 16) & 0xFFu), \
    (uint8_t)((((uint32_t)(l3)) >> 8) & 0xFFu), \
    (uint8_t)(((uint32_t)(l3)) & 0xFFu), \
    (uint8_t)((((uint32_t)(l4)) >> 24) & 0xFFu), \
    (uint8_t)((((uint32_t)(l4)) >> 16) & 0xFFu), \
    (uint8_t)((((uint32_t)(l4)) >> 8) & 0xFFu), \
    (uint8_t)(((uint32_t)(l4)) & 0xFFu) \
}

static const Vst3TUID IID_FUnknown        = VST3_UID_BYTES(0x00000000, 0x00000000, 0xC0000000, 0x00000046);
static const Vst3TUID IID_IHostApp        = VST3_UID_BYTES(0x58E595CC, 0xDB2D4969, 0x8B6AAF8C, 0x36A664E5);
static const Vst3TUID IID_IComponent      = VST3_UID_BYTES(0xE831FF31, 0xF2D54301, 0x928EBBEE, 0x25697802);
static const Vst3TUID IID_IAudioProcessor = VST3_UID_BYTES(0x42043F99, 0xB7DA453C, 0xA569E79D, 0x9AAEC33D);
static const Vst3TUID IID_IEditController = VST3_UID_BYTES(0xDCD7BBE3, 0x7742448D, 0xA874AACC, 0x979C759E);
static const Vst3TUID IID_IComponentHandler = VST3_UID_BYTES(0x93A0BEA3, 0x0BD045DB, 0x8E890B0C, 0xC1E46AC6);
static const Vst3TUID IID_IPlugView       = VST3_UID_BYTES(0x5BC32507, 0xD06049EA, 0xA6151B52, 0x2B755B29);
static const Vst3TUID IID_IPlugFrame      = VST3_UID_BYTES(0x367FAF01, 0xAFA94693, 0x8D4DA2A0, 0xED0882A3);
static const Vst3TUID IID_IBStream        = VST3_UID_BYTES(0xC3BF6EA2, 0x30994EF0, 0x9B6BF990, 0x1EE33E9B);
static const Vst3TUID IID_IEventList      = VST3_UID_BYTES(0x3A2C4214, 0x346349FE, 0xB2C4F397, 0xB9695A44);
static const Vst3TUID IID_IParamChanges   = VST3_UID_BYTES(0xA4779663, 0x0BB64A56, 0xB44384A8, 0x466FEB9D);
static const Vst3TUID IID_IParamValQueue  = VST3_UID_BYTES(0x01263A18, 0xED074F6F, 0x98C9D356, 0x4686F9BA);
static const Vst3TUID IID_IMidiMapping    = VST3_UID_BYTES(0xDF0FF9F7, 0x49B74669, 0xB63AB732, 0x7ADBF5E5);
static const Vst3TUID IID_IConnPoint      = VST3_UID_BYTES(0x70A4156F, 0x6E6E4026, 0x989148BF, 0xAA60D8D1);

static int uid_eq(const void *a, const void *b) {
    return (a && b && memcmp(a, b, 16) == 0) ? 1 : 0;
}

typedef struct FUnknownVtbl {
    tresult  (STDMETHODCALLTYPE *queryInterface)(void *self, const Vst3TUID iid, void **obj);
    uint32_t (STDMETHODCALLTYPE *addRef)(void *self);
    uint32_t (STDMETHODCALLTYPE *release)(void *self);
} FUnknownVtbl;

typedef struct FUnknown {
    FUnknownVtbl *lpVtbl;
} FUnknown;

typedef struct PFactoryInfo {
    char vendor[64];
    char url[256];
    char email[128];
    int32_t flags;
} PFactoryInfo;

typedef struct PClassInfo {
    Vst3TUID cid;
    int32_t cardinality;
    char category[32];
    char name[64];
} PClassInfo;

typedef struct IPluginFactoryVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *getFactoryInfo)(void *self, PFactoryInfo *info);
    int32_t (STDMETHODCALLTYPE *countClasses)(void *self);
    tresult (STDMETHODCALLTYPE *getClassInfo)(void *self, int32_t index, PClassInfo *info);
    tresult (STDMETHODCALLTYPE *createInstance)(void *self, const char *cid, const char *iid, void **obj);
} IPluginFactoryVtbl;

typedef struct IPluginFactory { IPluginFactoryVtbl *lpVtbl; } IPluginFactory;

typedef struct BusInfo {
    int32_t mediaType;  // 0 = Audio, 1 = Event
    int32_t direction;  // 0 = Input, 1 = Output
    int32_t channelCount;
    uint16_t name[128];
    int32_t busType;
    uint32_t flags;
} BusInfo;

typedef struct IComponentVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *initialize)(void *self, FUnknown *context);
    tresult (STDMETHODCALLTYPE *terminate)(void *self);
    tresult (STDMETHODCALLTYPE *getControllerClassId)(void *self, Vst3TUID classId);
    tresult (STDMETHODCALLTYPE *setIoMode)(void *self, int32_t mode);
    int32_t (STDMETHODCALLTYPE *getBusCount)(void *self, int32_t type, int32_t dir);
    tresult (STDMETHODCALLTYPE *getBusInfo)(void *self, int32_t type, int32_t dir, int32_t index, BusInfo *bus);
    tresult (STDMETHODCALLTYPE *getRoutingInfo)(void *self, void *inInfo, void *outInfo);
    tresult (STDMETHODCALLTYPE *activateBus)(void *self, int32_t type, int32_t dir, int32_t index, uint8_t state);
    tresult (STDMETHODCALLTYPE *setActive)(void *self, uint8_t state);
    tresult (STDMETHODCALLTYPE *setState)(void *self, void *state);
    tresult (STDMETHODCALLTYPE *getState)(void *self, void *state);
} IComponentVtbl;

typedef struct IComponent { IComponentVtbl *lpVtbl; } IComponent;

typedef struct ProcessSetup {
    int32_t processMode;        // 0 = kRealtime
    int32_t symbolicSampleSize; // 0 = kSample32
    int32_t maxSamplesPerBlock;
    double  sampleRate;
} ProcessSetup;

typedef struct AudioBusBuffers {
    int32_t numChannels;
    uint64_t silenceFlags;
    union {
        float **channelBuffers32;
        double **channelBuffers64;
    };
} AudioBusBuffers;

typedef struct ProcessContext {
    uint32_t state;
    double   sampleRate;
    int64_t  projectTimeSamples;
    int64_t  systemTime;
    int64_t  continousTimeSamples;
    double   projectTimeMusic;
    double   barPositionMusic;
    double   cycleStartMusic;
    double   cycleEndMusic;
    double   tempo;
    int32_t  timeSigNumerator;
    int32_t  timeSigDenominator;
    int32_t  chord_key;
    int32_t  chord_mask;
    int32_t  smpteOffsetSubframes;
    int32_t  frameRate_fps;
    uint32_t frameRate_flags;
    int32_t  samplesToNextClock;
} ProcessContext;

typedef struct ProcessData {
    int32_t processMode;
    int32_t symbolicSampleSize;
    int32_t numSamples;
    int32_t numInputs;
    int32_t numOutputs;
    AudioBusBuffers *inputs;
    AudioBusBuffers *outputs;
    void *inputParameterChanges;
    void *outputParameterChanges;
    void *inputEvents;
    void *outputEvents;
    ProcessContext *processContext;
} ProcessData;

typedef struct IAudioProcessorVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *setBusArrangements)(void *self, uint64_t *inputs, int32_t numIns, uint64_t *outputs, int32_t numOuts);
    tresult (STDMETHODCALLTYPE *getBusArrangement)(void *self, int32_t dir, int32_t index, uint64_t *arr);
    tresult (STDMETHODCALLTYPE *canProcessSampleSize)(void *self, int32_t symbolicSampleSize);
    uint32_t (STDMETHODCALLTYPE *getLatencySamples)(void *self);
    tresult (STDMETHODCALLTYPE *setupProcessing)(void *self, ProcessSetup *setup);
    tresult (STDMETHODCALLTYPE *setProcessing)(void *self, uint8_t state);
    tresult (STDMETHODCALLTYPE *process)(void *self, ProcessData *data);
    uint32_t (STDMETHODCALLTYPE *getTailSamples)(void *self);
} IAudioProcessorVtbl;

typedef struct IAudioProcessor { IAudioProcessorVtbl *lpVtbl; } IAudioProcessor;

typedef struct ViewRect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} ViewRect;

typedef struct IPlugViewVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *isPlatformTypeSupported)(void *self, const char *type);
    tresult (STDMETHODCALLTYPE *attached)(void *self, void *parent, const char *type);
    tresult (STDMETHODCALLTYPE *removed)(void *self);
    tresult (STDMETHODCALLTYPE *onWheel)(void *self, float distance);
    tresult (STDMETHODCALLTYPE *onKeyDown)(void *self, uint16_t key, int16_t keyCode, int16_t modifiers);
    tresult (STDMETHODCALLTYPE *onKeyUp)(void *self, uint16_t key, int16_t keyCode, int16_t modifiers);
    tresult (STDMETHODCALLTYPE *getSize)(void *self, ViewRect *size);
    tresult (STDMETHODCALLTYPE *onSize)(void *self, ViewRect *newSize);
    tresult (STDMETHODCALLTYPE *onFocus)(void *self, uint8_t state);
    tresult (STDMETHODCALLTYPE *setFrame)(void *self, void *frame);
    tresult (STDMETHODCALLTYPE *canResize)(void *self);
    tresult (STDMETHODCALLTYPE *checkSizeConstraint)(void *self, ViewRect *rect);
} IPlugViewVtbl;

typedef struct IPlugView { IPlugViewVtbl *lpVtbl; } IPlugView;

typedef struct Vst3ParameterInfo {
    uint32_t id;
    uint16_t title[128];
    uint16_t shortTitle[128];
    uint16_t units[128];
    int32_t  stepCount;
    double   defaultNormalizedValue;
    int32_t  unitId;
    int32_t  flags;
} Vst3ParameterInfo;

static_assert(sizeof(Vst3ParameterInfo) == 792, "VST3 ParameterInfo ABI size mismatch");
static_assert(offsetof(Vst3ParameterInfo, defaultNormalizedValue) == 776, "VST3 ParameterInfo ABI offset mismatch");

typedef struct IEditControllerVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *initialize)(void *self, FUnknown *context);
    tresult (STDMETHODCALLTYPE *terminate)(void *self);
    tresult (STDMETHODCALLTYPE *setComponentState)(void *self, void *state);
    tresult (STDMETHODCALLTYPE *setState)(void *self, void *state);
    tresult (STDMETHODCALLTYPE *getState)(void *self, void *state);
    int32_t (STDMETHODCALLTYPE *getParameterCount)(void *self);
    tresult (STDMETHODCALLTYPE *getParameterInfo)(void *self, int32_t paramIndex, Vst3ParameterInfo *info);
    tresult (STDMETHODCALLTYPE *getParamStringByValue)(void *self, uint32_t id, double val, uint16_t *str);
    tresult (STDMETHODCALLTYPE *getParamValueByString)(void *self, uint32_t id, uint16_t *str, double *val);
    double  (STDMETHODCALLTYPE *normalizedParamToPlain)(void *self, uint32_t id, double val);
    double  (STDMETHODCALLTYPE *plainParamToNormalized)(void *self, uint32_t id, double val);
    double  (STDMETHODCALLTYPE *getParamNormalized)(void *self, uint32_t id);
    tresult (STDMETHODCALLTYPE *setParamNormalized)(void *self, uint32_t id, double val);
    tresult (STDMETHODCALLTYPE *setComponentHandler)(void *self, void *handler);
    IPlugView *(STDMETHODCALLTYPE *createView)(void *self, const char *name);
} IEditControllerVtbl;

typedef struct IEditController { IEditControllerVtbl *lpVtbl; } IEditController;

typedef struct IConnectionPointVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *connect)(void *self, void *other);
    tresult (STDMETHODCALLTYPE *disconnect)(void *self, void *other);
    tresult (STDMETHODCALLTYPE *notify)(void *self, void *message);
} IConnectionPointVtbl;

typedef struct IConnectionPoint { IConnectionPointVtbl *lpVtbl; } IConnectionPoint;

typedef struct IMidiMappingVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *getMidiControllerAssignment)(
        void *self, int32_t busIndex, int16_t channel, int16_t midiControllerNumber, uint32_t *id);
} IMidiMappingVtbl;

typedef struct IMidiMapping { IMidiMappingVtbl *lpVtbl; } IMidiMapping;

typedef struct Vst3NoteOnEvent {
    int16_t channel;
    int16_t pitch;
    float   tuning;
    float   velocity;
    int32_t length;
    int32_t noteId;
} Vst3NoteOnEvent;

typedef struct Vst3NoteOffEvent {
    int16_t channel;
    int16_t pitch;
    float   velocity;
    int32_t noteId;
    float   tuning;
} Vst3NoteOffEvent;

typedef struct Vst3Event {
    int32_t  busIndex;
    int32_t  sampleOffset;
    double   ppqPosition;
    uint16_t flags;
    uint16_t type; // 0 = kNoteOnEvent, 1 = kNoteOffEvent
    union {
        Vst3NoteOnEvent  noteOn;
        Vst3NoteOffEvent noteOff;
        uint64_t         align8[4]; // Forces 8-byte union alignment (offset 24 on x64, matching Steinberg::Vst::Event!)
    };
} Vst3Event;

// ============================================================================
// Minimal Host COM Objects: IHostApplication, IComponentHandler, IBStream, IEventList, IPlugFrame
// ============================================================================

typedef struct HostAppVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *getName)(void *self, uint16_t *name);
    tresult (STDMETHODCALLTYPE *createInstance)(void *self, void *cid, void *iid, void **obj);
} HostAppVtbl;

typedef struct HostAppObj {
    HostAppVtbl *lpVtbl;
} HostAppObj;

static tresult STDMETHODCALLTYPE ha_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IHostApp)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static uint32_t STDMETHODCALLTYPE ha_addref(void *self) { (void)self; return 1; }
static uint32_t STDMETHODCALLTYPE ha_release(void *self) { (void)self; return 1; }
static tresult STDMETHODCALLTYPE ha_getName(void *self, uint16_t *name) {
    (void)self;
    if (!name) return kInvalidArg;
    const wchar_t *s = L"RequiemDAW";
    for (int i = 0; s[i]; i++) name[i] = (uint16_t)s[i];
    name[10] = 0;
    return kResultOk;
}
static tresult STDMETHODCALLTYPE ha_createInst(void *self, void *cid, void *iid, void **obj) {
    (void)self; (void)cid; (void)iid;
    if (obj) *obj = NULL;
    return kNotImplemented;
}
static HostAppVtbl g_host_app_vtbl = { { ha_qi, ha_addref, ha_release }, ha_getName, ha_createInst };
static HostAppObj g_host_app = { &g_host_app_vtbl };

// Per-instance IComponentHandler (forwards native GUI performEdit changes to audio processor)
struct ReqVstInst;

typedef struct CompHandlerVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *beginEdit)(void *self, uint32_t id);
    tresult (STDMETHODCALLTYPE *performEdit)(void *self, uint32_t id, double val);
    tresult (STDMETHODCALLTYPE *endEdit)(void *self, uint32_t id);
    tresult (STDMETHODCALLTYPE *restartComponent)(void *self, int32_t flags);
} CompHandlerVtbl;

typedef struct CompHandlerObj {
    CompHandlerVtbl   *lpVtbl;
    struct ReqVstInst *inst;
} CompHandlerObj;

static tresult STDMETHODCALLTYPE ch_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IComponentHandler)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static tresult STDMETHODCALLTYPE ch_be(void *self, uint32_t id) { (void)self; (void)id; return kResultOk; }
static tresult STDMETHODCALLTYPE ch_pe(void *self, uint32_t id, double v);
static tresult STDMETHODCALLTYPE ch_ee(void *self, uint32_t id) { (void)self; (void)id; return kResultOk; }
static tresult STDMETHODCALLTYPE ch_rc(void *self, int32_t f) { (void)self; (void)f; return kResultOk; }
static CompHandlerVtbl g_comp_handler_vtbl = { { ch_qi, ha_addref, ha_release }, ch_be, ch_pe, ch_ee, ch_rc };

// Memory IBStream for VST3 getState / setState
typedef struct MemBStreamVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *read)(void *self, void *buffer, int32_t numBytes, int32_t *numBytesRead);
    tresult (STDMETHODCALLTYPE *write)(void *self, void *buffer, int32_t numBytes, int32_t *numBytesWritten);
    tresult (STDMETHODCALLTYPE *seek)(void *self, int64_t pos, int32_t mode, int64_t *result);
    tresult (STDMETHODCALLTYPE *tell)(void *self, int64_t *pos);
} MemBStreamVtbl;

typedef struct MemBStream {
    MemBStreamVtbl *lpVtbl;
    uint8_t *data;
    size_t   len;
    size_t   cap;
    size_t   pos;
} MemBStream;

static tresult STDMETHODCALLTYPE bs_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IBStream)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static tresult STDMETHODCALLTYPE bs_read(void *self, void *buf, int32_t n, int32_t *out_n) {
    MemBStream *s = (MemBStream *)self;
    if (!buf || n < 0) return kInvalidArg;
    size_t avail = (s->pos < s->len) ? (s->len - s->pos) : 0;
    size_t take = ((size_t)n < avail) ? (size_t)n : avail;
    if (take > 0) memcpy(buf, s->data + s->pos, take);
    s->pos += take;
    if (out_n) *out_n = (int32_t)take;
    return kResultOk;
}
static tresult STDMETHODCALLTYPE bs_write(void *self, void *buf, int32_t n, int32_t *out_n) {
    MemBStream *s = (MemBStream *)self;
    if (!buf || n < 0) return kInvalidArg;
    size_t need = s->pos + (size_t)n;
    if (need > s->cap) {
        size_t ncap = s->cap ? s->cap * 2 : 4096;
        while (ncap < need) ncap *= 2;
        uint8_t *nd = (uint8_t *)realloc(s->data, ncap);
        if (!nd) return kResultFalse;
        s->data = nd;
        s->cap = ncap;
    }
    if (n > 0) memcpy(s->data + s->pos, buf, (size_t)n);
    s->pos += (size_t)n;
    if (s->pos > s->len) s->len = s->pos;
    if (out_n) *out_n = n;
    return kResultOk;
}
static tresult STDMETHODCALLTYPE bs_seek(void *self, int64_t pos, int32_t mode, int64_t *res) {
    MemBStream *s = (MemBStream *)self;
    int64_t np = 0;
    if (mode == 0) np = pos;
    else if (mode == 1) np = (int64_t)s->pos + pos;
    else if (mode == 2) np = (int64_t)s->len + pos;
    if (np < 0) np = 0;
    if ((size_t)np > s->len) np = (int64_t)s->len;
    s->pos = (size_t)np;
    if (res) *res = np;
    return kResultOk;
}
static tresult STDMETHODCALLTYPE bs_tell(void *self, int64_t *pos) {
    MemBStream *s = (MemBStream *)self;
    if (pos) *pos = (int64_t)s->pos;
    return kResultOk;
}
static MemBStreamVtbl g_mem_bstream_vtbl = { { bs_qi, ha_addref, ha_release }, bs_read, bs_write, bs_seek, bs_tell };

// IEventList for VST3 MIDI input
typedef struct MemEventListVtbl {
    FUnknownVtbl base;
    int32_t (STDMETHODCALLTYPE *getEventCount)(void *self);
    tresult (STDMETHODCALLTYPE *getEvent)(void *self, int32_t index, Vst3Event *e);
    tresult (STDMETHODCALLTYPE *addEvent)(void *self, Vst3Event *e);
} MemEventListVtbl;

typedef struct MemEventList {
    MemEventListVtbl *lpVtbl;
    Vst3Event events[REQ_VST_MAX_MIDI];
    int32_t   count;
} MemEventList;

static tresult STDMETHODCALLTYPE el_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IEventList)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static int32_t STDMETHODCALLTYPE el_cnt(void *self) { return ((MemEventList *)self)->count; }
static tresult STDMETHODCALLTYPE el_get(void *self, int32_t idx, Vst3Event *e) {
    MemEventList *l = (MemEventList *)self;
    if (!e || idx < 0 || idx >= l->count) return kInvalidArg;
    *e = l->events[idx];
    return kResultOk;
}
static tresult STDMETHODCALLTYPE el_add(void *self, Vst3Event *e) {
    MemEventList *l = (MemEventList *)self;
    if (!e || l->count >= REQ_VST_MAX_MIDI) return kResultFalse;
    l->events[l->count++] = *e;
    return kResultOk;
}
static MemEventListVtbl g_event_list_vtbl = { { el_qi, ha_addref, ha_release }, el_cnt, el_get, el_add };

// Empty IParameterChanges COM object (required non-null by many JUCE / VST3 plugins)
typedef struct EmptyParamChangesVtbl {
    FUnknownVtbl base;
    int32_t (STDMETHODCALLTYPE *getParameterCount)(void *self);
    void   *(STDMETHODCALLTYPE *getParameterData)(void *self, int32_t index);
    void   *(STDMETHODCALLTYPE *addParameterData)(void *self, const uint32_t *id, int32_t *index);
} EmptyParamChangesVtbl;
typedef struct EmptyParamChangesObj { EmptyParamChangesVtbl *lpVtbl; } EmptyParamChangesObj;

static tresult STDMETHODCALLTYPE pc_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IParamChanges)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static int32_t STDMETHODCALLTYPE pc_cnt(void *self) { (void)self; return 0; }
static void *STDMETHODCALLTYPE pc_get(void *self, int32_t idx) { (void)self; (void)idx; return NULL; }
static void *STDMETHODCALLTYPE pc_add(void *self, const uint32_t *id, int32_t *idx) { (void)self; (void)id; if (idx) *idx = 0; return NULL; }
static EmptyParamChangesVtbl g_empty_pc_vtbl = { { pc_qi, ha_addref, ha_release }, pc_cnt, pc_get, pc_add };
static EmptyParamChangesObj  g_empty_pc = { &g_empty_pc_vtbl };

// Real zero-alloc IParameterChanges + IParamValueQueue for VST3 automation, MIDI CC & Pitch-Bend
#define REQ_VST3_MAX_PQ  272
#define REQ_VST3_MAX_PTS 8

typedef struct MemParamValQueueVtbl {
    FUnknownVtbl base;
    uint32_t (STDMETHODCALLTYPE *getParameterId)(void *self);
    int32_t  (STDMETHODCALLTYPE *getPointCount)(void *self);
    tresult  (STDMETHODCALLTYPE *getPoint)(void *self, int32_t index, int32_t *sampleOffset, double *value);
    tresult  (STDMETHODCALLTYPE *addPoint)(void *self, int32_t sampleOffset, double value, int32_t *index);
} MemParamValQueueVtbl;

typedef struct MemParamValQueue {
    MemParamValQueueVtbl *lpVtbl;
    uint32_t param_id;
    int32_t  count;
    int32_t  offsets[REQ_VST3_MAX_PTS];
    double   values[REQ_VST3_MAX_PTS];
} MemParamValQueue;

static tresult STDMETHODCALLTYPE pq_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IParamValQueue)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static uint32_t STDMETHODCALLTYPE pq_id(void *self) { return ((MemParamValQueue *)self)->param_id; }
static int32_t  STDMETHODCALLTYPE pq_cnt(void *self) { return ((MemParamValQueue *)self)->count; }
static tresult  STDMETHODCALLTYPE pq_get(void *self, int32_t idx, int32_t *off, double *val) {
    MemParamValQueue *q = (MemParamValQueue *)self;
    if (idx < 0 || idx >= q->count) return kInvalidArg;
    if (off) *off = q->offsets[idx];
    if (val) *val = q->values[idx];
    return kResultOk;
}
static tresult STDMETHODCALLTYPE pq_add(void *self, int32_t off, double val, int32_t *idx) {
    MemParamValQueue *q = (MemParamValQueue *)self;
    if (q->count >= REQ_VST3_MAX_PTS) return kResultFalse;
    int32_t i = q->count++;
    q->offsets[i] = off;
    q->values[i] = val;
    if (idx) *idx = i;
    return kResultOk;
}
static MemParamValQueueVtbl g_pq_vtbl = { { pq_qi, ha_addref, ha_release }, pq_id, pq_cnt, pq_get, pq_add };

typedef struct MemParamChanges {
    EmptyParamChangesVtbl *lpVtbl;
    int32_t count;
    MemParamValQueue queues[REQ_VST3_MAX_PQ];
} MemParamChanges;

static int32_t STDMETHODCALLTYPE mpc_cnt(void *self) { return ((MemParamChanges *)self)->count; }
static void *STDMETHODCALLTYPE mpc_get(void *self, int32_t idx) {
    MemParamChanges *pc = (MemParamChanges *)self;
    if (idx < 0 || idx >= pc->count) return NULL;
    return &pc->queues[idx];
}
static void *STDMETHODCALLTYPE mpc_add(void *self, const uint32_t *id, int32_t *idx) {
    MemParamChanges *pc = (MemParamChanges *)self;
    if (!id) return NULL;
    for (int32_t i = 0; i < pc->count; i++) {
        if (pc->queues[i].param_id == *id) {
            if (idx) *idx = i;
            return &pc->queues[i];
        }
    }
    if (pc->count >= REQ_VST3_MAX_PQ) return NULL;
    int32_t i = pc->count++;
    pc->queues[i].lpVtbl = &g_pq_vtbl;
    pc->queues[i].param_id = *id;
    pc->queues[i].count = 0;
    if (idx) *idx = i;
    return &pc->queues[i];
}
static EmptyParamChangesVtbl g_mem_pc_vtbl = { { pc_qi, ha_addref, ha_release }, mpc_cnt, mpc_get, mpc_add };

static void mpc_push_value(MemParamChanges *pc, uint32_t param_id, double value) {
    int32_t qidx = 0;
    MemParamValQueue *q = (MemParamValQueue *)mpc_add(pc, &param_id, &qidx);
    if (q) {
        if (q->count > 0) {
            q->values[q->count - 1] = value;
        } else {
            int32_t pidx = 0;
            pq_add(q, 0, value, &pidx);
        }
    }
}

// IPlugFrame for VST3 GUI resizing
typedef struct PlugFrameVtbl {
    FUnknownVtbl base;
    tresult (STDMETHODCALLTYPE *resizeView)(void *self, IPlugView *view, ViewRect *newSize);
} PlugFrameVtbl;

typedef struct PlugFrameObj {
    PlugFrameVtbl *lpVtbl;
    HWND hwnd;
} PlugFrameObj;

static tresult STDMETHODCALLTYPE pf_qi(void *self, const Vst3TUID iid, void **obj) {
    if (uid_eq(iid, IID_FUnknown) || uid_eq(iid, IID_IPlugFrame)) { *obj = self; return kResultOk; }
    *obj = NULL; return kNoInterface;
}
static tresult STDMETHODCALLTYPE pf_resize(void *self, IPlugView *view, ViewRect *r) {
    PlugFrameObj *f = (PlugFrameObj *)self;
    if (!f->hwnd || !r) return kInvalidArg;
    RECT wr = { 0, 0, r->right - r->left, r->bottom - r->top };
    if (wr.right < 200) wr.right = 800;
    if (wr.bottom < 120) wr.bottom = 540;
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(f->hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
    if (view && view->lpVtbl->onSize) view->lpVtbl->onSize(view, r);
    return kResultOk;
}
static PlugFrameVtbl g_plug_frame_vtbl = { { pf_qi, ha_addref, ha_release }, pf_resize };

// ============================================================================
// Live Plugin Instance Struct & Pool
// ============================================================================

typedef struct ReqMidiMsg {
    uint8_t status;
    uint8_t data1;
    uint8_t data2;
    uint8_t pad;
} ReqMidiMsg;

// Lock-free bounded MPSC ring buffer for audio-thread parameter automation
typedef struct ReqParamSlot {
    volatile LONG seq;
    int32_t       idx;
    uint32_t      param_id;
    float         value;
} ReqParamSlot;

typedef struct ReqParamRing {
    ReqParamSlot  slots[REQ_VST_PARAM_Q_CAP];
    volatile LONG write_pos;
    volatile LONG read_pos;
} ReqParamRing;

static inline LONG float_to_bits(float f) {
    LONG b = 0;
    memcpy(&b, &f, sizeof(b));
    return b;
}

static inline float bits_to_float(LONG b) {
    float f = 0.0f;
    memcpy(&f, &b, sizeof(f));
    return f;
}

static void param_ring_init(ReqParamRing *r) {
    for (int32_t i = 0; i < REQ_VST_PARAM_Q_CAP; i++) {
        r->slots[i].seq = i;
        r->slots[i].idx = 0;
        r->slots[i].param_id = 0;
        r->slots[i].value = 0.0f;
    }
    r->write_pos = 0;
    r->read_pos = 0;
}

static int param_ring_push(ReqParamRing *r, int32_t idx, uint32_t param_id, float value) {
    for (;;) {
        LONG pos = InterlockedCompareExchange(&r->write_pos, 0, 0);
        ReqParamSlot *slot = &r->slots[pos & REQ_VST_PARAM_Q_MASK];
        LONG seq = InterlockedCompareExchange(&slot->seq, 0, 0);
        LONG diff = seq - pos;
        if (diff == 0) {
            if (InterlockedCompareExchange(&r->write_pos, pos + 1, pos) == pos) {
                slot->idx = idx;
                slot->param_id = param_id;
                slot->value = value;
                InterlockedExchange(&slot->seq, pos + 1);
                return 1;
            }
        } else if (diff < 0) {
            return 0;
        }
    }
}

static int param_ring_pop(ReqParamRing *r, int32_t *out_idx, uint32_t *out_id, float *out_val) {
    LONG pos = r->read_pos;
    ReqParamSlot *slot = &r->slots[pos & REQ_VST_PARAM_Q_MASK];
    LONG seq = InterlockedCompareExchange(&slot->seq, 0, 0);
    LONG diff = seq - (pos + 1);
    if (diff == 0) {
        *out_idx = slot->idx;
        *out_id  = slot->param_id;
        *out_val = slot->value;
        r->read_pos = pos + 1;
        InterlockedExchange(&slot->seq, pos + REQ_VST_PARAM_Q_CAP);
        return 1;
    }
    return 0;
}

typedef struct ReqVstInst {
    int              in_use;
    int              is_vst3;
    volatile LONG    status;      // REQ_VST_ST_*
    volatile LONG    want_gui;    // set to 1 to show native GUI on STA thread
    volatile LONG    want_destroy;// set to 1 to terminate STA thread & unload
    volatile LONG    want_state;  // set to 1 to serialize plugin state on STA thread
    volatile LONG    want_param_get;  // set to 1 to query live VST3 param on STA thread
    volatile LONG    want_param_sync; // set to 1 to push dirty VST3 params to IEditController on STA thread
    CRITICAL_SECTION sta_req_cs;
    HANDLE           state_ev;
    uint8_t         *state_buf;
    size_t           state_cap;
    int32_t          state_res;
    HANDLE           param_ev;
    int32_t          param_req_idx;
    float            param_req_res;
    wchar_t          path[1024];
    wchar_t          gui_title[256];
    uint8_t         *init_state;
    size_t           init_state_len;

    CRITICAL_SECTION audio_cs;
    CRITICAL_SECTION midi_cs;
    ReqMidiMsg       midi_q[REQ_VST_MAX_MIDI];
    int32_t          midi_cnt;

    // Parameter discovery cache & lock-free automation staging (populated on STA before READY)
    int32_t          param_count;
    uint32_t         vst3_param_ids[REQ_VST_MAX_PARAMS];
    char             param_names[REQ_VST_MAX_PARAMS][REQ_VST_PARAM_NAME_MAX];
    int32_t          param_name_len[REQ_VST_MAX_PARAMS];
    volatile LONG    param_val_bits[REQ_VST_MAX_PARAMS];
    volatile LONG    param_pending_audio[REQ_VST_MAX_PARAMS];
    volatile LONG    param_overflow_dirty[REQ_VST_MAX_PARAMS];
    volatile LONG    param_pending_ui[REQ_VST_MAX_PARAMS];
    volatile LONG    param_overflow;
    ReqParamRing     param_ring;

    HANDLE           sta_thread;
    DWORD            sta_tid;
    HWND             gui_hwnd;
    HMODULE          mod;

    // VST2 live pointers
    ReqVst2AEffect  *vst2;
    int32_t          num_in;
    int32_t          num_out;
    ReqVst2MidiEvent vst2_ev_pool[REQ_VST_MAX_MIDI];
    ReqVst2Events    vst2_evs;
    ReqVst2TimeInfo  vst2_time;

    // VST3 live pointers
    IPluginFactory  *vst3_factory;
    IComponent      *vst3_comp;
    IAudioProcessor *vst3_proc;
    IEditController *vst3_ctrl;
    int              vst3_ctrl_separate;
    CompHandlerObj   vst3_comp_handler;
    IPlugView       *vst3_view;
    PlugFrameObj     vst3_frame;
    MemEventList     vst3_evlist;
    MemParamChanges  vst3_in_pc;
    uint8_t          vst3_cc_mapped[130];
    uint32_t         vst3_cc_param_id[130];
    int32_t          vst3_out_buses;
    int32_t          vst3_out_ch[8];
    AudioBusBuffers  vst3_out_bus_bufs[8];
    int32_t          vst3_in_buses;
    AudioBusBuffers  vst3_in_bus_bufs[4];
    double           sample_pos;

    // Scratch channel buffers
    float           *in_ch[REQ_VST_MAX_CH];
    float           *out_ch[REQ_VST_MAX_CH];
    int32_t          alloc_ch;
} ReqVstInst;

static tresult STDMETHODCALLTYPE ch_pe(void *self, uint32_t id, double v) {
    CompHandlerObj *ch = (CompHandlerObj *)self;
    ReqVstInst *inst = ch ? ch->inst : NULL;
    if (inst && inst->in_use && InterlockedCompareExchange(&inst->status, 0, 0) == REQ_VST_ST_READY) {
        if (!isfinite(v)) return kResultOk;
        if (v < 0.0) v = 0.0;
        if (v > 1.0) v = 1.0;
        float fv = (float)v;
        int32_t found_idx = -1;
        for (int32_t i = 0; i < inst->param_count; i++) {
            if (inst->vst3_param_ids[i] == id) {
                found_idx = i;
                InterlockedExchange(&inst->param_val_bits[i], float_to_bits(fv));
                break;
            }
        }
        if (found_idx >= 0) {
            InterlockedIncrement(&inst->param_pending_audio[found_idx]);
            if (!param_ring_push(&inst->param_ring, found_idx, id, fv)) {
                InterlockedExchange(&inst->param_overflow_dirty[found_idx], 1);
                InterlockedExchange(&inst->param_overflow, 1);
                InterlockedDecrement(&inst->param_pending_audio[found_idx]);
            }
        } else {
            param_ring_push(&inst->param_ring, -1, id, fv);
        }
    }
    return kResultOk;
}

static int32_t utf16_to_utf8_buf(const uint16_t *src, size_t max_u16, char *dst, size_t dst_cap) {
    if (!src || !dst || dst_cap == 0) return 0;
    size_t u16_len = 0;
    while (u16_len < max_u16 && src[u16_len] != 0) u16_len++;
    if (u16_len == 0) {
        dst[0] = '\0';
        return 0;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, (const wchar_t *)src, (int)u16_len, dst, (int)(dst_cap - 1), NULL, NULL);
    if (n <= 0) {
        dst[0] = '\0';
        return 0;
    }
    dst[n] = '\0';
    return (int32_t)n;
}

static int32_t vst2_str_to_utf8_buf(const char *src, char *dst, size_t dst_cap) {
    if (!src || !dst || dst_cap == 0) return 0;
    size_t len = strlen(src);
    if (len == 0) {
        dst[0] = '\0';
        return 0;
    }
    int pure_ascii = 1;
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)src[i] >= 0x80u) { pure_ascii = 0; break; }
    }
    if (pure_ascii) {
        size_t n = len < (dst_cap - 1) ? len : (dst_cap - 1);
        memcpy(dst, src, n);
        dst[n] = '\0';
        return (int32_t)n;
    }
    wchar_t wtmp[256];
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, (int)len, wtmp, 255);
    if (wn > 0) {
        size_t n = len < (dst_cap - 1) ? len : (dst_cap - 1);
        if (n < len) {
            while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) n--;
        }
        memcpy(dst, src, n);
        dst[n] = '\0';
        return (int32_t)n;
    }
    wn = MultiByteToWideChar(CP_ACP, 0, src, (int)len, wtmp, 255);
    if (wn <= 0) {
        dst[0] = '\0';
        return 0;
    }
    int un = WideCharToMultiByte(CP_UTF8, 0, wtmp, wn, dst, (int)(dst_cap - 1), NULL, NULL);
    if (un <= 0) {
        dst[0] = '\0';
        return 0;
    }
    dst[un] = '\0';
    return (int32_t)un;
}

static ReqVstInst g_vsts[REQ_MAX_VSTS];
static CRITICAL_SECTION g_pool_cs;
static volatile LONG g_pool_init = 0;

static void ensure_pool_init(void) {
    if (InterlockedCompareExchange(&g_pool_init, 1, 0) == 0) {
        InitializeCriticalSection(&g_pool_cs);
        memset(g_vsts, 0, sizeof(g_vsts));
    }
}

static void alloc_inst_buffers(ReqVstInst *inst, int32_t ch_cnt) {
    if (ch_cnt < 2) ch_cnt = 2;
    if (ch_cnt > REQ_VST_MAX_CH) ch_cnt = REQ_VST_MAX_CH;
    for (int32_t i = 0; i < ch_cnt; i++) {
        inst->in_ch[i]  = (float *)calloc(REQ_VST_MAX_BLK, sizeof(float));
        inst->out_ch[i] = (float *)calloc(REQ_VST_MAX_BLK, sizeof(float));
    }
    inst->alloc_ch = ch_cnt;
}

static void free_inst_buffers(ReqVstInst *inst) {
    for (int32_t i = 0; i < inst->alloc_ch; i++) {
        free(inst->in_ch[i]);  inst->in_ch[i] = NULL;
        free(inst->out_ch[i]); inst->out_ch[i] = NULL;
    }
    inst->alloc_ch = 0;
}

// Resolve a plugin path (handles .vst3 bundle folders AND searches standard VST2/VST3 dirs if path missing!)
static int resolve_plugin_path_w(const wchar_t *in_path, wchar_t *out_dll, int *out_is_vst3) {
    *out_is_vst3 = 0;
    if (!in_path || in_path[0] == L'\0') return 0;

    wchar_t cand[1024];
    wcscpy_s(cand, 1024, in_path);
    for (size_t i = 0; cand[i]; i++) if (cand[i] == L'/') cand[i] = L'\\';

    DWORD attr = GetFileAttributesW(cand);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        // Extract basename and search standard Windows VST directories!
        const wchar_t *base = wcsrchr(cand, L'\\');
        base = base ? (base + 1) : cand;
        static const wchar_t *dirs[] = {
            L"C:\\Program Files\\VstPlugins\\",
            L"C:\\Program Files\\Common Files\\VST2\\",
            L"C:\\Program Files\\Common Files\\VST3\\",
            L"C:\\Program Files\\Steinberg\\VstPlugins\\",
        };
        int found = 0;
        for (size_t d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
            wchar_t try_p[1024];
            wcscpy_s(try_p, 1024, dirs[d]);
            wcscat_s(try_p, 1024, base);
            DWORD a2 = GetFileAttributesW(try_p);
            if (a2 != INVALID_FILE_ATTRIBUTES) {
                wcscpy_s(cand, 1024, try_p);
                attr = a2;
                found = 1;
                break;
            }
        }
        if (!found) return 0;
    }

    size_t n = wcslen(cand);
    int ends_vst3 = (n >= 5 && _wcsicmp(cand + n - 5, L".vst3") == 0);
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        // VST3 bundle directory: Foo.vst3\Contents\x86_64-win\Foo.vst3 (or first *.vst3 inside x86_64-win)
        wchar_t win_dir[1024];
        wcscpy_s(win_dir, 1024, cand);
        wcscat_s(win_dir, 1024, L"\\Contents\\x86_64-win\\*.vst3");
        WIN32_FIND_DATAW fd;
        HANDLE hf = FindFirstFileW(win_dir, &fd);
        if (hf != INVALID_HANDLE_VALUE) {
            FindClose(hf);
            wcscpy_s(out_dll, 1024, cand);
            wcscat_s(out_dll, 1024, L"\\Contents\\x86_64-win\\");
            wcscat_s(out_dll, 1024, fd.cFileName);
            *out_is_vst3 = 1;
            return 1;
        }
        return 0;
    }

    wcscpy_s(out_dll, 1024, cand);
    *out_is_vst3 = ends_vst3 ? 1 : 0;
    return 1;
}

// ============================================================================
// VST2 Host Callback & STA Thread Lifecycle
// ============================================================================

static intptr_t req_vst2_cb(void *effect_raw, int32_t opcode, int32_t index, intptr_t value, void *ptr, float opt) {
    (void)opt;
    ReqVst2AEffect *fx = (ReqVst2AEffect *)effect_raw;
    ReqVstInst *inst = (fx && fx->user) ? (ReqVstInst *)fx->user : NULL;

    switch (opcode) {
        case 1: return 2400; // audioMasterVersion
        case 3: return fx ? fx->unique_id : 0;
        case 7: // audioMasterGetTime
            if (inst) return (intptr_t)&inst->vst2_time;
            return 0;
        case 8: return 1; // audioMasterProcessEvents
        case 15: // audioMasterSizeWindow
            if (inst && inst->gui_hwnd && index > 50 && value > 50) {
                RECT wr = { 0, 0, index, (LONG)value };
                AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
                SetWindowPos(inst->gui_hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
                return 1;
            }
            return 0;
        case 16: return 44100; // audioMasterGetSampleRate
        case 17: return 512;   // audioMasterGetBlockSize
        case 23: return 2;     // audioMasterGetCurrentProcessLevel (realtime)
        case 32: if (ptr) { memcpy(ptr, "RequiemDAW", 11); return 1; } return 0;
        case 33: if (ptr) { memcpy(ptr, "RequiemDAW", 11); return 1; } return 0;
        case 34: return 200;
        case 37: // audioMasterCanDo
            if (ptr) {
                const char *s = (const char *)ptr;
                if (strcmp(s, "sendVstEvents") == 0 || strcmp(s, "sendVstMidiEvent") == 0 ||
                    strcmp(s, "sendVstTimeInfo") == 0 || strcmp(s, "sizeWindow") == 0 ||
                    strcmp(s, "receiveVstEvents") == 0 || strcmp(s, "receiveVstMidiEvent") == 0 ||
                    strcmp(s, "supplyIdle") == 0) return 1;
            }
            return 0;
        case 38: return 1; // kVstLangEnglish
        default: return 0;
    }
}

static LRESULT CALLBACK req_live_vst_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ReqVstInst *inst = (ReqVstInst *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_TIMER && wp == 1 && inst) {
        if (inst->vst2 && inst->vst2->dispatcher) {
            inst->vst2->dispatcher(inst->vst2, 19, 0, 0, NULL, 0.0f); // effEditIdle
        }
        return 0;
    }
    if (msg == WM_CLOSE) {
        if (inst) {
            KillTimer(hwnd, 1);
            if (!inst->is_vst3 && inst->vst2 && inst->vst2->dispatcher) {
                inst->vst2->dispatcher(inst->vst2, 15, 0, 0, NULL, 0.0f); // effEditClose
            } else if (inst->is_vst3 && inst->vst3_view) {
                if (inst->vst3_view->lpVtbl->removed) inst->vst3_view->lpVtbl->removed(inst->vst3_view);
                inst->vst3_view->lpVtbl->base.release(inst->vst3_view);
                inst->vst3_view = NULL;
            }
            inst->gui_hwnd = NULL;
        }
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void open_gui_on_sta(ReqVstInst *inst) {
    if (inst->gui_hwnd) {
        ShowWindow(inst->gui_hwnd, SW_RESTORE);
        SetForegroundWindow(inst->gui_hwnd);
        return;
    }

    static volatile LONG cls_reg = 0;
    if (InterlockedCompareExchange(&cls_reg, 1, 0) == 0) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = req_live_vst_wnd_proc;
        wc.hInstance     = GetModuleHandleW(NULL);
        wc.lpszClassName = L"RequiemLiveVstGuiClass";
        wc.hCursor       = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        RegisterClassW(&wc);
    }

    int w = 900, h = 600;
    if (!inst->is_vst3 && inst->vst2 && inst->vst2->dispatcher) {
        ReqVst2Rect *rc = NULL;
        inst->vst2->dispatcher(inst->vst2, 13, 0, 0, &rc, 0.0f); // effEditGetRect
        if (rc && (rc->right - rc->left) > 80 && (rc->bottom - rc->top) > 60) {
            w = rc->right - rc->left;
            h = rc->bottom - rc->top;
        }
    } else if (inst->is_vst3 && inst->vst3_ctrl && inst->vst3_ctrl->lpVtbl->createView) {
        inst->vst3_view = inst->vst3_ctrl->lpVtbl->createView(inst->vst3_ctrl, "editor");
        if (!inst->vst3_view) return;
        ViewRect vr = { 0, 0, 900, 600 };
        if (inst->vst3_view->lpVtbl->getSize && inst->vst3_view->lpVtbl->getSize(inst->vst3_view, &vr) == kResultOk) {
            if ((vr.right - vr.left) > 80 && (vr.bottom - vr.top) > 60) {
                w = vr.right - vr.left;
                h = vr.bottom - vr.top;
            }
        }
    } else {
        return;
    }

    RECT wr = { 0, 0, w, h };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(
        0, L"RequiemLiveVstGuiClass", inst->gui_title[0] ? inst->gui_title : L"Requiem VST",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, GetModuleHandleW(NULL), NULL
    );
    if (!hwnd) return;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)inst);
    inst->gui_hwnd = hwnd;

    if (!inst->is_vst3 && inst->vst2 && inst->vst2->dispatcher) {
        inst->vst2->dispatcher(inst->vst2, 14, 0, 0, hwnd, 0.0f); // effEditOpen
        SetTimer(hwnd, 1, 30, NULL);
    } else if (inst->is_vst3 && inst->vst3_view) {
        inst->vst3_frame.lpVtbl = &g_plug_frame_vtbl;
        inst->vst3_frame.hwnd = hwnd;
        if (inst->vst3_view->lpVtbl->setFrame) inst->vst3_view->lpVtbl->setFrame(inst->vst3_view, &inst->vst3_frame);
        if (inst->vst3_view->lpVtbl->attached) inst->vst3_view->lpVtbl->attached(inst->vst3_view, hwnd, "HWND");
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
}

static int init_vst2_on_sta(ReqVstInst *inst, const wchar_t *dll_path) {
    HMODULE mod = LoadLibraryW(dll_path);
    if (!mod) return 0;
    req_vst2_entry_t entry = (req_vst2_entry_t)(void *)GetProcAddress(mod, "VSTPluginMain");
    if (!entry) entry = (req_vst2_entry_t)(void *)GetProcAddress(mod, "main");
    if (!entry) { FreeLibrary(mod); return 0; }

    ReqVst2AEffect *fx = entry(req_vst2_cb);
    if (!fx || !fx->dispatcher || !fx->process_replacing) {
        FreeLibrary(mod);
        return 0;
    }
    fx->user = inst;
    inst->mod = mod;
    inst->vst2 = fx;
    inst->num_in  = fx->num_inputs > 0 ? fx->num_inputs : 0;
    inst->num_out = fx->num_outputs > 0 ? fx->num_outputs : 2;
    int32_t max_ch = inst->num_in > inst->num_out ? inst->num_in : inst->num_out;
    alloc_inst_buffers(inst, max_ch);

    fx->dispatcher(fx, 0, 0, 0, NULL, 0.0f);           // effOpen
    fx->dispatcher(fx, 10, 0, 0, NULL, 44100.0f);      // effSetSampleRate
    fx->dispatcher(fx, 11, 0, 512, NULL, 0.0f);        // effSetBlockSize
    if (inst->init_state && inst->init_state_len > 0) {
        fx->dispatcher(fx, 24, 0, (intptr_t)inst->init_state_len, inst->init_state, 0.0f); // effSetChunk (bank)
    }
    fx->dispatcher(fx, 12, 0, 1, NULL, 0.0f);          // effMainsChanged(on)
    fx->dispatcher(fx, 71, 0, 0, NULL, 0.0f);          // effStartProcess

    // Cache VST2 parameter names & initial values on STA thread before READY
    inst->param_count = 0;
    {
        int32_t raw_cnt = fx->num_params;
        if (raw_cnt < 0) raw_cnt = 0;
        if (raw_cnt > REQ_VST_MAX_PARAMS) raw_cnt = REQ_VST_MAX_PARAMS;
        for (int32_t i = 0; i < raw_cnt; i++) {
            char raw_name[256];
            memset(raw_name, 0, sizeof(raw_name));
            fx->dispatcher(fx, 8, i, 0, raw_name, 0.0f); // effGetParamName
            raw_name[sizeof(raw_name) - 1] = '\0';
            int32_t nlen = vst2_str_to_utf8_buf(raw_name, inst->param_names[i], REQ_VST_PARAM_NAME_MAX);
            if (nlen <= 0) {
                nlen = snprintf(inst->param_names[i], REQ_VST_PARAM_NAME_MAX, "Param %d", i + 1);
            }
            inst->param_name_len[i] = nlen > 0 ? nlen : 0;
            float fv = fx->get_param ? fx->get_param(fx, i) : 0.0f;
            if (!isfinite(fv)) fv = 0.0f;
            if (fv < 0.0f) fv = 0.0f;
            if (fv > 1.0f) fv = 1.0f;
            inst->param_val_bits[i] = float_to_bits(fv);
        }
        inst->param_count = raw_cnt;
    }
    return 1;
}

static int init_vst3_on_sta(ReqVstInst *inst, const wchar_t *dll_path) {
    HMODULE mod = LoadLibraryW(dll_path);
    if (!mod) return 0;
    typedef int (WINAPI *init_dll_fn)(void);
    typedef IPluginFactory *(WINAPI *get_factory_fn)(void);
    init_dll_fn init_fn = (init_dll_fn)(void *)GetProcAddress(mod, "InitDll");
    if (init_fn) init_fn();
    get_factory_fn gf = (get_factory_fn)(void *)GetProcAddress(mod, "GetPluginFactory");
    if (!gf) { FreeLibrary(mod); return 0; }

    IPluginFactory *fac = gf();
    if (!fac) { FreeLibrary(mod); return 0; }
    int32_t ncls = fac->lpVtbl->countClasses(fac);
    Vst3TUID audio_cid;
    int found = 0;
    for (int32_t i = 0; i < ncls; i++) {
        PClassInfo ci;
        memset(&ci, 0, sizeof(ci));
        if (fac->lpVtbl->getClassInfo(fac, i, &ci) == kResultOk) {
            if (strcmp(ci.category, "Audio Module Class") == 0) {
                memcpy(audio_cid, ci.cid, 16);
                found = 1;
                break;
            }
        }
    }
    if (!found) {
        fac->lpVtbl->base.release(fac);
        FreeLibrary(mod);
        return 0;
    }

    IComponent *comp = NULL;
    if (fac->lpVtbl->createInstance(fac, (const char *)audio_cid, (const char *)IID_IComponent, (void **)&comp) != kResultOk || !comp) {
        fac->lpVtbl->base.release(fac);
        FreeLibrary(mod);
        return 0;
    }
    if (comp->lpVtbl->initialize(comp, (FUnknown *)&g_host_app) != kResultOk) {
        comp->lpVtbl->base.release(comp);
        fac->lpVtbl->base.release(fac);
        FreeLibrary(mod);
        return 0;
    }

    IAudioProcessor *proc = NULL;
    if (comp->lpVtbl->base.queryInterface(comp, IID_IAudioProcessor, (void **)&proc) != kResultOk || !proc) {
        comp->lpVtbl->terminate(comp);
        comp->lpVtbl->base.release(comp);
        fac->lpVtbl->base.release(fac);
        FreeLibrary(mod);
        return 0;
    }

    // Query or instantiate IEditController
    IEditController *ctrl = NULL;
    int sep_ctrl = 0;
    if (comp->lpVtbl->base.queryInterface(comp, IID_IEditController, (void **)&ctrl) != kResultOk || !ctrl) {
        Vst3TUID ctrl_cid;
        memset(ctrl_cid, 0, 16);
        if (comp->lpVtbl->getControllerClassId(comp, ctrl_cid) == kResultOk) {
            if (fac->lpVtbl->createInstance(fac, (const char *)ctrl_cid, (const char *)IID_IEditController, (void **)&ctrl) == kResultOk && ctrl) {
                ctrl->lpVtbl->initialize(ctrl, (FUnknown *)&g_host_app);
                sep_ctrl = 1;
            }
        }
    }
    inst->vst3_comp_handler.lpVtbl = &g_comp_handler_vtbl;
    inst->vst3_comp_handler.inst = inst;
    if (ctrl) {
        ctrl->lpVtbl->setComponentHandler(ctrl, &inst->vst3_comp_handler);
        if (sep_ctrl) {
            IConnectionPoint *cp_c = NULL, *cp_e = NULL;
            if (comp->lpVtbl->base.queryInterface(comp, IID_IConnPoint, (void **)&cp_c) == kResultOk &&
                ctrl->lpVtbl->base.queryInterface(ctrl, IID_IConnPoint, (void **)&cp_e) == kResultOk && cp_c && cp_e) {
                cp_c->lpVtbl->connect(cp_c, cp_e);
                cp_e->lpVtbl->connect(cp_e, cp_c);
            }
            if (cp_c) cp_c->lpVtbl->base.release(cp_c);
            if (cp_e) cp_e->lpVtbl->base.release(cp_e);
        }
    }

    // Activate event input buses, audio input buses, and audio output buses
    int32_t ev_ins = comp->lpVtbl->getBusCount(comp, 1, 0);
    for (int32_t i = 0; i < ev_ins; i++) comp->lpVtbl->activateBus(comp, 1, 0, i, 1);

    int32_t aud_ins = comp->lpVtbl->getBusCount(comp, 0, 0);
    if (aud_ins > 4) aud_ins = 4;
    uint64_t in_arrs[4];
    int32_t in_ch_cnt[4];
    int32_t total_in_ch = 0;
    for (int32_t i = 0; i < aud_ins; i++) {
        BusInfo bi;
        memset(&bi, 0, sizeof(bi));
        int32_t ch = 2;
        if (comp->lpVtbl->getBusInfo(comp, 0, 0, i, &bi) == kResultOk && bi.channelCount > 0) ch = bi.channelCount;
        in_ch_cnt[i] = ch;
        in_arrs[i] = (ch == 1) ? 0x4ULL : 0x3ULL;
        total_in_ch += ch;
        comp->lpVtbl->activateBus(comp, 0, 0, i, i == 0 ? 1 : 0);
    }

    int32_t aud_outs = comp->lpVtbl->getBusCount(comp, 0, 1);
    if (aud_outs > 8) aud_outs = 8;
    int32_t total_ch = 0;
    for (int32_t i = 0; i < aud_outs; i++) {
        BusInfo bi;
        memset(&bi, 0, sizeof(bi));
        int32_t ch = 2;
        if (comp->lpVtbl->getBusInfo(comp, 0, 1, i, &bi) == kResultOk && bi.channelCount > 0) ch = bi.channelCount;
        inst->vst3_out_ch[i] = ch;
        total_ch += ch;
        comp->lpVtbl->activateBus(comp, 0, 1, i, i == 0 ? 1 : 0);
    }
    inst->vst3_out_buses = aud_outs;
    inst->vst3_in_buses = aud_ins;
    int32_t need_ch = total_ch > total_in_ch ? total_ch : total_in_ch;
    alloc_inst_buffers(inst, need_ch > 2 ? need_ch : 2);

    // Wire AudioBusBuffers pointers strictly within inst->alloc_ch (<= REQ_VST_MAX_CH)
    int32_t in_off = 0;
    for (int32_t i = 0; i < aud_ins; i++) {
        int32_t ch = in_ch_cnt[i];
        if (ch > inst->alloc_ch) ch = inst->alloc_ch;
        if (in_off + ch > inst->alloc_ch) in_off = 0;
        inst->vst3_in_bus_bufs[i].numChannels = ch;
        inst->vst3_in_bus_bufs[i].silenceFlags = ~0ULL;
        inst->vst3_in_bus_bufs[i].channelBuffers32 = &inst->in_ch[in_off];
        in_off += ch;
        if (in_off >= inst->alloc_ch) in_off = 0;
    }
    int32_t ch_off = 0;
    for (int32_t i = 0; i < aud_outs; i++) {
        int32_t ch = inst->vst3_out_ch[i];
        if (ch > inst->alloc_ch) ch = inst->alloc_ch;
        if (ch_off + ch > inst->alloc_ch) ch_off = 0;
        inst->vst3_out_ch[i] = ch;
        inst->vst3_out_bus_bufs[i].numChannels = ch;
        inst->vst3_out_bus_bufs[i].silenceFlags = 0;
        inst->vst3_out_bus_bufs[i].channelBuffers32 = &inst->out_ch[ch_off];
        ch_off += ch;
        if (ch_off >= inst->alloc_ch) ch_off = 0;
    }

    // Configure stereo bus arrangements before setupProcessing (required by JUCE & Steinberg VST3 plugins!)
    uint64_t out_arrs[8];
    for (int32_t i = 0; i < aud_outs; i++) {
        out_arrs[i] = (inst->vst3_out_ch[i] == 1) ? 0x4ULL : 0x3ULL; // kMono / kStereo
    }
    if ((aud_ins > 0 || aud_outs > 0) && proc->lpVtbl->setBusArrangements) {
        proc->lpVtbl->setBusArrangements(proc, aud_ins > 0 ? in_arrs : NULL, aud_ins, aud_outs > 0 ? out_arrs : NULL, aud_outs);
    }

    ProcessSetup setup;
    setup.processMode = 0;        // kRealtime
    setup.symbolicSampleSize = 0; // kSample32
    setup.maxSamplesPerBlock = 512;
    setup.sampleRate = 44100.0;
    proc->lpVtbl->setupProcessing(proc, &setup);

    // Restore state if provided
    if (inst->init_state && inst->init_state_len > 0) {
        MemBStream bs = { &g_mem_bstream_vtbl, inst->init_state, inst->init_state_len, inst->init_state_len, 0 };
        comp->lpVtbl->setState(comp, &bs);
        if (ctrl) {
            bs.pos = 0;
            ctrl->lpVtbl->setComponentState(ctrl, &bs);
        }
    }

    comp->lpVtbl->setActive(comp, 1);
    proc->lpVtbl->setProcessing(proc, 1);

    inst->mod = mod;
    inst->vst3_factory = fac;
    inst->vst3_comp = comp;
    inst->vst3_proc = proc;
    inst->vst3_ctrl = ctrl;
    inst->vst3_ctrl_separate = sep_ctrl;
    inst->vst3_evlist.lpVtbl = &g_event_list_vtbl;
    inst->vst3_evlist.count = 0;
    inst->vst3_in_pc.lpVtbl = &g_mem_pc_vtbl;
    inst->vst3_in_pc.count = 0;
    memset(inst->vst3_cc_mapped, 0, sizeof(inst->vst3_cc_mapped));
    memset(inst->vst3_cc_param_id, 0, sizeof(inst->vst3_cc_param_id));
    {
        IMidiMapping *mm = NULL;
        if (ctrl && ctrl->lpVtbl->base.queryInterface(ctrl, IID_IMidiMapping, (void **)&mm) == kResultOk && mm) {
            for (int16_t cc = 0; cc < 130; cc++) {
                uint32_t pid = 0;
                if (mm->lpVtbl->getMidiControllerAssignment(mm, 0, 0, cc, &pid) == kResultOk) {
                    inst->vst3_cc_mapped[cc] = 1;
                    inst->vst3_cc_param_id[cc] = pid;
                }
            }
            mm->lpVtbl->base.release(mm);
        } else if (comp->lpVtbl->base.queryInterface(comp, IID_IMidiMapping, (void **)&mm) == kResultOk && mm) {
            for (int16_t cc = 0; cc < 130; cc++) {
                uint32_t pid = 0;
                if (mm->lpVtbl->getMidiControllerAssignment(mm, 0, 0, cc, &pid) == kResultOk) {
                    inst->vst3_cc_mapped[cc] = 1;
                    inst->vst3_cc_param_id[cc] = pid;
                }
            }
            mm->lpVtbl->base.release(mm);
        }
    }

    // Cache VST3 ParamIDs, UTF-8 names & initial normalized values on STA thread before READY
    inst->param_count = 0;
    if (ctrl && ctrl->lpVtbl->getParameterCount && ctrl->lpVtbl->getParameterInfo) {
        int32_t raw_cnt = ctrl->lpVtbl->getParameterCount(ctrl);
        if (raw_cnt < 0) raw_cnt = 0;
        if (raw_cnt > REQ_VST_MAX_PARAMS) raw_cnt = REQ_VST_MAX_PARAMS;
        for (int32_t i = 0; i < raw_cnt; i++) {
            Vst3ParameterInfo pinfo;
            memset(&pinfo, 0, sizeof(pinfo));
            if (ctrl->lpVtbl->getParameterInfo(ctrl, i, &pinfo) == kResultOk) {
                inst->vst3_param_ids[i] = pinfo.id;
                int32_t nlen = utf16_to_utf8_buf(pinfo.title, 128, inst->param_names[i], REQ_VST_PARAM_NAME_MAX);
                if (nlen <= 0) {
                    nlen = utf16_to_utf8_buf(pinfo.shortTitle, 128, inst->param_names[i], REQ_VST_PARAM_NAME_MAX);
                }
                if (nlen <= 0) {
                    nlen = snprintf(inst->param_names[i], REQ_VST_PARAM_NAME_MAX, "Param %d", i + 1);
                }
                inst->param_name_len[i] = nlen > 0 ? nlen : 0;
                double dv = pinfo.defaultNormalizedValue;
                if (ctrl->lpVtbl->getParamNormalized) {
                    dv = ctrl->lpVtbl->getParamNormalized(ctrl, pinfo.id);
                }
                if (!isfinite(dv)) dv = 0.0;
                if (dv < 0.0) dv = 0.0;
                if (dv > 1.0) dv = 1.0;
                inst->param_val_bits[i] = float_to_bits((float)dv);
            } else {
                inst->vst3_param_ids[i] = (uint32_t)i;
                int32_t nlen = snprintf(inst->param_names[i], REQ_VST_PARAM_NAME_MAX, "Param %d", i + 1);
                inst->param_name_len[i] = nlen > 0 ? nlen : 0;
                inst->param_val_bits[i] = float_to_bits(0.0f);
            }
        }
        inst->param_count = raw_cnt;
    }
    return 1;
}

static void sync_vst3_params_on_sta(ReqVstInst *inst) {
    if (!inst->is_vst3 || !inst->vst3_ctrl || !inst->vst3_ctrl->lpVtbl->setParamNormalized) return;
    if (InterlockedExchange(&inst->want_param_sync, 0) == 0) return;
    int32_t cnt = inst->param_count;
    for (int32_t i = 0; i < cnt; i++) {
        if (InterlockedExchange(&inst->param_pending_ui[i], 0) != 0) {
            float fv = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[i], 0, 0));
            if (!isfinite(fv)) fv = 0.0f;
            if (fv < 0.0f) fv = 0.0f;
            if (fv > 1.0f) fv = 1.0f;
            inst->vst3_ctrl->lpVtbl->setParamNormalized(inst->vst3_ctrl, inst->vst3_param_ids[i], (double)fv);
        }
    }
}

static DWORD WINAPI req_vst_sta_worker(LPVOID raw) {
    ReqVstInst *inst = (ReqVstInst *)raw;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    inst->sta_tid = GetCurrentThreadId();

    wchar_t dll_path[1024];
    int is_vst3 = 0;
    int ok = 0;
    if (resolve_plugin_path_w(inst->path, dll_path, &is_vst3)) {
        inst->is_vst3 = is_vst3;
        EnterCriticalSection(&inst->audio_cs);
        ok = is_vst3 ? init_vst3_on_sta(inst, dll_path) : init_vst2_on_sta(inst, dll_path);
        LeaveCriticalSection(&inst->audio_cs);
    }

    if (!ok) {
        InterlockedExchange(&inst->status, REQ_VST_ST_ERROR);
        CoUninitialize();
        return 1;
    }

    InterlockedExchange(&inst->status, REQ_VST_ST_READY);

    // STA message loop: handles live native GUI open/pump/close, param sync/query, state serialization & clean shutdown
    while (InterlockedCompareExchange(&inst->want_destroy, 0, 0) == 0) {
        if (InterlockedExchange(&inst->want_gui, 0) != 0) {
            open_gui_on_sta(inst);
        }
        sync_vst3_params_on_sta(inst);
        if (InterlockedExchange(&inst->want_param_get, 0) != 0) {
            int32_t pidx = inst->param_req_idx;
            float res = 0.0f;
            if (pidx >= 0 && pidx < inst->param_count) {
                res = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[pidx], 0, 0));
                if (inst->is_vst3 && inst->vst3_ctrl && inst->vst3_ctrl->lpVtbl->getParamNormalized) {
                    double dv = inst->vst3_ctrl->lpVtbl->getParamNormalized(inst->vst3_ctrl, inst->vst3_param_ids[pidx]);
                    if (isfinite(dv)) {
                        if (dv < 0.0) dv = 0.0;
                        if (dv > 1.0) dv = 1.0;
                        res = (float)dv;
                        InterlockedExchange(&inst->param_val_bits[pidx], float_to_bits(res));
                    }
                }
            }
            inst->param_req_res = res;
            if (inst->param_ev) SetEvent(inst->param_ev);
        }
        if (InterlockedExchange(&inst->want_state, 0) != 0) {
            int32_t written = 0;
            uint8_t *dst = inst->state_buf;
            size_t cap = inst->state_cap;
            if (dst && cap > 0) {
                if (inst->is_vst3 && inst->vst3_comp) {
                    MemBStream bs = { &g_mem_bstream_vtbl, NULL, 0, 0, 0 };
                    if (inst->vst3_comp->lpVtbl->getState(inst->vst3_comp, &bs) == kResultOk && bs.data && bs.len > 0) {
                        if (bs.len <= cap) {
                            memcpy(dst, bs.data, bs.len);
                            written = (int32_t)bs.len;
                        } else {
                            written = -1; // Refuse silent truncation (would corrupt saved preset!)
                        }
                    }
                    if (bs.data) free(bs.data);
                } else if (!inst->is_vst3 && inst->vst2 && inst->vst2->dispatcher) {
                    void *chunk_ptr = NULL;
                    intptr_t sz = inst->vst2->dispatcher(inst->vst2, 23, 0, 0, &chunk_ptr, 0.0f);
                    if (sz <= 0 || !chunk_ptr) {
                        chunk_ptr = NULL;
                        sz = inst->vst2->dispatcher(inst->vst2, 23, 1, 0, &chunk_ptr, 0.0f);
                    }
                    if (sz > 0 && chunk_ptr) {
                        if ((size_t)sz <= cap) {
                            memcpy(dst, chunk_ptr, (size_t)sz);
                            written = (int32_t)sz;
                        } else {
                            written = -1;
                        }
                    }
                }
            }
            inst->state_res = written;
            if (inst->state_ev) SetEvent(inst->state_ev);
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 25, QS_ALLINPUT);
    }

    // Tear down cleanly on STA thread
    if (inst->gui_hwnd) {
        SendMessageW(inst->gui_hwnd, WM_CLOSE, 0, 0);
    }
    EnterCriticalSection(&inst->audio_cs);
    if (!inst->is_vst3 && inst->vst2) {
        if (inst->vst2->dispatcher) {
            inst->vst2->dispatcher(inst->vst2, 72, 0, 0, NULL, 0.0f); // effStopProcess
            inst->vst2->dispatcher(inst->vst2, 12, 0, 0, NULL, 0.0f); // effMainsChanged(off)
            inst->vst2->dispatcher(inst->vst2, 1, 0, 0, NULL, 0.0f);  // effClose
        }
        inst->vst2 = NULL;
    } else if (inst->is_vst3) {
        if (inst->vst3_proc) {
            inst->vst3_proc->lpVtbl->setProcessing(inst->vst3_proc, 0);
            inst->vst3_proc->lpVtbl->base.release(inst->vst3_proc);
            inst->vst3_proc = NULL;
        }
        if (inst->vst3_ctrl) {
            if (inst->vst3_ctrl_separate) inst->vst3_ctrl->lpVtbl->terminate(inst->vst3_ctrl);
            inst->vst3_ctrl->lpVtbl->base.release(inst->vst3_ctrl);
            inst->vst3_ctrl = NULL;
        }
        if (inst->vst3_comp) {
            inst->vst3_comp->lpVtbl->setActive(inst->vst3_comp, 0);
            inst->vst3_comp->lpVtbl->terminate(inst->vst3_comp);
            inst->vst3_comp->lpVtbl->base.release(inst->vst3_comp);
            inst->vst3_comp = NULL;
        }
        if (inst->vst3_factory) {
            inst->vst3_factory->lpVtbl->base.release(inst->vst3_factory);
            inst->vst3_factory = NULL;
        }
    }
    free_inst_buffers(inst);
    if (inst->mod) { FreeLibrary(inst->mod); inst->mod = NULL; }
    LeaveCriticalSection(&inst->audio_cs);

    if (inst->init_state) { free(inst->init_state); inst->init_state = NULL; }
    InterlockedExchange(&inst->status, REQ_VST_ST_NONE);
    if (inst->state_ev) SetEvent(inst->state_ev);
    if (inst->param_ev) SetEvent(inst->param_ev);
    CoUninitialize();
    return 0;
}

// ============================================================================
// Public FFI API Called from Blood (requiem_native)
// ============================================================================

int32_t req_vst_create(const uint8_t *path_utf8, size_t path_len, const uint8_t *state, size_t state_len) {
    ensure_pool_init();
    if (!path_utf8 || path_len == 0) return 0;

    EnterCriticalSection(&g_pool_cs);
    int slot = -1;
    for (int i = 0; i < REQ_MAX_VSTS; i++) {
        if (!g_vsts[i].in_use) { slot = i; break; }
    }
    if (slot < 0) {
        LeaveCriticalSection(&g_pool_cs);
        return 0;
    }
    ReqVstInst *inst = &g_vsts[slot];
    memset(inst, 0, sizeof(ReqVstInst));
    param_ring_init(&inst->param_ring);
    inst->in_use = 1;
    InterlockedExchange(&inst->status, REQ_VST_ST_LOADING);
    InitializeCriticalSection(&inst->audio_cs);
    InitializeCriticalSection(&inst->midi_cs);
    InitializeCriticalSection(&inst->sta_req_cs);
    inst->state_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    inst->param_ev = CreateEventW(NULL, FALSE, FALSE, NULL);

    int wn = MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, inst->path, 1023);
    // Reject empty, UNC network paths (\\server\share), or non-.dll/.vst3 binaries!
    int path_ok = (wn >= 5);
    if (path_ok && inst->path[0] == L'\\' && inst->path[1] == L'\\') path_ok = 0;
    if (path_ok) {
        inst->path[wn] = L'\0';
        const wchar_t *dot = wcsrchr(inst->path, L'.');
        if (!dot || (_wcsicmp(dot, L".vst3") != 0 && _wcsicmp(dot, L".dll") != 0)) path_ok = 0;
    }
    if (!path_ok) {
        inst->in_use = 0;
        DeleteCriticalSection(&inst->audio_cs);
        DeleteCriticalSection(&inst->midi_cs);
        DeleteCriticalSection(&inst->sta_req_cs);
        if (inst->state_ev) { CloseHandle(inst->state_ev); inst->state_ev = NULL; }
        if (inst->param_ev) { CloseHandle(inst->param_ev); inst->param_ev = NULL; }
        LeaveCriticalSection(&g_pool_cs);
        return 0;
    }
    wcscpy_s(inst->gui_title, 256, L"Requiem Live VST");
    if (state && state_len > 0) {
        inst->init_state = (uint8_t *)malloc(state_len);
        if (inst->init_state) {
            memcpy(inst->init_state, state, state_len);
            inst->init_state_len = state_len;
        }
    }
    inst->sta_thread = CreateThread(NULL, 0, req_vst_sta_worker, inst, 0, NULL);
    if (!inst->sta_thread) {
        free(inst->init_state);
        inst->init_state = NULL;
        inst->in_use = 0;
        DeleteCriticalSection(&inst->audio_cs);
        DeleteCriticalSection(&inst->midi_cs);
        DeleteCriticalSection(&inst->sta_req_cs);
        if (inst->state_ev) { CloseHandle(inst->state_ev); inst->state_ev = NULL; }
        if (inst->param_ev) { CloseHandle(inst->param_ev); inst->param_ev = NULL; }
        LeaveCriticalSection(&g_pool_cs);
        return 0;
    }
    LeaveCriticalSection(&g_pool_cs);
    return slot + 1; // 1-indexed handle
}

int32_t req_vst_status(int32_t handle) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return REQ_VST_ST_NONE;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use) return REQ_VST_ST_NONE;
    return (int32_t)InterlockedCompareExchange(&inst->status, 0, 0);
}

void req_vst_destroy(int32_t handle) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return;
    ensure_pool_init();
    EnterCriticalSection(&g_pool_cs);
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use) { LeaveCriticalSection(&g_pool_cs); return; }
    InterlockedExchange(&inst->status, REQ_VST_ST_NONE);
    InterlockedExchange(&inst->want_destroy, 1);
    if (inst->sta_tid) PostThreadMessageW(inst->sta_tid, WM_NULL, 0, 0);
    HANDLE th = inst->sta_thread;
    inst->sta_thread = NULL;
    LeaveCriticalSection(&g_pool_cs);

    DWORD wait_res = WAIT_OBJECT_0;
    if (th) {
        wait_res = WaitForSingleObject(th, 4000);
        CloseHandle(th);
    }
    EnterCriticalSection(&g_pool_cs);
    if (wait_res == WAIT_OBJECT_0) {
        // Wait until any in-flight audio/midi/STA-RPC callback exits before deleting CS
        EnterCriticalSection(&inst->audio_cs);
        LeaveCriticalSection(&inst->audio_cs);
        EnterCriticalSection(&inst->sta_req_cs);
        LeaveCriticalSection(&inst->sta_req_cs);
        DeleteCriticalSection(&inst->audio_cs);
        DeleteCriticalSection(&inst->midi_cs);
        DeleteCriticalSection(&inst->sta_req_cs);
        if (inst->state_ev) { CloseHandle(inst->state_ev); inst->state_ev = NULL; }
        if (inst->param_ev) { CloseHandle(inst->param_ev); inst->param_ev = NULL; }
        inst->in_use = 0;
    }
    // If STA thread timed out, leave slot marked in_use (retired) so it is NEVER overwritten (zero UAF)!
    LeaveCriticalSection(&g_pool_cs);
}

void req_vst_destroy_all(void) {
    if (InterlockedCompareExchange(&g_pool_init, 0, 0) == 0) return;
    for (int i = 1; i <= REQ_MAX_VSTS; i++) {
        if (g_vsts[i - 1].in_use) req_vst_destroy(i);
    }
}

void req_vst_midi(int32_t handle, uint32_t status, uint32_t data1, uint32_t data2) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return;
    EnterCriticalSection(&inst->midi_cs);
    if (inst->midi_cnt < REQ_VST_MAX_MIDI) {
        inst->midi_q[inst->midi_cnt].status = (uint8_t)status;
        inst->midi_q[inst->midi_cnt].data1  = (uint8_t)data1;
        inst->midi_q[inst->midi_cnt].data2  = (uint8_t)data2;
        inst->midi_cnt++;
    }
    LeaveCriticalSection(&inst->midi_cs);
}

int32_t req_vst_show_gui(int32_t handle, const uint8_t *title_utf8, size_t title_len) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return 0;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0;
    if (title_utf8 && title_len > 0) {
        int tn = MultiByteToWideChar(CP_UTF8, 0, (const char *)title_utf8, (int)title_len, inst->gui_title, 255);
        inst->gui_title[tn > 0 ? tn : 0] = L'\0';
    }
    InterlockedExchange(&inst->want_gui, 1);
    if (inst->sta_tid) PostThreadMessageW(inst->sta_tid, WM_NULL, 0, 0);
    return 1;
}

static int32_t req_vst_process_impl(
    int32_t handle,
    double bpm,
    double beat,
    int32_t playing,
    int32_t sig_num,
    int32_t sig_den,
    float *out_l,
    size_t out_l_len,
    float *out_r,
    size_t out_r_len,
    int feed_input
) {
    if (handle <= 0 || handle > REQ_MAX_VSTS || !out_l || !out_r) return 0;
    size_t total_frames = out_l_len < out_r_len ? out_l_len : out_r_len;
    if (total_frames == 0) return 0;

    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0;

    // Non-blocking lock so audio thread NEVER stutters during plugin preset switches!
    if (!TryEnterCriticalSection(&inst->audio_cs)) return 0;

    // Drain MIDI queue once for the first sub-chunk
    ReqMidiMsg local_midi[REQ_VST_MAX_MIDI];
    int32_t mcnt = 0;
    EnterCriticalSection(&inst->midi_cs);
    mcnt = inst->midi_cnt;
    if (mcnt > 0) {
        memcpy(local_midi, inst->midi_q, (size_t)mcnt * sizeof(ReqMidiMsg));
        inst->midi_cnt = 0;
    }
    LeaveCriticalSection(&inst->midi_cs);

    // Chunk strictly to <= 512 frames per call to match effSetBlockSize / maxSamplesPerBlock (zero heap overflow!)
    size_t offset = 0;
    while (offset < total_frames) {
        size_t frames = total_frames - offset;
        if (frames > 512u) frames = 512u;
        int32_t chunk_mcnt = (offset == 0) ? mcnt : 0;

        for (int32_t c = 0; c < inst->alloc_ch; c++) {
            memset(inst->out_ch[c], 0, frames * sizeof(float));
            if (feed_input) {
                memset(inst->in_ch[c], 0, frames * sizeof(float));
            }
        }
        if (feed_input && inst->alloc_ch >= 1) {
            for (size_t i = 0; i < frames; i++) {
                float il = out_l[offset + i];
                float ir = out_r[offset + i];
                if (!isfinite(il)) il = 0.0f;
                if (!isfinite(ir)) ir = 0.0f;
                inst->in_ch[0][i] = il;
                if (inst->alloc_ch >= 2) inst->in_ch[1][i] = ir;
            }
            for (int32_t b = 0; b < inst->vst3_in_buses; b++) {
                inst->vst3_in_bus_bufs[b].silenceFlags = (b == 0) ? 0ULL : ~0ULL;
            }
        } else {
            for (int32_t b = 0; b < inst->vst3_in_buses; b++) {
                inst->vst3_in_bus_bufs[b].silenceFlags = ~0ULL;
            }
        }

        if (!inst->is_vst3 && inst->vst2 && inst->vst2->process_replacing) {
            inst->vst2_time.samplePos = inst->sample_pos;
            inst->vst2_time.sampleRate = 44100.0;
            inst->vst2_time.ppqPos = beat;
            inst->vst2_time.tempo = bpm > 20.0 ? bpm : 120.0;
            inst->vst2_time.timeSigNumerator = (sig_num >= 1 && sig_num <= 32) ? sig_num : 4;
            inst->vst2_time.timeSigDenominator = (sig_den >= 1 && sig_den <= 32) ? sig_den : 4;
            inst->vst2_time.flags = (1 << 9) | (1 << 10) | (1 << 13) | (playing ? (1 << 1) : 0);

            if (chunk_mcnt > 0 && inst->vst2->dispatcher) {
                inst->vst2_evs.numEvents = chunk_mcnt;
                inst->vst2_evs.reserved = 0;
                for (int32_t i = 0; i < chunk_mcnt; i++) {
                    ReqVst2MidiEvent *me = &inst->vst2_ev_pool[i];
                    memset(me, 0, sizeof(*me));
                    me->type = 1;
                    me->byteSize = (int32_t)sizeof(ReqVst2MidiEvent);
                    me->midiData[0] = (char)local_midi[i].status;
                    me->midiData[1] = (char)local_midi[i].data1;
                    me->midiData[2] = (char)local_midi[i].data2;
                    inst->vst2_evs.events[i] = me;
                }
                inst->vst2->dispatcher(inst->vst2, 25, 0, 0, &inst->vst2_evs, 0.0f); // effProcessEvents
            }
            if (offset == 0 && inst->vst2->set_param) {
                int32_t p_idx = 0;
                uint32_t p_id = 0;
                float p_val = 0.0f;
                while (param_ring_pop(&inst->param_ring, &p_idx, &p_id, &p_val)) {
                    if (p_idx >= 0 && p_idx < inst->param_count) {
                        inst->vst2->set_param(inst->vst2, p_idx, p_val);
                        InterlockedDecrement(&inst->param_pending_audio[p_idx]);
                    }
                }
                if (InterlockedExchange(&inst->param_overflow, 0) != 0) {
                    for (int32_t i = 0; i < inst->param_count; i++) {
                        if (InterlockedExchange(&inst->param_overflow_dirty[i], 0) != 0) {
                            float fv = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[i], 0, 0));
                            inst->vst2->set_param(inst->vst2, i, fv);
                        }
                    }
                }
            }
            inst->vst2->process_replacing(inst->vst2, inst->in_ch, inst->out_ch, (int32_t)frames);
        } else if (inst->is_vst3 && inst->vst3_proc) {
            inst->vst3_evlist.count = 0;
            inst->vst3_in_pc.count = 0;
            if (offset == 0) {
                int32_t p_idx = 0;
                uint32_t p_id = 0;
                float p_val = 0.0f;
                while (param_ring_pop(&inst->param_ring, &p_idx, &p_id, &p_val)) {
                    mpc_push_value(&inst->vst3_in_pc, p_id, (double)p_val);
                    if (p_idx >= 0 && p_idx < inst->param_count) {
                        InterlockedDecrement(&inst->param_pending_audio[p_idx]);
                    }
                }
                if (InterlockedExchange(&inst->param_overflow, 0) != 0) {
                    for (int32_t i = 0; i < inst->param_count; i++) {
                        if (InterlockedExchange(&inst->param_overflow_dirty[i], 0) != 0) {
                            float fv = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[i], 0, 0));
                            mpc_push_value(&inst->vst3_in_pc, inst->vst3_param_ids[i], (double)fv);
                        }
                    }
                }
            }
            for (int32_t i = 0; i < chunk_mcnt; i++) {
                uint8_t st = local_midi[i].status & 0xF0u;
                uint8_t d1 = local_midi[i].data1 & 0x7Fu;
                uint8_t d2 = local_midi[i].data2 & 0x7Fu;
                if (st == 0x90u && d2 > 0) {
                    if (inst->vst3_evlist.count < REQ_VST_MAX_MIDI) {
                        Vst3Event ev;
                        memset(&ev, 0, sizeof(ev));
                        ev.type = 0; // kNoteOnEvent
                        ev.flags = 1;
                        ev.ppqPosition = beat;
                        ev.noteOn.channel = 0;
                        ev.noteOn.pitch = (int16_t)d1;
                        ev.noteOn.velocity = (float)d2 / 127.0f;
                        ev.noteOn.noteId = (int32_t)d1;
                        inst->vst3_evlist.events[inst->vst3_evlist.count++] = ev;
                    }
                } else if (st == 0x80u || (st == 0x90u && d2 == 0)) {
                    if (inst->vst3_evlist.count < REQ_VST_MAX_MIDI) {
                        Vst3Event ev;
                        memset(&ev, 0, sizeof(ev));
                        ev.type = 1; // kNoteOffEvent
                        ev.flags = 1;
                        ev.ppqPosition = beat;
                        ev.noteOff.channel = 0;
                        ev.noteOff.pitch = (int16_t)d1;
                        ev.noteOff.velocity = 0.0f;
                        ev.noteOff.noteId = (int32_t)d1;
                        inst->vst3_evlist.events[inst->vst3_evlist.count++] = ev;
                    }
                } else if (st == 0xB0u && (d1 == 123u || d1 == 120u)) {
                    // Translate MIDI CC 123 (All Notes Off) into VST3 kNoteOffEvent sweep so Stop/Panic NEVER hangs!
                    for (int16_t p = 0; p < 128 && inst->vst3_evlist.count < REQ_VST_MAX_MIDI; p++) {
                        Vst3Event ev;
                        memset(&ev, 0, sizeof(ev));
                        ev.type = 1;
                        ev.flags = 1;
                        ev.ppqPosition = beat;
                        ev.noteOff.channel = 0;
                        ev.noteOff.pitch = p;
                        ev.noteOff.velocity = 0.0f;
                        ev.noteOff.noteId = (int32_t)p;
                        inst->vst3_evlist.events[inst->vst3_evlist.count++] = ev;
                    }
                } else if (st == 0xB0u && d1 < 120u) {
                    if (inst->vst3_cc_mapped[d1]) {
                        mpc_push_value(&inst->vst3_in_pc, inst->vst3_cc_param_id[d1], (double)d2 / 127.0);
                    }
                } else if (st == 0xE0u) {
                    if (inst->vst3_cc_mapped[129]) {
                        uint32_t val14 = ((uint32_t)d2 << 7u) | (uint32_t)d1;
                        mpc_push_value(&inst->vst3_in_pc, inst->vst3_cc_param_id[129], (double)val14 / 16383.0);
                    }
                }
            }
            for (int32_t b = 0; b < inst->vst3_out_buses; b++) inst->vst3_out_bus_bufs[b].silenceFlags = 0;

            ProcessContext ctx;
            memset(&ctx, 0, sizeof(ctx));
            int32_t eff_sn = (sig_num >= 1 && sig_num <= 32) ? sig_num : 4;
            int32_t eff_sd = (sig_den >= 1 && sig_den <= 32) ? sig_den : 4;
            double bar_beats = (double)eff_sn * (4.0 / (double)eff_sd);
            ctx.state = (playing ? (1u << 1) : 0u) | (1u << 9) | (1u << 10) | (1u << 11) | (1u << 13);
            ctx.sampleRate = 44100.0;
            ctx.projectTimeSamples = (int64_t)inst->sample_pos;
            ctx.projectTimeMusic = beat;
            ctx.barPositionMusic = (bar_beats > 0.1) ? floor(beat / bar_beats) * bar_beats : 0.0;
            ctx.tempo = bpm > 20.0 ? bpm : 120.0;
            ctx.timeSigNumerator = eff_sn;
            ctx.timeSigDenominator = eff_sd;

            ProcessData pd;
            memset(&pd, 0, sizeof(pd));
            pd.numSamples = (int32_t)frames;
            pd.processMode = 0;
            pd.symbolicSampleSize = 0;
            pd.numInputs = inst->vst3_in_buses;
            pd.numOutputs = inst->vst3_out_buses;
            pd.inputs = inst->vst3_in_buses > 0 ? inst->vst3_in_bus_bufs : NULL;
            pd.outputs = inst->vst3_out_bus_bufs;
            pd.inputParameterChanges = (inst->vst3_in_pc.count > 0) ? (void *)&inst->vst3_in_pc : (void *)&g_empty_pc;
            pd.outputParameterChanges = &g_empty_pc;
            pd.inputEvents = &inst->vst3_evlist;
            pd.outputEvents = NULL;
            pd.processContext = &ctx;

            inst->vst3_proc->lpVtbl->process(inst->vst3_proc, &pd);
        }

        inst->sample_pos += (double)frames;
        float *src_l = inst->out_ch[0];
        float *src_r = (inst->alloc_ch >= 2 && inst->out_ch[1]) ? inst->out_ch[1] : inst->out_ch[0];
        for (size_t i = 0; i < frames; i++) {
            float l = src_l[i];
            float r = src_r[i];
            if (!isfinite(l)) l = 0.0f;
            if (!isfinite(r)) r = 0.0f;
            out_l[offset + i] = l;
            out_r[offset + i] = r;
        }
        offset += frames;
    }

    LeaveCriticalSection(&inst->audio_cs);
    return 1;
}

int32_t req_vst_process(
    int32_t handle,
    double bpm,
    double beat,
    int32_t playing,
    int32_t sig_num,
    int32_t sig_den,
    float *out_l,
    size_t out_l_len,
    float *out_r,
    size_t out_r_len
) {
    return req_vst_process_impl(handle, bpm, beat, playing, sig_num, sig_den, out_l, out_l_len, out_r, out_r_len, 0);
}

int32_t req_vst_process_fx(
    int32_t handle,
    double bpm,
    double beat,
    int32_t playing,
    int32_t sig_num,
    int32_t sig_den,
    float *io_l,
    size_t io_l_len,
    float *io_r,
    size_t io_r_len
) {
    return req_vst_process_impl(handle, bpm, beat, playing, sig_num, sig_den, io_l, io_l_len, io_r, io_r_len, 1);
}

int32_t req_vst_get_state(int32_t handle, uint8_t *out_buf, size_t out_cap) {
    if (handle <= 0 || handle > REQ_MAX_VSTS || !out_buf || out_cap == 0) return 0;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0;
    if (!inst->state_ev || !inst->sta_tid) return 0;

    // Marshal getState / effGetChunk cleanly onto the plugin's COM STA thread (never holds audio_cs or violates STA!)
    EnterCriticalSection(&inst->sta_req_cs);
    if (InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY ||
        InterlockedCompareExchange(&inst->want_destroy, 0, 0) != 0) {
        LeaveCriticalSection(&inst->sta_req_cs);
        return 0;
    }
    ResetEvent(inst->state_ev);
    inst->state_buf = out_buf;
    inst->state_cap = out_cap;
    inst->state_res = 0;
    InterlockedExchange(&inst->want_state, 1);
    PostThreadMessageW(inst->sta_tid, WM_NULL, 0, 0);
    DWORD wr = WaitForSingleObject(inst->state_ev, 2000);
    int32_t res = (wr == WAIT_OBJECT_0 && inst->state_res >= 0) ? inst->state_res : 0;
    inst->state_buf = NULL;
    inst->state_cap = 0;
    LeaveCriticalSection(&inst->sta_req_cs);
    return res;
}

int32_t req_vst_param_count(int32_t handle) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return 0;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0;
    int32_t cnt = inst->param_count;
    if (cnt < 0) return 0;
    if (cnt > REQ_VST_MAX_PARAMS) return REQ_VST_MAX_PARAMS;
    return cnt;
}

int32_t req_vst_param_name(int32_t handle, int32_t idx, uint8_t *out, size_t out_cap) {
    if (handle <= 0 || handle > REQ_MAX_VSTS || !out || out_cap == 0) return 0;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0;
    if (idx < 0 || idx >= inst->param_count) return 0;
    int32_t len = inst->param_name_len[idx];
    if (len <= 0) return 0;
    const uint8_t *src = (const uint8_t *)inst->param_names[idx];
    size_t copy_n = (size_t)len;
    if (copy_n > out_cap) {
        copy_n = out_cap;
        while (copy_n > 0 && (src[copy_n] & 0xC0u) == 0x80u) {
            copy_n--;
        }
    }
    if (copy_n > 0) memcpy(out, src, copy_n);
    return (int32_t)copy_n;
}

float req_vst_get_param(int32_t handle, int32_t idx) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return 0.0f;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return 0.0f;
    if (idx < 0 || idx >= inst->param_count) return 0.0f;

    // Immediate read-your-writes consistency if a set_param is queued for audio or UI sync
    if (InterlockedCompareExchange(&inst->param_pending_audio[idx], 0, 0) > 0 ||
        InterlockedCompareExchange(&inst->param_overflow_dirty[idx], 0, 0) != 0 ||
        (inst->is_vst3 && InterlockedCompareExchange(&inst->param_pending_ui[idx], 0, 0) != 0)) {
        float cached = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[idx], 0, 0));
        if (!isfinite(cached)) return 0.0f;
        if (cached < 0.0f) return 0.0f;
        if (cached > 1.0f) return 1.0f;
        return cached;
    }

    if (!inst->is_vst3) {
        float val = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[idx], 0, 0));
        EnterCriticalSection(&inst->audio_cs);
        if (InterlockedCompareExchange(&inst->status, 0, 0) == REQ_VST_ST_READY && inst->vst2 && inst->vst2->get_param) {
            val = inst->vst2->get_param(inst->vst2, idx);
        }
        LeaveCriticalSection(&inst->audio_cs);
        if (!isfinite(val)) val = 0.0f;
        if (val < 0.0f) val = 0.0f;
        if (val > 1.0f) val = 1.0f;
        InterlockedExchange(&inst->param_val_bits[idx], float_to_bits(val));
        return val;
    }

    // VST3: lock-free O(1) read from atomic shadow cache (populated at init_vst3_on_sta,
    // updated by req_vst_set_param and native GUI IComponentHandler::performEdit — zero UI/STA stalls!).
    float val = bits_to_float(InterlockedCompareExchange(&inst->param_val_bits[idx], 0, 0));
    if (!isfinite(val)) val = 0.0f;
    if (val < 0.0f) val = 0.0f;
    if (val > 1.0f) val = 1.0f;
    return val;
}

void req_vst_set_param(int32_t handle, int32_t idx, float value) {
    if (handle <= 0 || handle > REQ_MAX_VSTS) return;
    ReqVstInst *inst = &g_vsts[handle - 1];
    if (!inst->in_use || InterlockedCompareExchange(&inst->status, 0, 0) != REQ_VST_ST_READY) return;
    if (idx < 0 || idx >= inst->param_count) return;
    if (!isfinite(value)) return;
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;

    uint32_t pid = inst->is_vst3 ? inst->vst3_param_ids[idx] : (uint32_t)idx;
    InterlockedExchange(&inst->param_val_bits[idx], float_to_bits(value));
    InterlockedIncrement(&inst->param_pending_audio[idx]);
    if (!param_ring_push(&inst->param_ring, idx, pid, value)) {
        InterlockedExchange(&inst->param_overflow_dirty[idx], 1);
        InterlockedExchange(&inst->param_overflow, 1);
        InterlockedDecrement(&inst->param_pending_audio[idx]);
    }
    if (inst->is_vst3) {
        InterlockedExchange(&inst->param_pending_ui[idx], 1);
        InterlockedExchange(&inst->want_param_sync, 1);
    }
}
