#ifndef NVENC_TYPES_H
#define NVENC_TYPES_H

/*
 * Minimal NVENC type/GUID surface for the VEGAS Pro 20 shim PoC.
 * Derived from public NVIDIA Video Codec SDK layouts (personal compat use).
 * Does not redistribute the full SDK header.
 */

#include <windows.h>
#include <stdint.h>

typedef int NVENCSTATUS;

#define NV_ENC_SUCCESS                     0
#define NV_ENC_ERR_NO_ENCODE_DEVICE        1
#define NV_ENC_ERR_UNSUPPORTED_DEVICE      2
#define NV_ENC_ERR_INVALID_ENCODERDEVICE   3
#define NV_ENC_ERR_INVALID_DEVICE          4
#define NV_ENC_ERR_DEVICE_NOT_EXIST        5
#define NV_ENC_ERR_INVALID_PTR             6
#define NV_ENC_ERR_INVALID_EVENT           7
#define NV_ENC_ERR_INVALID_PARAM           8
#define NV_ENC_ERR_INVALID_CALL            9
#define NV_ENC_ERR_OUT_OF_MEMORY          10
#define NV_ENC_ERR_ENCODER_NOT_INITIALIZED 11
#define NV_ENC_ERR_UNSUPPORTED_PARAM      12
#define NV_ENC_ERR_LOCK_BUSY              13
#define NV_ENC_ERR_NOT_ENOUGH_BUFFER      14
#define NV_ENC_ERR_INVALID_VERSION        15
#define NV_ENC_ERR_MAP_FAILED             16
#define NV_ENC_ERR_NEED_MORE_INPUT        17
#define NV_ENC_ERR_ENCODER_BUSY           18
#define NV_ENC_ERR_EVENT_NOT_REGISTERD    19
#define NV_ENC_ERR_GENERIC                20

#define NVENC_VER_MAJOR(v)  ((v) & 0xFFFF)
#define NVENC_VER_STRUCT(v) (((v) >> 16) & 0xFF)
#define NVENC_VER_MINOR(v)  (((v) >> 24) & 0xF)
#define NVENC_MAKE_VER(major, minor, sver) \
    ((uint32_t)(0x7u << 28) | ((uint32_t)(minor) << 24) | ((uint32_t)(sver) << 16) | (uint32_t)(major))

#define NVENCAPI __stdcall

#define FUNC_LIST_STRUCT_VER        2
#define OPEN_SESSION_STRUCT_VER     1

#define FN_IDX_OPEN_SESSION           0
#define FN_IDX_GET_ENCODE_GUID_COUNT  1
#define FN_IDX_GET_ENCODE_GUIDS       2
#define FN_IDX_GET_PROFILE_GUID_COUNT 3
#define FN_IDX_GET_PROFILE_GUIDS      4
#define FN_IDX_GET_INPUT_FMT_COUNT    5
#define FN_IDX_GET_INPUT_FMTS         6
#define FN_IDX_GET_ENCODE_CAPS        7
#define FN_IDX_GET_PRESET_COUNT       8
#define FN_IDX_GET_PRESET_GUIDS       9
#define FN_IDX_GET_PRESET_CONFIG     10
#define FN_IDX_INIT_ENCODER          11
#define FN_IDX_CREATE_INPUT_BUF      12
#define FN_IDX_DESTROY_INPUT_BUF     13
#define FN_IDX_CREATE_BITSTREAM_BUF  14
#define FN_IDX_DESTROY_BITSTREAM_BUF 15
#define FN_IDX_ENCODE_PICTURE        16
#define FN_IDX_LOCK_BITSTREAM        17
#define FN_IDX_UNLOCK_BITSTREAM      18
#define FN_IDX_LOCK_INPUT_BUF        19
#define FN_IDX_UNLOCK_INPUT_BUF      20
#define FN_IDX_GET_ENCODE_STATS      21
#define FN_IDX_GET_SEQ_PARAMS        22
#define FN_IDX_REG_ASYNC_EVENT       23
#define FN_IDX_UNREG_ASYNC_EVENT     24
#define FN_IDX_MAP_INPUT_RESOURCE    25
#define FN_IDX_UNMAP_INPUT_RESOURCE  26
#define FN_IDX_DESTROY_ENCODER       27
#define FN_IDX_INVALIDATE_REF_FRAMES 28
#define FN_IDX_OPEN_SESSION_EX       29
#define FN_IDX_REG_RESOURCE          30
#define FN_IDX_UNREG_RESOURCE        31
#define FN_IDX_RECONFIGURE           32
#define FN_IDX_RESERVED1             33
#define FN_IDX_CREATE_MV_BUF         34
#define FN_IDX_DESTROY_MV_BUF        35
#define FN_IDX_RUN_MOTION_EST        36
#define FN_IDX_GET_LAST_ERROR        37
#define FN_IDX_SET_IO_CUDA_STREAMS   38
#define FN_IDX_GET_PRESET_CONFIG_EX  39
#define FN_IDX_GET_SEQ_PARAMS_EX     40

