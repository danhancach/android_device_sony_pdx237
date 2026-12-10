// Cong cu CLI thu am qua AudioRecord (HAL AIDL) de dung graph AGM TX
// ket hop voi micmixer.sh can thiep truc tiep duong DMIC tren pdx237.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include <android/content/AttributionSourceState.h>
#include <media/AudioRecord.h>
#include <system/audio.h>
#include <utils/StrongPointer.h>

using namespace android;

namespace {

struct WavHeader {
    char riff[4] = {'R', 'I', 'F', 'F'};
    uint32_t chunkSize = 0;
    char wave[4] = {'W', 'A', 'V', 'E'};
    char fmt[4] = {'f', 'm', 't', ' '};
    uint32_t subchunk1Size = 16;
    uint16_t audioFormat = 1;  // PCM
    uint16_t numChannels = 2;
    uint32_t sampleRate = 48000;
    uint32_t byteRate = 0;
    uint16_t blockAlign = 0;
    uint16_t bitsPerSample = 16;
    char data[4] = {'d', 'a', 't', 'a'};
    uint32_t subchunk2Size = 0;
};

audio_source_t parseSource(const char* name) {
    if (name == nullptr) return AUDIO_SOURCE_MIC;
    if (strcmp(name, "camcorder") == 0) return AUDIO_SOURCE_CAMCORDER;
    if (strcmp(name, "voice") == 0) return AUDIO_SOURCE_VOICE_RECOGNITION;
    if (strcmp(name, "unprocessed") == 0) return AUDIO_SOURCE_UNPROCESSED;
    return AUDIO_SOURCE_MIC;
}

}  // namespace

