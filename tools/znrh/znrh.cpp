/*
 * Harness offline kiem tra libznrwrapper.so voi PCM16 48k stereo.
 */

#include <dlfcn.h>
#include <hardware/audio_effect.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char *kZnrCorePath = "/vendor/lib64/libznr.so";
constexpr const char *kZnrWrapperPath = "/vendor/lib64/soundfx/libznrwrapper.so";
constexpr const char *kFrontTbl = "/vendor/etc/zoom_noise_reduction/znr_Logical_48k.tbl";
constexpr const char *kBackTbl = "/vendor/etc/zoom_noise_reduction/znr_Logical_mono_48k.tbl";
constexpr size_t kBlockFrames = 960;
constexpr size_t kMaxFrames = 48000 * 5;

const effect_uuid_t kZnrLegacyUuid = {
    0xb8a031e0, 0x6bbf, 0x11e5, 0xb9ef, {0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b}
};

typedef int (*EffectCreateFn)(const effect_uuid_t *uuid, int32_t sessionId, int32_t ioId,
                              effect_handle_t *pHandle);
typedef int (*EffectReleaseFn)(effect_handle_t handle);

struct ZnrApi {
    void *core = nullptr;
    void *wrapper = nullptr;
    EffectCreateFn createFn = nullptr;
    EffectReleaseFn releaseFn = nullptr;
};

bool load_api(ZnrApi *api) {
    api->core = dlopen(kZnrCorePath, RTLD_NOW | RTLD_GLOBAL);
    if (!api->core) {
        std::fprintf(stderr, "dlopen %s loi: %s\n", kZnrCorePath, dlerror());
        return false;
    }
    api->wrapper = dlopen(kZnrWrapperPath, RTLD_NOW | RTLD_LOCAL);
    if (!api->wrapper) {
        std::fprintf(stderr, "dlopen %s loi: %s\n", kZnrWrapperPath, dlerror());
        return false;
    }
    api->createFn = reinterpret_cast<EffectCreateFn>(dlsym(api->wrapper, "EffectCreate"));
    api->releaseFn = reinterpret_cast<EffectReleaseFn>(dlsym(api->wrapper, "EffectRelease"));
    if (!api->createFn || !api->releaseFn) {
        std::fprintf(stderr, "dlsym EffectCreate/EffectRelease loi\n");
        return false;
    }
    return true;
}

void close_api(ZnrApi *api) {
    if (api->wrapper) dlclose(api->wrapper);
    if (api->core) dlclose(api->core);
}

struct Stats {
    double rmsL = 0.0;
    double rmsR = 0.0;
    double rmsTotal = 0.0;
    double corr = 0.0;
};

Stats calc_stats_stereo(const int16_t *pcm, size_t frames) {
    Stats st;
    if (frames == 0) return st;
    double sumL2 = 0.0, sumR2 = 0.0, sumLR = 0.0;
    for (size_t i = 0; i < frames; ++i) {
        double l = static_cast<double>(pcm[2 * i]);
        double r = static_cast<double>(pcm[2 * i + 1]);
        sumL2 += l * l;
        sumR2 += r * r;
        sumLR += l * r;
    }
    double n = static_cast<double>(frames);
    st.rmsL = std::sqrt(sumL2 / n);
    st.rmsR = std::sqrt(sumR2 / n);
    st.rmsTotal = std::sqrt((sumL2 + sumR2) / (2.0 * n));
    double denom = std::sqrt(sumL2 * sumR2);
    st.corr = (denom > 1e-9) ? (sumLR / denom) : 0.0;
    return st;
}

double calc_rms_mono(const int16_t *pcm, size_t frames) {
    if (frames == 0) return 0.0;
    double sum2 = 0.0;
    for (size_t i = 0; i < frames; ++i) {
        double v = static_cast<double>(pcm[i]);
        sum2 += v * v;
    }
    return std::sqrt(sum2 / static_cast<double>(frames));
}

int send_cmd(effect_handle_t handle, uint32_t cmdCode, uint32_t cmdSize, void *cmdData,
             int32_t *replyOut) {
    int32_t reply = -1;
    uint32_t replySize = sizeof(reply);
    int ret = (*handle)->command(handle, cmdCode, cmdSize, cmdData, &replySize, &reply);
    if (replyOut) *replyOut = reply;
    return ret;
}

