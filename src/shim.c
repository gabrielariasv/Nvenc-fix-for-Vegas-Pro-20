/*
 * nvEncodeAPI64.dll proxy for VEGAS Pro 20 + NVIDIA drivers R590+.
 * Sideload next to vegas200.exe. Loads the real DLL from System32 only.
 * Personal compatibility use — does not modify VEGAS or NVIDIA drivers.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "nvenc_types.h"

static HMODULE g_realDll = NULL;
static PFN_NvEncodeAPICreateInstance g_realCreateInstance = NULL;
static PFN_NvEncodeAPIGetMaxSupportedVersion g_realGetMaxVer = NULL;

static uint32_t g_apiMajor = 0;
static uint32_t g_apiMinor = 0;
static uint32_t g_initParamsVer = 0;
static uint32_t g_configVer = 0;
static uint32_t g_presetConfigVer = 0;
static uint32_t g_reconfigVer = 0;

static void* g_realFuncs[FUNC_TABLE_SLOT_COUNT];
static INIT_ONCE g_initOnce = INIT_ONCE_STATIC_INIT;

static uint32_t make_ver(uint32_t structVer);

static FILE* g_log = NULL;
static CRITICAL_SECTION g_logCS;
static int g_logEnabled = 0;
static int g_logCsInit = 0;
static PVOID g_vehHandle = NULL;
static volatile LONG g_vehHits = 0;

static void log_open(void) {
    WCHAR path[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, path);
    if (n == 0 || n >= MAX_PATH)
        return;
    if (wcslen(path) + 32 >= MAX_PATH)
        return;
    wcscat(path, L"nvenc_vegas_shim.log");
    g_log = _wfopen(path, L"a");
}

static void shim_log(const char* fmt, ...) {
    if (!g_logEnabled || !g_log)
        return;
    EnterCriticalSection(&g_logCS);
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ",
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fprintf(g_log, "\n");
    fflush(g_log);
    LeaveCriticalSection(&g_logCS);
}

/* Magix CreateEncoder SEH may swallow AVs after PresetConfig and return 8.
 * First-chance VEH records RIP/fault so we can see the cut without a debugger. */