int main(int argc, char** argv) {
    int durationSec = 4;
    uint32_t sampleRate = 48000;
    int channels = 2;
    const char* outPath = nullptr;
    const char* devName = "default";
    const char* srcName = "mic";
    const char* afterStartCmd = nullptr;
    bool printRms = false;
    bool probeOnly = false;
    bool routeTrace = false;
    bool timeline = false;
    int prerollSec = 0;
    audio_port_handle_t portId = AUDIO_PORT_HANDLE_NONE;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            durationSec = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            sampleRate = static_cast<uint32_t>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            channels = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            outPath = argv[++i];
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            devName = argv[++i];
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            srcName = argv[++i];
        } else if (strcmp(argv[i], "--after-start") == 0 && i + 1 < argc) {
            afterStartCmd = argv[++i];
        } else if (strcmp(argv[i], "--rms") == 0) {
            printRms = true;
        } else if (strcmp(argv[i], "--probe") == 0) {
            probeOnly = true;
        } else if (strcmp(argv[i], "--route") == 0) {
            routeTrace = true;
            printRms = true;
        } else if (strcmp(argv[i], "--timeline") == 0) {
            timeline = true;
        } else if (strcmp(argv[i], "--preroll") == 0 && i + 1 < argc) {
            prerollSec = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--preferred-port") == 0 && i + 1 < argc) {
            portId = static_cast<audio_port_handle_t>(atoi(argv[++i]));
        }
    }

    if (routeTrace && outPath == nullptr) {
        outPath = "/data/local/tmp/miccheck/route_capture.wav";
    }
    if (routeTrace) {
        system("logcat -c >/dev/null 2>&1");
    }

    if (channels != 1 && channels != 2) {
        fprintf(stderr, "Chi ho tro 1 hoac 2 kenh (nhan %d)\n", channels);
        return 1;
    }

    const audio_channel_mask_t chMask =
            (channels == 1) ? AUDIO_CHANNEL_IN_MONO : AUDIO_CHANNEL_IN_STEREO;

    android::content::AttributionSourceState client;
    client.uid = static_cast<int32_t>(getuid());
    client.pid = static_cast<int32_t>(getpid());
    client.packageName = "com.android.shell";

    sp<AudioRecord> rec = new AudioRecord(
            parseSource(srcName),
            sampleRate,
            AUDIO_FORMAT_PCM_16_BIT,
            chMask,
            client,
            0,
            nullptr,
            0,
            AUDIO_SESSION_ALLOCATE,
            AudioRecord::TRANSFER_SYNC,
            AUDIO_INPUT_FLAG_NONE,
            nullptr,
            portId);

    const status_t initRc = rec->initCheck();
    if (initRc != NO_ERROR) {
        fprintf(stderr, "AudioRecord initCheck that bai: %d (dev=%s port=%d)\n",
                initRc, devName, portId);
        return 2;
    }

    const status_t startRc = rec->start();
    if (startRc != NO_ERROR) {
        fprintf(stderr, "AudioRecord start that bai: %d\n", startRc);
        return 3;
    }
    if (portId != AUDIO_PORT_HANDLE_NONE || routeTrace) {
        printf("MICPROBE_INPUT_DEV req_port=%d actual_dev=%d\n",
               portId, rec->getInputDevice());
    }

    if (probeOnly) {
        rec->stop();
        printf("MICPROBE_PROBE_OK dev=%s port=%d rate=%u ch=%d\n",
               devName, portId, sampleRate, channels);
        return 0;
    }

    if (prerollSec > 0) {
        printf("PREROLL %d giay, chuan bi thoi mic duoi -> mic tren -> mic sau\n", prerollSec);
        fflush(stdout);
        sleep(prerollSec);
    }

    const size_t blockFrames = sampleRate / 100;  // 10 ms
    const size_t blockBytes = blockFrames * channels * sizeof(int16_t);
    const size_t targetFrames = static_cast<size_t>(durationSec) * sampleRate;
    std::vector<int16_t> blockBuf(blockFrames * channels, 0);

    // Cho HAL/AGM nap xong mixer_paths (~300ms) roi moi chay lenh can thiep / dump mixer
    if (afterStartCmd != nullptr || routeTrace) {
        for (int w = 0; w < 30; ++w) {
            rec->read(blockBuf.data(), blockBytes, true);
        }
        if (afterStartCmd != nullptr) {
            const int cmdRc = system(afterStartCmd);
            if (cmdRc != 0) {
                fprintf(stderr, "Canh bao: after-start cmd tra ve %d\n", cmdRc);
            }
        }
        if (routeTrace) {
            printf("=== MIXER_ROUTE_BEGIN ===\n");
            fflush(stdout);
            system("for c in "
                   "\"TX_AIF1_CAP Mixer DEC0\" \"TX_AIF1_CAP Mixer DEC1\" "
                   "\"TX_AIF1_CAP Mixer DEC2\" \"TX_AIF1_CAP Mixer DEC3\" "
                   "\"TX_AIF1_CAP Mixer DEC4\" \"TX_AIF1_CAP Mixer DEC5\" "
                   "\"TX DMIC MUX0\" \"TX DMIC MUX1\" \"TX DMIC MUX2\" "
                   "\"TX DMIC MUX3\" \"TX DMIC MUX4\" \"TX DMIC MUX5\" "
                   "\"TX_DEC0 Volume\" \"TX_DEC1 Volume\" \"TX_DEC2 Volume\" "
                   "\"MultiMedia1 Mixer VOC_REC_DL\"; do "
                   "v=$(tinymix -D 0 \"$c\" 2>/dev/null | tr '\n' ' '); "
                   "[ -n \"$v\" ] && echo \"$v\"; done; "
                   "tinymix -D 0 2>/dev/null | grep -i DMIC | grep -v 'TX DMIC MUX' || true");
            fflush(stdout);
            printf("=== MIXER_ROUTE_END ===\n");
        }
        for (int w = 0; w < 60; ++w) {
            rec->read(blockBuf.data(), blockBytes, true);
        }
    }

    FILE* fp = nullptr;
    if (outPath != nullptr && strcmp(outPath, "/dev/null") != 0) {
        fp = fopen(outPath, "wb");
        if (fp == nullptr) {
            fprintf(stderr, "Khong mo duoc file ghi: %s\n", outPath);
            rec->stop();
            return 4;
        }
        WavHeader hdr;
        fwrite(&hdr, sizeof(hdr), 1, fp);
    }

    std::vector<double> sqSum(channels, 0.0);
    std::vector<int32_t> peak(channels, 0);
    size_t totalFrames = 0;

    while (totalFrames < targetFrames) {
        const ssize_t nread = rec->read(blockBuf.data(), blockBytes, true);
        if (nread <= 0) {
            fprintf(stderr, "AudioRecord::read tra ve %zd tai frame %zu\n",
                    nread, totalFrames);
            break;
        }
        const size_t framesRead = static_cast<size_t>(nread) / (channels * sizeof(int16_t));
        if (fp != nullptr) {
            fwrite(blockBuf.data(), 1, static_cast<size_t>(nread), fp);
        }
        for (size_t f = 0; f < framesRead; ++f) {
            for (int c = 0; c < channels; ++c) {
                const int32_t s = blockBuf[f * channels + c];
                const int32_t av = s < 0 ? -s : s;
                if (av > peak[c]) peak[c] = av;
                sqSum[c] += static_cast<double>(s) * static_cast<double>(s);
            }
        }
        if (timeline) {
            // In RMS tung kenh moi block 10ms de doi chieu thoi diem thoi gio
            std::string line;
            for (int c = 0; c < channels; ++c) {
                double bsq = 0.0;
                for (size_t f = 0; f < framesRead; ++f) {
                    const double v = blockBuf[f * channels + c];
                    bsq += v * v;
                }
                const double brms = framesRead ? sqrt(bsq / framesRead) : 0.0;
                const double bdb = (brms > 0.0) ? 20.0 * log10(brms / 32768.0) : -120.0;
                char b[16];
                snprintf(b, sizeof(b), "%s%.1f", c ? "," : "", bdb);
                line += b;
            }
            printf("T=%zu ms rms_db=%s\n",
                   static_cast<size_t>(totalFrames * 1000 / sampleRate), line.c_str());
            fflush(stdout);
        }
        totalFrames += framesRead;
    }

    rec->stop();

    if (fp != nullptr) {
        const uint32_t dataBytes = static_cast<uint32_t>(totalFrames * channels * sizeof(int16_t));
        WavHeader hdr;
        hdr.numChannels = static_cast<uint16_t>(channels);
        hdr.sampleRate = sampleRate;
        hdr.byteRate = sampleRate * channels * sizeof(int16_t);
        hdr.blockAlign = static_cast<uint16_t>(channels * sizeof(int16_t));
        hdr.subchunk2Size = dataBytes;
        hdr.chunkSize = 36 + dataBytes;
        fseek(fp, 0, SEEK_SET);
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fclose(fp);
    }

    if (printRms || outPath == nullptr) {
        bool anyActive = false;
        std::string rmsStr;
        std::string peakStr;
        for (int c = 0; c < channels; ++c) {
            const double rms = (totalFrames > 0) ? sqrt(sqSum[c] / totalFrames) : 0.0;
            const double rmsDb = (rms > 0.0) ? 20.0 * log10(rms / 32768.0) : -120.0;
            const double peakDb = (peak[c] > 0) ? 20.0 * log10(peak[c] / 32768.0) : -120.0;
            if (rmsDb >= -70.0) anyActive = true;
            char buf[32];
            snprintf(buf, sizeof(buf), "%.2f", rmsDb);
            if (c > 0) rmsStr += ",";
            rmsStr += buf;
            snprintf(buf, sizeof(buf), "%.2f", peakDb);
            if (c > 0) peakStr += ",";
            peakStr += buf;
        }
        printf("MICPROBE dev=%s rate=%u ch=%d frames=%zu rms_db=%s peak_db=%s status=%s\n",
               devName, sampleRate, channels, totalFrames,
               rmsStr.c_str(), peakStr.c_str(),
               (totalFrames > 0 && anyActive) ? "OK" : "SILENT");
    }

    if (routeTrace) {
        printf("=== HAL_KEY_LOG_BEGIN ===\n");
        fflush(stdout);
        system("logcat -d 2>/dev/null | grep -E 'sony mic custom key:|Setting custom key as|apply path:|Apply path:' | tail -n 15");
        fflush(stdout);
        printf("=== HAL_KEY_LOG_END ===\n");
    }

    return (totalFrames > 0) ? 0 : 5;
}
