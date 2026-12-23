// Native probe: a WAV that only FFmpeg can read (64 bit float) loads to its last sample.
// Run from Data: python src/world/tests/run_native_probe.py src/world/tests/audio_decoder_test.cpp
#include "nucleus/nucleas.h"
#include "platform/wav.h"
#include "system/fsmgr.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#undef main

extern int RegisterNucleusClasses();

template <typename T>
static void Put(std::ofstream &out, T value)
{
    out.write(reinterpret_cast<const char *>(&value), sizeof(value));
}

int main()
{
    namespace fs = std::filesystem;
    const fs::path oldDir = fs::current_path();
    const fs::path dir = fs::temp_directory_path() / "openneoua_audio_decoder_test";
    fs::create_directories(dir);
    fs::current_path(dir);

    const uint32_t samples = 4000;
    const uint32_t dataSize = samples * sizeof(double);
    {
        std::ofstream out("float64.wav", std::ios::binary);
        out << "RIFF";
        Put<uint32_t>(out, 36 + dataSize);
        out << "WAVEfmt ";
        Put<uint32_t>(out, 16);
        Put<uint16_t>(out, 3); // IEEE float
        Put<uint16_t>(out, 1);
        Put<uint32_t>(out, 22050);
        Put<uint32_t>(out, 22050 * sizeof(double));
        Put<uint16_t>(out, sizeof(double));
        Put<uint16_t>(out, 64);
        out << "data";
        Put<uint32_t>(out, dataSize);
        for (uint32_t i = 0; i < samples; i++)
            Put<double>(out, 0.5);
    }

    FSMgr::iDir::setBaseDir("");
    RegisterNucleusClasses();

    int failures = 0;
    auto check = [&failures](bool ok, const char *label)
    {
        if (!ok)
        {
            ++failures;
            std::printf("FAIL %s\n", label);
        }
    };

    auto *wav = Nucleus::CInit<NC_STACK_wav>({ {NC_STACK_rsrc::RSRC_ATT_NAME, std::string("float64.wav")},
                                               {NC_STACK_wav::WAV_ATT_EXTERNAL_PATH, true} });
    const TSampleData *data = wav ? wav->GetSampleData() : nullptr;
    check(data, "decoded");
    if (data)
    {
        check(data->SampleRate == 22050, "sample rate kept");
        check(data->bufsz == samples * sizeof(int16_t), "every sample decoded");
        const auto *pcm = static_cast<const int16_t *>(static_cast<const void *>(data->Data));
        check(pcm[0] > 16000 && pcm[0] < 16800, "first sample level");
        check(pcm[samples - 1] > 16000 && pcm[samples - 1] < 16800, "last sample level");
    }
    if (wav)
        wav->Delete();

    fs::current_path(oldDir);
    fs::remove(dir / "float64.wav");
    fs::remove(dir);

    std::printf("audio decoder: %d failures\n", failures);
    return failures ? 1 : 0;
}