void run_one(const ZnrApi &api, const std::vector<int16_t> &pcmIn, uint32_t devMask,
             uint32_t outCh, int32_t modeIdx, bool inplace, const char *outPath) {
    effect_handle_t handle = nullptr;
    int createRet = api.createFn(&kZnrLegacyUuid, 0, 0, &handle);
    if (createRet != 0 || !handle || !(*handle)->command || !(*handle)->process) {
        std::printf("dev=0x%08x outCh=0x%02x modeIdx=%d inplace=%d | create=%d\n",
                    devMask, outCh, modeIdx, inplace ? 1 : 0, createRet);
        if (handle) api.releaseFn(handle);
        return;
    }

    int32_t initRep = -1;
    send_cmd(handle, EFFECT_CMD_INIT, 0, nullptr, &initRep);

    effect_config_t cfg = {};
    cfg.inputCfg.samplingRate = 48000;
    cfg.inputCfg.channels = AUDIO_CHANNEL_IN_STEREO;
    cfg.inputCfg.format = AUDIO_FORMAT_PCM_16_BIT;
    cfg.inputCfg.accessMode = EFFECT_BUFFER_ACCESS_WRITE;
    cfg.inputCfg.mask = EFFECT_CONFIG_ALL;
    cfg.outputCfg = cfg.inputCfg;
    cfg.outputCfg.channels = outCh;

    int32_t cfgRep = -1, devRep = -1, pfRep = -1, pmRep = -1, enRep = -1;
    int cfgRet = send_cmd(handle, EFFECT_CMD_SET_CONFIG, sizeof(cfg), &cfg, &cfgRep);

    uint32_t devArg = devMask;
    int devRet = send_cmd(handle, EFFECT_CMD_SET_INPUT_DEVICE, sizeof(devArg), &devArg, &devRep);

    struct __attribute__((packed)) ZnrFileParamCmd {
        int32_t status;
        uint32_t psize;
        uint32_t vsize;
        int32_t paramId;
        const char *frontPath;
        uint64_t reserved;
        const char *backPath;
    } fileCmd = {0, 4, 24, 0, kFrontTbl, 0, kBackTbl};
    int pfRet = send_cmd(handle, EFFECT_CMD_SET_PARAM, sizeof(fileCmd), &fileCmd, &pfRep);

    struct __attribute__((packed)) ZnrModeParamCmd {
        int32_t status;
        uint32_t psize;
        uint32_t vsize;
        int32_t paramId;
        int32_t modeIdx;
        uint8_t pad[20];
    } modeCmd = {0, 4, 4, 1, modeIdx, {}};
    int pmRet = send_cmd(handle, EFFECT_CMD_SET_PARAM, sizeof(modeCmd), &modeCmd, &pmRep);

    int enRet = send_cmd(handle, EFFECT_CMD_ENABLE, 0, nullptr, &enRep);

    size_t totalFrames = pcmIn.size() / 2;
    size_t outChannels = (outCh == AUDIO_CHANNEL_IN_MONO) ? 1 : 2;
    std::vector<int16_t> pcmOut(totalFrames * outChannels, 0);
    std::vector<int16_t> blkIn(kBlockFrames * 2, 0);
    std::vector<int16_t> blkOut(kBlockFrames * 2, 0);

    int lastProcRet = 0;
    for (size_t off = 0; off + kBlockFrames <= totalFrames; off += kBlockFrames) {
        std::memcpy(blkIn.data(), pcmIn.data() + off * 2, kBlockFrames * 2 * sizeof(int16_t));
        if (inplace) {
            audio_buffer_t inBuf = {kBlockFrames, {blkIn.data()}};
            audio_buffer_t outBuf = {kBlockFrames, {blkIn.data()}};
            lastProcRet = (*handle)->process(handle, &inBuf, &outBuf);
            std::memcpy(pcmOut.data() + off * outChannels, blkIn.data(),
                        kBlockFrames * outChannels * sizeof(int16_t));
        } else {
            std::memset(blkOut.data(), 0, blkOut.size() * sizeof(int16_t));
            audio_buffer_t inBuf = {kBlockFrames, {blkIn.data()}};
            audio_buffer_t outBuf = {kBlockFrames, {blkOut.data()}};
            lastProcRet = (*handle)->process(handle, &inBuf, &outBuf);
            std::memcpy(pcmOut.data() + off * outChannels, blkOut.data(),
                        kBlockFrames * outChannels * sizeof(int16_t));
        }
    }

    int32_t disRep = -1;
    send_cmd(handle, EFFECT_CMD_DISABLE, 0, nullptr, &disRep);
    api.releaseFn(handle);

    Stats stIn = calc_stats_stereo(pcmIn.data(), totalFrames);
    if (outChannels == 2) {
        Stats stOut = calc_stats_stereo(pcmOut.data(), totalFrames);
        std::printf("dev=0x%08x outCh=0x%02x modeIdx=%d inplace=%d | cfg=%d/%d dev=%d/%d pf=%d/%d pm=%d/%d en=%d/%d | proc=%d inRms=%.1f outRms=%.1f(L=%.1f,R=%.1f) corrIn=%.4f corrOut=%.4f\n",
                    devMask, outCh, modeIdx, inplace ? 1 : 0,
                    cfgRet, cfgRep, devRet, devRep, pfRet, pfRep, pmRet, pmRep, enRet, enRep,
                    lastProcRet, stIn.rmsTotal, stOut.rmsTotal, stOut.rmsL, stOut.rmsR,
                    stIn.corr, stOut.corr);
    } else {
        double outMonoRms = calc_rms_mono(pcmOut.data(), totalFrames);
        std::printf("dev=0x%08x outCh=0x%02x modeIdx=%d inplace=%d | cfg=%d/%d dev=%d/%d pf=%d/%d pm=%d/%d en=%d/%d | proc=%d inRms=%.1f outMonoRms=%.1f corrIn=%.4f corrOut=N/A(MONO)\n",
                    devMask, outCh, modeIdx, inplace ? 1 : 0,
                    cfgRet, cfgRep, devRet, devRep, pfRet, pfRep, pmRet, pmRep, enRet, enRep,
                    lastProcRet, stIn.rmsTotal, outMonoRms, stIn.corr);
    }

    if (outPath) {
        FILE *fp = std::fopen(outPath, "wb");
        if (fp) {
            std::fwrite(pcmOut.data(), sizeof(int16_t), pcmOut.size(), fp);
            std::fclose(fp);
        }
    }
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Dung: %s <in.pcm> --sweep | %s <in.pcm> <out.pcm> --seq dev,outch,modeidx,inplace\n",
                     argv[0], argv[0]);
        return 1;
    }

    FILE *fp = std::fopen(argv[1], "rb");
    if (!fp) {
        std::fprintf(stderr, "Khong mo duoc %s\n", argv[1]);
        return 1;
    }
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    size_t maxBytes = kMaxFrames * 2 * sizeof(int16_t);
    size_t readBytes = (sz > 0 && static_cast<size_t>(sz) < maxBytes) ? static_cast<size_t>(sz) : maxBytes;
    readBytes -= (readBytes % (kBlockFrames * 2 * sizeof(int16_t)));
    std::vector<int16_t> pcmIn(readBytes / sizeof(int16_t), 0);
    std::fread(pcmIn.data(), 1, readBytes, fp);
    std::fclose(fp);

    ZnrApi api;
    if (!load_api(&api)) {
        close_api(&api);
        return 2;
    }

    if (std::strcmp(argv[2], "--sweep") == 0) {
        const uint32_t devs[] = {0x4u, 0x80u, 0x84u, 0x80000004u, 0x80000080u, 0x80000084u};
        const uint32_t outChs[] = {AUDIO_CHANNEL_IN_STEREO, AUDIO_CHANNEL_IN_MONO};
        for (uint32_t dev : devs) {
            for (uint32_t outCh : outChs) {
                for (int32_t modeIdx = 0; modeIdx <= 4; ++modeIdx) {
                    for (int inp = 0; inp <= 1; ++inp) {
                        run_one(api, pcmIn, dev, outCh, modeIdx, inp != 0, nullptr);
                    }
                }
            }
        }
    } else if (argc >= 5 && std::strcmp(argv[3], "--seq") == 0) {
        uint32_t dev = 0, outCh = 0;
        int32_t modeIdx = 0;
        int inp = 0;
        if (std::sscanf(argv[4], "%x,%x,%d,%d", &dev, &outCh, &modeIdx, &inp) != 4) {
            std::fprintf(stderr, "Sai cu phap --seq dev,outch,modeidx,inplace (hex,hex,int,int)\n");
            close_api(&api);
            return 1;
        }
        run_one(api, pcmIn, dev, outCh, modeIdx, inp != 0, argv[2]);
    } else {
        std::fprintf(stderr, "Tham so khong hop le\n");
        close_api(&api);
        return 1;
    }

    close_api(&api);
    return 0;
}