static LONG CALLBACK shim_veh(EXCEPTION_POINTERS* ep) {
    EXCEPTION_RECORD* er;
    if (!ep || !ep->ExceptionRecord)
        return EXCEPTION_CONTINUE_SEARCH;
    er = ep->ExceptionRecord;
    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION &&
        er->ExceptionCode != EXCEPTION_STACK_OVERFLOW &&
        er->ExceptionCode != EXCEPTION_DATATYPE_MISALIGNMENT)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_vehHits) > 8)
        return EXCEPTION_CONTINUE_SEARCH;
    if (g_logEnabled && g_log && g_logCsInit) {
        ULONG_PTR rw = (er->NumberParameters >= 1) ? er->ExceptionInformation[0] : (ULONG_PTR)-1;
        ULONG_PTR addr = (er->NumberParameters >= 2) ? er->ExceptionInformation[1] : 0;
        EnterCriticalSection(&g_logCS);
        fprintf(g_log,
                "[VEH] code=0x%08lX rip=%p rw=%llu addr=%p\n",
                (unsigned long)er->ExceptionCode,
                er->ExceptionAddress,
                (unsigned long long)rw,
                (void*)addr);
        fflush(g_log);
        LeaveCriticalSection(&g_logCS);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static const char* status_str(NVENCSTATUS s) {
    switch (s) {
    case NV_ENC_SUCCESS: return "SUCCESS";
    case NV_ENC_ERR_INVALID_VERSION: return "INVALID_VERSION";
    case NV_ENC_ERR_INVALID_PARAM: return "INVALID_PARAM";
    case NV_ENC_ERR_INVALID_CALL: return "INVALID_CALL";
    case NV_ENC_ERR_UNSUPPORTED_PARAM: return "UNSUPPORTED_PARAM";
    case NV_ENC_ERR_GENERIC: return "GENERIC";
    default: return "OTHER";
    }
}

static void log_guid(const char* label, const GUID* g) {
    shim_log("  %s = {%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
        label,
        (unsigned)g->Data1, g->Data2, g->Data3,
        g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3],
        g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

static void log_version(const char* label, uint32_t v) {
    shim_log("  %s = 0x%08X  (API %u.%u, struct %u)",
        label, v, NVENC_VER_MAJOR(v), NVENC_VER_MINOR(v), NVENC_VER_STRUCT(v));
}

static int guid_eq(const GUID* a, const GUID* b) {
    return memcmp(a, b, sizeof(GUID)) == 0;
}

typedef struct {
    const GUID* oldPreset;
    const GUID* newPreset;
    uint32_t    tuningInfo;
    const char* name;
} PresetMapping;

/* Ampere/Turing-oriented HQ export mappings (VEGAS offline render). */
static const PresetMapping g_presetMap[] = {
    { &NV_ENC_PRESET_LOW_LATENCY_HP_GUID,     &NV_ENC_PRESET_P2_GUID, NV_ENC_TUNING_INFO_LOW_LATENCY,  "LowLatencyHP  -> P2 LowLatency"  },
    { &NV_ENC_PRESET_LOW_LATENCY_DEFAULT_GUID,&NV_ENC_PRESET_P4_GUID, NV_ENC_TUNING_INFO_LOW_LATENCY,  "LowLatencyDef -> P4 LowLatency"  },
    { &NV_ENC_PRESET_LOW_LATENCY_HQ_GUID,     &NV_ENC_PRESET_P5_GUID, NV_ENC_TUNING_INFO_LOW_LATENCY,  "LowLatencyHQ  -> P5 LowLatency"  },
    { &NV_ENC_PRESET_DEFAULT_GUID,            &NV_ENC_PRESET_P4_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, "Default       -> P4 HighQuality" },
    { &NV_ENC_PRESET_HP_GUID,                 &NV_ENC_PRESET_P2_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, "HP            -> P2 HighQuality" },
    { &NV_ENC_PRESET_HQ_GUID,                 &NV_ENC_PRESET_P6_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, "HQ            -> P6 HighQuality" },
    { &NV_ENC_PRESET_BD_GUID,                 &NV_ENC_PRESET_P5_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, "BD            -> P5 HighQuality" },
    { &NV_ENC_PRESET_LOSSLESS_DEFAULT_GUID,   &NV_ENC_PRESET_P5_GUID, NV_ENC_TUNING_INFO_LOSSLESS,     "LosslessDef   -> P5 Lossless"    },
    { &NV_ENC_PRESET_LOSSLESS_HP_GUID,        &NV_ENC_PRESET_P3_GUID, NV_ENC_TUNING_INFO_LOSSLESS,     "LosslessHP    -> P3 Lossless"    },
};

static int is_new_preset(const GUID* g) {
    return guid_eq(g, &NV_ENC_PRESET_P1_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P2_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P3_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P4_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P5_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P6_GUID) ||
           guid_eq(g, &NV_ENC_PRESET_P7_GUID);
}

static int translate_preset(GUID* presetGUID, uint32_t* tuningInfo) {
    int i;
    for (i = 0; i < (int)(sizeof(g_presetMap) / sizeof(g_presetMap[0])); i++) {
        if (guid_eq(presetGUID, g_presetMap[i].oldPreset)) {
            shim_log("  Preset translate: %s", g_presetMap[i].name);
            *presetGUID = *g_presetMap[i].newPreset;
            *tuningInfo = g_presetMap[i].tuningInfo;
            return 1;
        }
    }
    if (is_new_preset(presetGUID)) {
        shim_log("  Preset: already P1-P7, passthrough");
        return 0;
    }
    shim_log("  Preset: unrecognized, fallback P4 + HighQuality");
    log_guid("  original GUID", presetGUID);
    *presetGUID = NV_ENC_PRESET_P4_GUID;
    *tuningInfo = NV_ENC_TUNING_INFO_HIGH_QUALITY;
    return 1;
}

static void translate_rc_mode(NV_ENC_RC_PARAMS* rc) {
    /* rateControlMode is at offset 4 (after version) — Magix SDK 7.1 layout. */
    switch (rc->rateControlMode) {
    case NV_ENC_PARAMS_RC_VBR_MINQP:
        shim_log("  RC: VBR_MINQP -> VBR");
        rc->rateControlMode = NV_ENC_PARAMS_RC_VBR;
        break;
    case NV_ENC_PARAMS_RC_CBR_LOWDELAY_HQ:
        shim_log("  RC: CBR_LOWDELAY_HQ -> CBR + quarter multipass");
        rc->rateControlMode = NV_ENC_PARAMS_RC_CBR;
        rc->multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
        break;
    case NV_ENC_PARAMS_RC_CBR_HQ:
        shim_log("  RC: CBR_HQ -> CBR + quarter multipass");
        rc->rateControlMode = NV_ENC_PARAMS_RC_CBR;
        rc->multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
        break;
    case NV_ENC_PARAMS_RC_VBR_HQ:
        shim_log("  RC: VBR_HQ -> VBR + quarter multipass");
        rc->rateControlMode = NV_ENC_PARAMS_RC_VBR;
        rc->multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
        break;
    default:
        shim_log("  RC: mode=0x%X (no legacy remap)", rc->rateControlMode);
        break;
    }
}

/* Build a driver-safe NV_ENC_CONFIG via ConfigEx, then overlay Magix bitrates/GOP. */
static NVENCSTATUS build_config_from_ex(
    void* encoder, GUID encodeGUID, GUID presetGUID, uint32_t tuning,
    const NV_ENC_CONFIG* magixCfg, uint8_t* outCfg, uint32_t outCfgSize)
{
    enum { PC_SZ = 0x2000 };
    uint8_t* pc;
    NVENCSTATUS st;
    PFN_nvEncGetEncodePresetConfigEx realEx;
    NV_ENC_CONFIG* out;

    if (outCfgSize < 3584)
        return NV_ENC_ERR_INVALID_PARAM;
    memset(outCfg, 0, outCfgSize);

    pc = (uint8_t*)calloc(1, PC_SZ);
    if (!pc)
        return NV_ENC_ERR_OUT_OF_MEMORY;

    *(uint32_t*)(pc + 0) = g_presetConfigVer;
    *(uint32_t*)(pc + 8) = g_configVer;

    realEx = (PFN_nvEncGetEncodePresetConfigEx)g_realFuncs[FN_IDX_GET_PRESET_CONFIG_EX];
    if (!realEx) {
        free(pc);
        return NV_ENC_ERR_UNSUPPORTED_PARAM;
    }

    shim_log("  build_config_from_ex tuning=%u", tuning);
    st = realEx(encoder, encodeGUID, presetGUID, tuning, pc);
    shim_log("  ConfigEx for init = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS) {
        free(pc);
        return st;
    }

    memcpy(outCfg, pc + 8, 3584);
    free(pc);

    out = (NV_ENC_CONFIG*)outCfg;
    out->version = g_configVer;
    out->rcParams.version = make_ver(1);

    if (magixCfg) {
        uint32_t magixMode = magixCfg->rcParams.rateControlMode;
        shim_log("  overlay Magix: gop=%u intervalP=%d avgBR=%u maxBR=%u rcMode=0x%X",
                 magixCfg->gopLength, magixCfg->frameIntervalP,
                 magixCfg->rcParams.averageBitRate, magixCfg->rcParams.maxBitRate,
                 magixMode);
        out->profileGUID = magixCfg->profileGUID;
        out->gopLength = magixCfg->gopLength;
        out->frameIntervalP = magixCfg->frameIntervalP;
        out->monoChromeEncoding = magixCfg->monoChromeEncoding;
        out->frameFieldMode = magixCfg->frameFieldMode;
        out->mvPrecision = magixCfg->mvPrecision;
        out->rcParams.averageBitRate = magixCfg->rcParams.averageBitRate;
        out->rcParams.maxBitRate = magixCfg->rcParams.maxBitRate;
        out->rcParams.vbvBufferSize = magixCfg->rcParams.vbvBufferSize;
        out->rcParams.vbvInitialDelay = magixCfg->rcParams.vbvInitialDelay;
        out->rcParams.constQP[0] = magixCfg->rcParams.constQP[0];
        out->rcParams.constQP[1] = magixCfg->rcParams.constQP[1];
        out->rcParams.constQP[2] = magixCfg->rcParams.constQP[2];
        /* Apply Magix's (possibly legacy) RC choice onto the modern config. */
        out->rcParams.rateControlMode = magixMode;
        translate_rc_mode(&out->rcParams);
    }
    return NV_ENC_SUCCESS;
}

static uint32_t make_ver(uint32_t structVer) {
    return NVENC_MAKE_VER(g_apiMajor, g_apiMinor, structVer);
}

#define VER_FLAG_HI (1u << 31)

static uint32_t patch_ver(uint32_t v) {
    uint32_t structVer = NVENC_VER_STRUCT(v);
    uint32_t hiFlag = v & VER_FLAG_HI;
    return make_ver(structVer) | hiFlag;
}

static uint32_t translate_init_header(NV_ENC_INITIALIZE_PARAMS* p) {
    uint32_t tuning;

    log_version("initParams.version (old)", p->version);
    p->version = g_initParamsVer;
    log_version("initParams.version (new)", p->version);
    log_guid("initParams.encodeGUID", &p->encodeGUID);

    tuning = p->tuningInfo;
    if (tuning == NV_ENC_TUNING_INFO_UNDEFINED)
        tuning = NV_ENC_TUNING_INFO_HIGH_QUALITY;
    if (translate_preset(&p->presetGUID, &tuning))
        p->tuningInfo = tuning;
    else if (p->tuningInfo == NV_ENC_TUNING_INFO_UNDEFINED)
        p->tuningInfo = tuning;

    log_guid("initParams.presetGUID", &p->presetGUID);
    shim_log("  tuningInfo=%u res=%ux%u fps=%u/%u encodeConfig=%p",
             p->tuningInfo, p->encodeWidth, p->encodeHeight,
             p->frameRateNum, p->frameRateDen, (void*)p->encodeConfig);
    return p->tuningInfo;
}

static void log_last_error(void* encoder) {
    typedef const char* (NVENCAPI *PFN_GetErr)(void*);
    PFN_GetErr fn = (PFN_GetErr)g_realFuncs[FN_IDX_GET_LAST_ERROR];
    if (fn) {
        const char* msg = fn(encoder);
        if (msg && msg[0])
            shim_log("  lastError: %s", msg);
    }
}

static NVENCSTATUS NVENCAPI wrap_nvEncOpenEncodeSessionEx(void* openParams, void** encoder) {
    NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS* p =
        (NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS*)openParams;
    PFN_nvEncOpenEncodeSessionEx realFn;
    NVENCSTATUS st;

    shim_log(">> nvEncOpenEncodeSessionEx");
    log_version("session.version (old)", p->version);
    p->version = make_ver(OPEN_SESSION_STRUCT_VER);
    p->apiVersion = g_apiMajor | (g_apiMinor << 24);

    realFn = (PFN_nvEncOpenEncodeSessionEx)g_realFuncs[FN_IDX_OPEN_SESSION_EX];
    st = realFn(openParams, encoder);
    shim_log("<< nvEncOpenEncodeSessionEx = %d (%s)", st, status_str(st));
    return st;
}

/*
 * Legacy presets removed from the driver list on R550+/R590+. Magix 0x18004CD10
 * (called before CreateEncoder) does GetEncodePresetCount/GUIDs then searches for
 * Magix's preset GUID; miss → eax=8 → caller ors 0x80660000 → UI 0x80660008.
 * PresetConfig SUCCESS with no Caps/Init matches Magix helper 0x180045F20, which
 * never calls Caps — CreateEncoder never ran. Inject legacy GUIDs back into the list.
 */
static const GUID* const g_legacyPresets[] = {
    &NV_ENC_PRESET_DEFAULT_GUID,
    &NV_ENC_PRESET_HP_GUID,
    &NV_ENC_PRESET_HQ_GUID,
    &NV_ENC_PRESET_BD_GUID,
    &NV_ENC_PRESET_LOW_LATENCY_DEFAULT_GUID,
    &NV_ENC_PRESET_LOW_LATENCY_HQ_GUID,
    &NV_ENC_PRESET_LOW_LATENCY_HP_GUID,
    &NV_ENC_PRESET_LOSSLESS_DEFAULT_GUID,
    &NV_ENC_PRESET_LOSSLESS_HP_GUID,
};
enum { LEGACY_PRESET_COUNT = sizeof(g_legacyPresets) / sizeof(g_legacyPresets[0]) };

typedef NVENCSTATUS (NVENCAPI *PFN_GetEncodePresetCount)(
    void* encoder, GUID encodeGUID, uint32_t* count);
typedef NVENCSTATUS (NVENCAPI *PFN_GetEncodePresetGUIDs)(
    void* encoder, GUID encodeGUID, GUID* guids, uint32_t arraySize, uint32_t* count);

static int guid_in_list(const GUID* list, uint32_t n, const GUID* g) {
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (guid_eq(&list[i], g))
            return 1;
    }
    return 0;
}

static NVENCSTATUS NVENCAPI wrap_GetEncodePresetCount(
    void* encoder, GUID encodeGUID, uint32_t* count)
{
    NVENCSTATUS st;
    PFN_GetEncodePresetCount realFn =
        (PFN_GetEncodePresetCount)g_realFuncs[FN_IDX_GET_PRESET_COUNT];

    shim_log(">> GetEncodePresetCount (v8 inject legacy)");
    log_guid("encodeGUID", &encodeGUID);
    st = realFn(encoder, encodeGUID, count);
    if (st == NV_ENC_SUCCESS && count) {
        /* Magix allocates arraySize from this; pad so GUIDs hook can append. */
        shim_log("  driver count=%u -> %u (+%u legacy slots)",
                 *count, *count + LEGACY_PRESET_COUNT, (unsigned)LEGACY_PRESET_COUNT);
        *count += LEGACY_PRESET_COUNT;
    } else {
        shim_log("<< GetEncodePresetCount = %d (%s)", st, status_str(st));
    }
    if (st == NV_ENC_SUCCESS)
        shim_log("<< GetEncodePresetCount = 0 (SUCCESS)");
    return st;
}

static NVENCSTATUS NVENCAPI wrap_GetEncodePresetGUIDs(
    void* encoder, GUID encodeGUID, GUID* guids, uint32_t arraySize, uint32_t* count)
{
    NVENCSTATUS st;
    uint32_t n = 0, i, added = 0;
    PFN_GetEncodePresetGUIDs realFn =
        (PFN_GetEncodePresetGUIDs)g_realFuncs[FN_IDX_GET_PRESET_GUIDS];

    shim_log(">> GetEncodePresetGUIDs (v8 inject legacy) arraySize=%u", arraySize);
    log_guid("encodeGUID", &encodeGUID);
    st = realFn(encoder, encodeGUID, guids, arraySize, count);
    if (st != NV_ENC_SUCCESS) {
        shim_log("<< GetEncodePresetGUIDs = %d (%s)", st, status_str(st));
        return st;
    }
    n = count ? *count : 0;
    shim_log("  driver returned %u GUIDs", n);
    for (i = 0; i < LEGACY_PRESET_COUNT; i++) {
        if (guid_in_list(guids, n, g_legacyPresets[i]))
            continue;
        if (n >= arraySize) {
            shim_log("  WARN: no room to append legacy[%u] (n=%u size=%u)", i, n, arraySize);
            break;
        }
        guids[n++] = *g_legacyPresets[i];
        added++;
    }
    if (count)
        *count = n;
    shim_log("  merged count=%u (added %u legacy)", n, added);
    shim_log("<< GetEncodePresetGUIDs = 0 (SUCCESS)");
    return NV_ENC_SUCCESS;
}

static NVENCSTATUS NVENCAPI wrap_nvEncGetEncodePresetConfig(
    void* encoder, GUID encodeGUID, GUID presetGUID, void* presetConfig)
{
    /*
     * Fix v8: v7 no-op + VEH → vehHits=0, still no Caps/Init. PresetConfig alone
     * was not CreateEncoder (Caps is unconditional there). Magix 0x18004CD10 rejects
     * legacy preset GUIDs missing from driver list before CreateEncoder. With v8
     * GUID injection, CreateEncoder should run; hand Magix a minimal 7.1 CONFIG
     * again (v6-style). Init still does ConfigEx into shim buffers.
     */
    uint32_t magixPresetVer, magixCfgVer;
    uint32_t outPresetVer, outCfgVer, outRcVer;
    uint8_t* dst = (uint8_t*)presetConfig;
    NV_ENC_CONFIG* outCfg;
    uint32_t* codecFlags;
    (void)encoder;

    shim_log(">> nvEncGetEncodePresetConfig (v8 +ret=%p)", _ReturnAddress());
    log_guid("encodeGUID", &encodeGUID);
    log_guid("presetGUID", &presetGUID);
    shim_log("  presetConfig=%p", presetConfig);

    magixPresetVer = *(uint32_t*)presetConfig;
    magixCfgVer = *(uint32_t*)(dst + MAGIX_NV_ENC_CONFIG_OFFSET);
    shim_log("  magix in: presetVer=0x%08X cfgVer=0x%08X", magixPresetVer, magixCfgVer);

    outPresetVer = magixPresetVer ? magixPresetVer
        : (NVENC_MAKE_VER(7, 1, 4) | VER_FLAG_HI);
    outCfgVer = magixCfgVer ? magixCfgVer
        : (NVENC_MAKE_VER(7, 1, 6) | VER_FLAG_HI);
    outRcVer = NVENC_MAKE_VER(7, 1, 1) | VER_FLAG_HI;

    memset(dst, 0, MAGIX_NV_ENC_PRESET_CONFIG_SIZE);
    *(uint32_t*)dst = outPresetVer;

    outCfg = (NV_ENC_CONFIG*)(dst + MAGIX_NV_ENC_CONFIG_OFFSET);
    outCfg->version = outCfgVer;
    outCfg->profileGUID = NV_ENC_CODEC_PROFILE_AUTOSELECT_GUID;
    outCfg->gopLength = 250;
    outCfg->frameIntervalP = 1;
    outCfg->frameFieldMode = 1; /* FRAME */
    outCfg->mvPrecision = 3;    /* Quarter-pel */
    outCfg->rcParams.version = outRcVer;
    outCfg->rcParams.rateControlMode = NV_ENC_PARAMS_RC_VBR;

    codecFlags = (uint32_t*)(dst + MAGIX_NV_ENC_CONFIG_OFFSET
                             + MAGIX_NV_ENC_CONFIG_HEADER_SIZE + 0x10);
    *codecFlags |= (1u << 10);

    shim_log("  magix out: presetVer=0x%08X cfgVer=0x%08X rcVer=0x%08X gop=%u",
             outPresetVer, outCfgVer, outRcVer, outCfg->gopLength);
    shim_log("<< nvEncGetEncodePresetConfig = 0 (SUCCESS)");
    return NV_ENC_SUCCESS;
}

static NVENCSTATUS NVENCAPI wrap_nvEncInitializeEncoder(void* encoder, void* initParams) {
    enum { IP_BUF = 0x10000, CFG_SZ = 0x2000 };
    uint8_t* clean;
    uint8_t* cfgBuf = NULL;
    NV_ENC_INITIALIZE_PARAMS* ip;
    NV_ENC_CONFIG* magixCfg;
    uint32_t tuning;
    PFN_nvEncInitializeEncoder realFn;
    NVENCSTATUS st;

    shim_log(">> nvEncInitializeEncoder");
    clean = (uint8_t*)calloc(1, IP_BUF);
    if (!clean)
        return NV_ENC_ERR_OUT_OF_MEMORY;

    memcpy(clean, initParams, 136);
    ip = (NV_ENC_INITIALIZE_PARAMS*)clean;
    magixCfg = ip->encodeConfig;
    tuning = translate_init_header(ip);

    cfgBuf = (uint8_t*)calloc(1, CFG_SZ);
    if (!cfgBuf) {
        free(clean);
        return NV_ENC_ERR_OUT_OF_MEMORY;
    }

    st = build_config_from_ex(encoder, ip->encodeGUID, ip->presetGUID, tuning,
                              magixCfg, cfgBuf, CFG_SZ);
    if (st != NV_ENC_SUCCESS) {
        /* Fallback: deep-copy Magix config into zeroed modern buffer + RC remap. */
        shim_log("  ConfigEx rebuild failed (%d); fallback deep-copy Magix config", st);
        memset(cfgBuf, 0, CFG_SZ);
        if (magixCfg) {
            memcpy(cfgBuf, magixCfg, 168); /* through rcParams header */
            /* Copy a larger slice if Magix has codec config after rcParams */
            memcpy(cfgBuf, magixCfg, 2048);
        }
        {
            NV_ENC_CONFIG* c = (NV_ENC_CONFIG*)cfgBuf;
            c->version = g_configVer;
            c->rcParams.version = make_ver(1);
            translate_rc_mode(&c->rcParams);
        }
        st = NV_ENC_SUCCESS;
    }

    ip->encodeConfig = (NV_ENC_CONFIG*)cfgBuf;
    ip->privData = NULL;
    ip->privDataSize = 0;

    realFn = (PFN_nvEncInitializeEncoder)g_realFuncs[FN_IDX_INIT_ENCODER];
    st = realFn(encoder, clean);
    shim_log("<< nvEncInitializeEncoder = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS)
        log_last_error(encoder);

    free(cfgBuf);
    free(clean);
    return st;
}

static NVENCSTATUS NVENCAPI wrap_nvEncReconfigureEncoder(void* encoder, void* reconfParams) {
    enum { RC_BUF = 0x10000, CFG_SZ = 0x2000 };
    uint8_t* clean;
    uint8_t* cfgBuf = NULL;
    NV_ENC_INITIALIZE_PARAMS* ip;
    NV_ENC_CONFIG* magixCfg;
    uint32_t tuning;
    PFN_nvEncReconfigureEncoder realFn;
    NVENCSTATUS st;

    shim_log(">> nvEncReconfigureEncoder");
    clean = (uint8_t*)calloc(1, RC_BUF);
    if (!clean)
        return NV_ENC_ERR_OUT_OF_MEMORY;

    *(uint32_t*)(clean + 0) = g_reconfigVer;
    memcpy(clean + 8, (uint8_t*)reconfParams + 8, 136);
    ip = (NV_ENC_INITIALIZE_PARAMS*)(clean + 8);
    magixCfg = ip->encodeConfig;
    tuning = translate_init_header(ip);

    cfgBuf = (uint8_t*)calloc(1, CFG_SZ);
    if (!cfgBuf) {
        free(clean);
        return NV_ENC_ERR_OUT_OF_MEMORY;
    }

    st = build_config_from_ex(encoder, ip->encodeGUID, ip->presetGUID, tuning,
                              magixCfg, cfgBuf, CFG_SZ);
    if (st != NV_ENC_SUCCESS) {
        memset(cfgBuf, 0, CFG_SZ);
        if (magixCfg)
            memcpy(cfgBuf, magixCfg, 2048);
        {
            NV_ENC_CONFIG* c = (NV_ENC_CONFIG*)cfgBuf;
            c->version = g_configVer;
            c->rcParams.version = make_ver(1);
            translate_rc_mode(&c->rcParams);
        }
    }
    ip->encodeConfig = (NV_ENC_CONFIG*)cfgBuf;
    ip->privData = NULL;
    ip->privDataSize = 0;

    realFn = (PFN_nvEncReconfigureEncoder)g_realFuncs[FN_IDX_RECONFIGURE];
    st = realFn(encoder, clean);
    shim_log("<< nvEncReconfigureEncoder = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS)
        log_last_error(encoder);

    free(cfgBuf);
    free(clean);
    return st;
}

typedef NVENCSTATUS (NVENCAPI *PFN_enc_op)(void*, void*);

#define GENERIC_WRAP(func, idx)                                         \
static NVENCSTATUS NVENCAPI wrap_##func(void* enc, void* p) {           \
    uint32_t* ver = (uint32_t*)p;                                       \
    uint32_t old = *ver;                                                \
    *ver = patch_ver(old);                                              \
    shim_log(">> " #func " ver 0x%08X->0x%08X", old, *ver);             \
    {                                                                   \
        NVENCSTATUS st = ((PFN_enc_op)g_realFuncs[idx])(enc, p);        \
        shim_log("<< " #func " = %d (%s)", st, status_str(st));         \
        if (st != NV_ENC_SUCCESS)                                       \
            log_last_error(enc);                                        \
        return st;                                                      \
    }                                                                   \
}

GENERIC_WRAP(CreateInputBuffer,       FN_IDX_CREATE_INPUT_BUF)
GENERIC_WRAP(CreateBitstreamBuffer,   FN_IDX_CREATE_BITSTREAM_BUF)
GENERIC_WRAP(LockBitstream,           FN_IDX_LOCK_BITSTREAM)
GENERIC_WRAP(LockInputBuffer,         FN_IDX_LOCK_INPUT_BUF)
GENERIC_WRAP(GetEncodeStats,          FN_IDX_GET_ENCODE_STATS)
GENERIC_WRAP(GetSequenceParams,       FN_IDX_GET_SEQ_PARAMS)
GENERIC_WRAP(RegisterAsyncEvent,      FN_IDX_REG_ASYNC_EVENT)
GENERIC_WRAP(UnregisterAsyncEvent,    FN_IDX_UNREG_ASYNC_EVENT)

typedef NVENCSTATUS (NVENCAPI *PFN_nvEncGetEncodeCaps)(
    void* encoder, GUID encodeGUID, void* capsParam, int* capsVal);

static NVENCSTATUS NVENCAPI wrap_GetEncodeCaps(
    void* enc, GUID encodeGUID, void* capsParam, int* capsVal)
{
    /* Local copy so we do not permanently upgrade Magix's version word to API 13
     * (Magix reuses the same NV_ENC_CAPS_PARAM and would then stamp API-13
     * versions into later structs). */
    uint8_t local[64];
    uint32_t old = *(uint32_t*)capsParam;
    NVENCSTATUS st;
    memset(local, 0, sizeof(local));
    memcpy(local, capsParam, 32);
    *(uint32_t*)local = patch_ver(old);
    shim_log(">> GetEncodeCaps ver 0x%08X->0x%08X (local)", old, *(uint32_t*)local);
    st = ((PFN_nvEncGetEncodeCaps)g_realFuncs[FN_IDX_GET_ENCODE_CAPS])(
        enc, encodeGUID, local, capsVal);
    shim_log("<< GetEncodeCaps = %d (%s) val=%d", st, status_str(st),
             capsVal ? *capsVal : -1);
    if (st != NV_ENC_SUCCESS)
        log_last_error(enc);
    return st;
}

static NVENCSTATUS NVENCAPI wrap_RegisterResource(void* enc, void* p) {
    uint32_t* w = (uint32_t*)p;
    uint32_t old = w[0];
    NVENCSTATUS st;
    w[0] = patch_ver(old);
    shim_log(">> RegisterResource ver 0x%08X->0x%08X", old, w[0]);
    st = ((PFN_enc_op)g_realFuncs[FN_IDX_REG_RESOURCE])(enc, p);
    shim_log("<< RegisterResource = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS)
        log_last_error(enc);
    return st;
}

static NVENCSTATUS NVENCAPI wrap_MapInputResource(void* enc, void* p) {
    uint32_t* w = (uint32_t*)p;
    uint32_t old = w[0];
    NVENCSTATUS st;
    w[0] = patch_ver(old);
    shim_log(">> MapInputResource ver 0x%08X->0x%08X", old, w[0]);
    st = ((PFN_enc_op)g_realFuncs[FN_IDX_MAP_INPUT_RESOURCE])(enc, p);
    shim_log("<< MapInputResource = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS)
        log_last_error(enc);
    return st;
}

static NVENCSTATUS NVENCAPI wrap_EncodePicture(void* enc, void* p) {
    uint8_t* b = (uint8_t*)p;
    uint32_t old = *(uint32_t*)(b + 0);
    NVENCSTATUS st;
    *(uint32_t*)(b + 0) = patch_ver(old);
    shim_log(">> EncodePicture ver 0x%08X->0x%08X", old, *(uint32_t*)(b + 0));
    st = ((PFN_enc_op)g_realFuncs[FN_IDX_ENCODE_PICTURE])(enc, p);
    shim_log("<< EncodePicture = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS && st != 17)
        log_last_error(enc);
    return st;
}

static BOOL CALLBACK init_once_cb(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    WCHAR realPath[MAX_PATH];
    uint32_t maxVer = 0;
    NVENCSTATUS st;
    (void)once; (void)param; (void)ctx;

    /* Absolute System32 path — never LoadLibrary short name (would reenter shim). */
    if (!GetSystemDirectoryW(realPath, MAX_PATH))
        return FALSE;
    if (wcslen(realPath) + 32 >= MAX_PATH)
        return FALSE;
    wcscat(realPath, L"\\nvEncodeAPI64.dll");

    shim_log("Loading real DLL: %ls", realPath);
    g_realDll = LoadLibraryExW(realPath, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!g_realDll) {
        /* Fallback for older Windows without that flag semantics on absolute path */
        g_realDll = LoadLibraryW(realPath);
    }
    if (!g_realDll) {
        shim_log("ERROR: LoadLibrary failed (0x%08X)", (unsigned)GetLastError());
        return FALSE;
    }

    g_realGetMaxVer = (PFN_NvEncodeAPIGetMaxSupportedVersion)
        GetProcAddress(g_realDll, "NvEncodeAPIGetMaxSupportedVersion");
    g_realCreateInstance = (PFN_NvEncodeAPICreateInstance)
        GetProcAddress(g_realDll, "NvEncodeAPICreateInstance");
    if (!g_realGetMaxVer || !g_realCreateInstance) {
        shim_log("ERROR: GetProcAddress failed");
        return FALSE;
    }

    st = g_realGetMaxVer(&maxVer);
    if (st != NV_ENC_SUCCESS) {
        shim_log("ERROR: GetMaxSupportedVersion = %d", st);
        return FALSE;
    }

    g_apiMajor = (maxVer >> 4) & 0xFFF;
    g_apiMinor = maxVer & 0xF;
    shim_log("Driver NVENC API: %u.%u (raw 0x%08X)", g_apiMajor, g_apiMinor, maxVer);

    if (g_apiMajor >= 13) {
        g_initParamsVer   = make_ver(7) | VER_FLAG_HI;
        g_configVer       = make_ver(9) | VER_FLAG_HI;
        g_presetConfigVer = make_ver(5) | VER_FLAG_HI;
        g_reconfigVer     = make_ver(2) | VER_FLAG_HI;
    } else if (g_apiMajor >= 10) {
        g_initParamsVer   = make_ver(6);
        g_configVer       = make_ver(8) | VER_FLAG_HI;
        g_presetConfigVer = make_ver(4) | VER_FLAG_HI;
        g_reconfigVer     = make_ver(1);
    } else {
        g_initParamsVer   = make_ver(5);
        g_configVer       = make_ver(7) | VER_FLAG_HI;
        g_presetConfigVer = make_ver(4) | VER_FLAG_HI;
        g_reconfigVer     = make_ver(1);
    }

    shim_log("Versions: init=0x%08X cfg=0x%08X preset=0x%08X reconf=0x%08X",
             g_initParamsVer, g_configVer, g_presetConfigVer, g_reconfigVer);
    return TRUE;
}

static BOOL ensure_init(void) {
    return InitOnceExecuteOnce(&g_initOnce, init_once_cb, NULL, NULL);
}

__declspec(dllexport)
NVENCSTATUS NVENCAPI NvEncodeAPIGetMaxSupportedVersion(uint32_t* version) {
    NVENCSTATUS st;
    if (!ensure_init())
        return NV_ENC_ERR_GENERIC;
    shim_log(">> NvEncodeAPIGetMaxSupportedVersion");
    st = g_realGetMaxVer(version);
    shim_log("<< NvEncodeAPIGetMaxSupportedVersion = %d ver=0x%08X", st,
             version ? *version : 0);
    return st;
}

__declspec(dllexport)
NVENCSTATUS NVENCAPI NvEncodeAPICreateInstance(NV_ENCODE_API_FUNCTION_LIST* funcList) {
    NVENCSTATUS st;
    uint32_t callerVer;
    NV_ENCODE_API_FUNCTION_LIST big;
    /* Magix allocates 0x9F8 (= 8+318*8) — copy that many pointer slots back. */
    enum { MAGIX_FUNC_BYTES = sizeof(void*) * FUNC_TABLE_SLOT_COUNT };

    if (!ensure_init())
        return NV_ENC_ERR_GENERIC;
    shim_log(">> NvEncodeAPICreateInstance");
    if (!funcList)
        return NV_ENC_ERR_INVALID_PTR;

    callerVer = funcList->version;
    log_version("funcList.version (caller)", callerVer);

    /*
     * Call CreateInstance on our own large buffer with the driver API version.
     * Magix passes API 7.1 — do not ask the driver to fill Magix's buffer as v13
     * in a way that leaves Magix believing it speaks API 13.
     */
    memset(&big, 0, sizeof(big));
    big.version = make_ver(FUNC_LIST_STRUCT_VER);
    st = g_realCreateInstance(&big);
    shim_log("  real CreateInstance = %d (%s)", st, status_str(st));
    if (st != NV_ENC_SUCCESS)
        return st;

    memcpy(g_realFuncs, big.funcs, sizeof(g_realFuncs));

    /* Restore Magix's version word; publish function pointers Magix expects. */
    funcList->version = callerVer;
    memcpy(funcList->funcs, big.funcs, MAGIX_FUNC_BYTES);

    funcList->funcs[FN_IDX_OPEN_SESSION_EX]     = (void*)wrap_nvEncOpenEncodeSessionEx;
    funcList->funcs[FN_IDX_GET_PRESET_COUNT]    = (void*)wrap_GetEncodePresetCount;
    funcList->funcs[FN_IDX_GET_PRESET_GUIDS]    = (void*)wrap_GetEncodePresetGUIDs;
    funcList->funcs[FN_IDX_GET_PRESET_CONFIG]   = (void*)wrap_nvEncGetEncodePresetConfig;
    funcList->funcs[FN_IDX_INIT_ENCODER]        = (void*)wrap_nvEncInitializeEncoder;
    funcList->funcs[FN_IDX_RECONFIGURE]         = (void*)wrap_nvEncReconfigureEncoder;
    funcList->funcs[FN_IDX_CREATE_INPUT_BUF]    = (void*)wrap_CreateInputBuffer;
    funcList->funcs[FN_IDX_CREATE_BITSTREAM_BUF]= (void*)wrap_CreateBitstreamBuffer;
    funcList->funcs[FN_IDX_ENCODE_PICTURE]      = (void*)wrap_EncodePicture;
    funcList->funcs[FN_IDX_LOCK_BITSTREAM]      = (void*)wrap_LockBitstream;
    funcList->funcs[FN_IDX_LOCK_INPUT_BUF]      = (void*)wrap_LockInputBuffer;
    funcList->funcs[FN_IDX_GET_ENCODE_STATS]    = (void*)wrap_GetEncodeStats;
    funcList->funcs[FN_IDX_GET_SEQ_PARAMS]      = (void*)wrap_GetSequenceParams;
    funcList->funcs[FN_IDX_REG_ASYNC_EVENT]     = (void*)wrap_RegisterAsyncEvent;
    funcList->funcs[FN_IDX_UNREG_ASYNC_EVENT]   = (void*)wrap_UnregisterAsyncEvent;
    funcList->funcs[FN_IDX_MAP_INPUT_RESOURCE]  = (void*)wrap_MapInputResource;
    funcList->funcs[FN_IDX_REG_RESOURCE]        = (void*)wrap_RegisterResource;
    funcList->funcs[FN_IDX_GET_ENCODE_CAPS]     = (void*)wrap_GetEncodeCaps;

    shim_log("<< NvEncodeAPICreateInstance = SUCCESS (hooks installed, callerVer restored)");
    return NV_ENC_SUCCESS;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hInst);
        InitializeCriticalSection(&g_logCS);
        g_logCsInit = 1;
        /* Log by default (PoC). Set VEGAS_NVENC_SHIM_LOG=0 to disable. */
        {
            char env[8];
            DWORD n = GetEnvironmentVariableA("VEGAS_NVENC_SHIM_LOG", env, sizeof(env));
            if (n > 0 && (env[0] == '0') && env[1] == '\0')
                g_logEnabled = 0;
            else
                g_logEnabled = 1;
        }
#ifdef SHIM_DEBUG
        g_logEnabled = 1;
#endif
        if (g_logEnabled) {
            log_open();
            shim_log("=== vegas nvenc shim loaded (pid %u) ===",
                     (unsigned)GetCurrentProcessId());
        }
        g_vehHandle = AddVectoredExceptionHandler(1, shim_veh);
        if (g_logEnabled)
            shim_log("VEH installed=%s", g_vehHandle ? "yes" : "no");
        break;
    case DLL_PROCESS_DETACH:
        if (g_vehHandle) {
            RemoveVectoredExceptionHandler(g_vehHandle);
            g_vehHandle = NULL;
        }
        shim_log("=== vegas nvenc shim unloading (vehHits=%ld) ===",
                 (long)g_vehHits);
        if (g_realDll) {
            FreeLibrary(g_realDll);
            g_realDll = NULL;
        }
        if (g_log) {
            fclose(g_log);
            g_log = NULL;
        }
        if (g_logCsInit) {
            DeleteCriticalSection(&g_logCS);
            g_logCsInit = 0;
        }
        break;
    }
    return TRUE;
}