#define FUNC_TABLE_SLOT_COUNT 318

/*
 * Magix VEGAS Pro 20 (API 7.1) buffer sizes — match SDK 8.1/12.2 sizeof exactly:
 *   sizeof(NV_ENC_PRESET_CONFIG)=0x1408, sizeof(NV_ENC_CONFIG)=0xE00,
 *   offsetof(presetCfg)=8, offsetof(encodeCodecConfig)=168.
 * Confirmed in mxavcaacplug CreateEncoder (~0x18004C120): memset 0x1408,
 * memcpy 0xE00 of CONFIG from +8. Never write past these toward Magix.
 */
#define MAGIX_NV_ENC_PRESET_CONFIG_SIZE  0x1408u
#define MAGIX_NV_ENC_CONFIG_SIZE         0x0E00u
#define MAGIX_NV_ENC_CONFIG_OFFSET       8u
#define MAGIX_NV_ENC_CONFIG_HEADER_SIZE  168u /* through rcParams / codec start */

typedef struct {
    uint32_t version;
    uint32_t reserved;
    void*    funcs[FUNC_TABLE_SLOT_COUNT];
} NV_ENCODE_API_FUNCTION_LIST;

/* Codec GUIDs (Magix bait logs show H264 encodeGUID 6BC82762-...) */
static const GUID NV_ENC_CODEC_H264_GUID =
    { 0x6BC82762, 0x4E63, 0x4CA4, { 0xAA, 0x85, 0x1E, 0x50, 0xF3, 0x21, 0xF6, 0xBF } };
static const GUID NV_ENC_CODEC_HEVC_GUID =
    { 0x790CDC88, 0x4522, 0x4D7B, { 0x94, 0x25, 0xBD, 0xA9, 0x97, 0x5F, 0x76, 0x03 } };
static const GUID NV_ENC_CODEC_PROFILE_AUTOSELECT_GUID =
    { 0xBFD6F8E7, 0x233C, 0x4341, { 0x8B, 0x3E, 0x48, 0x18, 0x52, 0x38, 0x03, 0xF4 } };

/* Legacy presets removed in R550+/R590+ */
static const GUID NV_ENC_PRESET_DEFAULT_GUID =
    { 0xB2DFB705, 0x4EBD, 0x4C49, { 0x9B, 0x5F, 0x24, 0xA7, 0x77, 0xD3, 0xE5, 0x87 } };
static const GUID NV_ENC_PRESET_HP_GUID =
    { 0x60E4C59F, 0xE846, 0x4484, { 0xA5, 0x6D, 0xCD, 0x45, 0xBE, 0x9F, 0xDD, 0xF6 } };
static const GUID NV_ENC_PRESET_HQ_GUID =
    { 0x34DBA71D, 0xA77B, 0x4B8F, { 0x9C, 0x3E, 0xB6, 0xD5, 0xDA, 0x24, 0xC0, 0x12 } };
static const GUID NV_ENC_PRESET_BD_GUID =
    { 0x82E3E450, 0xBDBB, 0x4E40, { 0x98, 0x9C, 0x82, 0xA9, 0x0D, 0xF9, 0xEF, 0x32 } };
static const GUID NV_ENC_PRESET_LOW_LATENCY_DEFAULT_GUID =
    { 0x49DF21C5, 0x6DFA, 0x4FEB, { 0x97, 0x87, 0x6A, 0xCC, 0x9E, 0xFF, 0xB7, 0x26 } };
static const GUID NV_ENC_PRESET_LOW_LATENCY_HQ_GUID =
    { 0xC5F733B9, 0xEA97, 0x4CF9, { 0xBE, 0xC2, 0xBF, 0x78, 0xA7, 0x4F, 0xD1, 0x05 } };
static const GUID NV_ENC_PRESET_LOW_LATENCY_HP_GUID =
    { 0x67082A44, 0x4BAD, 0x48FA, { 0x98, 0xEA, 0x93, 0x05, 0x6D, 0x15, 0x0A, 0x58 } };
static const GUID NV_ENC_PRESET_LOSSLESS_DEFAULT_GUID =
    { 0xD5BFB716, 0xC604, 0x44E7, { 0x9B, 0xB8, 0xDE, 0xA5, 0x51, 0x0F, 0xC3, 0xAC } };
static const GUID NV_ENC_PRESET_LOSSLESS_HP_GUID =
    { 0x149998E7, 0x2364, 0x411D, { 0x82, 0xEF, 0x17, 0x98, 0x88, 0x09, 0x34, 0x09 } };

/* Modern P1–P7 presets (SDK 10+) */
static const GUID NV_ENC_PRESET_P1_GUID =
    { 0xFC0A8D3E, 0x45F8, 0x4CF8, { 0x80, 0xC7, 0x29, 0x88, 0x71, 0x59, 0x0E, 0xBF } };
static const GUID NV_ENC_PRESET_P2_GUID =
    { 0xF581CFB8, 0x88D6, 0x4381, { 0x93, 0xF0, 0xDF, 0x13, 0xF9, 0xC2, 0x7D, 0xAB } };
static const GUID NV_ENC_PRESET_P3_GUID =
    { 0x36850110, 0x3A07, 0x441F, { 0x94, 0xD5, 0x36, 0x70, 0x63, 0x1F, 0x91, 0xF6 } };
static const GUID NV_ENC_PRESET_P4_GUID =
    { 0x90A7B826, 0xDF06, 0x4862, { 0xB9, 0xD2, 0xCD, 0x6D, 0x73, 0xA0, 0x86, 0x81 } };
static const GUID NV_ENC_PRESET_P5_GUID =
    { 0x21C6E6B4, 0x297A, 0x4CBA, { 0x99, 0x8F, 0xB6, 0xCB, 0xDE, 0x72, 0xAD, 0xE3 } };
static const GUID NV_ENC_PRESET_P6_GUID =
    { 0x8E75C279, 0x6299, 0x4AB6, { 0x83, 0x02, 0x0B, 0x21, 0x5A, 0x33, 0x5C, 0xF5 } };
static const GUID NV_ENC_PRESET_P7_GUID =
    { 0x84848C12, 0x6F71, 0x4C13, { 0x93, 0x1B, 0x53, 0xE2, 0x83, 0xF5, 0x79, 0x74 } };

#define NV_ENC_TUNING_INFO_UNDEFINED          0
#define NV_ENC_TUNING_INFO_HIGH_QUALITY       1
#define NV_ENC_TUNING_INFO_LOW_LATENCY        2
#define NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY  3
#define NV_ENC_TUNING_INFO_LOSSLESS           4

#define NV_ENC_PARAMS_RC_CONSTQP            0x0
#define NV_ENC_PARAMS_RC_VBR                0x1
#define NV_ENC_PARAMS_RC_CBR                0x2
#define NV_ENC_PARAMS_RC_VBR_MINQP          0x4
#define NV_ENC_PARAMS_RC_CBR_LOWDELAY_HQ    0x8
#define NV_ENC_PARAMS_RC_CBR_HQ             0x10
#define NV_ENC_PARAMS_RC_VBR_HQ             0x20

#define NV_ENC_MULTI_PASS_DISABLED                0x0
#define NV_ENC_TWO_PASS_QUARTER_RESOLUTION        0x1
#define NV_ENC_TWO_PASS_FULL_RESOLUTION           0x2

/*
 * RC_PARAMS must start with `version` (SDK 7+/Magix 7.1). A prior PoC omitted it
 * and read Magix's version word as rateControlMode, so VBR_HQ never translated.
 */
typedef struct {
    uint32_t version;                  /*  0  NV_ENC_RC_PARAMS_VER */
    uint32_t rateControlMode;          /*  4 */
    uint32_t constQP[3];               /*  8 */
    uint32_t averageBitRate;           /* 20 */
    uint32_t maxBitRate;               /* 24 */
    uint32_t vbvBufferSize;            /* 28 */
    uint32_t vbvInitialDelay;          /* 32 */
    uint32_t flags;                    /* 36 bitfields */
    uint32_t minQP[3];                 /* 40 */
    uint32_t maxQP[3];                 /* 52 */
    uint32_t initialRCQP[3];           /* 64 */
    uint32_t temporallayerIdxMask;     /* 76 */
    uint8_t  temporalLayerQP[8];       /* 80 */
    uint8_t  targetQuality;            /* 88 */
    uint8_t  targetQualityLSB;         /* 89 */
    uint16_t lookaheadDepth;           /* 90 */
    uint32_t reserved1;                /* 92  (SDK8) / lowDelay+offsets later */
    uint32_t qpMapMode;                /* 96 */
    uint32_t multiPass;                /* 100 — modern multipass (was reserved) */
    uint32_t alphaLayerBitrateRatio;   /* 104 */
    uint32_t reserved[4];              /* 108 */
} NV_ENC_RC_PARAMS;

typedef struct {
    uint32_t         version;
    GUID             profileGUID;
    uint32_t         gopLength;
    int32_t          frameIntervalP;
    uint32_t         monoChromeEncoding;
    uint32_t         frameFieldMode;
    uint32_t         mvPrecision;
    NV_ENC_RC_PARAMS rcParams;
} NV_ENC_CONFIG;

typedef struct {
    uint32_t       version;
    GUID           encodeGUID;
    GUID           presetGUID;
    uint32_t       encodeWidth;
    uint32_t       encodeHeight;
    uint32_t       darWidth;
    uint32_t       darHeight;
    uint32_t       frameRateNum;
    uint32_t       frameRateDen;
    uint32_t       enableEncodeAsync;
    uint32_t       enablePTD;
    uint32_t       bitfields;
    uint32_t       privDataSize;
    uint32_t       reservedPad;
    void*          privData;
    NV_ENC_CONFIG* encodeConfig;
    uint32_t       maxEncodeWidth;
    uint32_t       maxEncodeHeight;
    uint32_t       maxMEHintCountsPerBlock[8];
    uint32_t       tuningInfo;
    uint32_t       reserved[288];
    void*          reserved2[64];
} NV_ENC_INITIALIZE_PARAMS;

typedef struct {
    uint32_t version;
    uint32_t deviceType;
    void*    device;
    void*    reserved;
    uint32_t apiVersion;
    uint32_t reserved1[253];
    void*    reserved2[64];
} NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS;

typedef NVENCSTATUS (NVENCAPI *PFN_NvEncodeAPICreateInstance)(NV_ENCODE_API_FUNCTION_LIST*);
typedef NVENCSTATUS (NVENCAPI *PFN_NvEncodeAPIGetMaxSupportedVersion)(uint32_t*);
typedef NVENCSTATUS (NVENCAPI *PFN_nvEncOpenEncodeSessionEx)(void* params, void** encoder);
typedef NVENCSTATUS (NVENCAPI *PFN_nvEncGetEncodePresetConfig)(void* encoder, GUID encGUID, GUID presetGUID, void* presetCfg);
typedef NVENCSTATUS (NVENCAPI *PFN_nvEncInitializeEncoder)(void* encoder, void* initParams);
typedef NVENCSTATUS (NVENCAPI *PFN_nvEncReconfigureEncoder)(void* encoder, void* reconfParams);
typedef NVENCSTATUS (NVENCAPI *PFN_nvEncGetEncodePresetConfigEx)(void* encoder, GUID encGUID, GUID presetGUID, uint32_t tuningInfo, void* presetCfg);

#endif /* NVENC_TYPES_H */
