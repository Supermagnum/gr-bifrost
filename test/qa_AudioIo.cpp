// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/Sequence.hpp>

#include <gnuradio-4.0/sleipnir/AudioIo.hpp>
#include <gnuradio-4.0/sleipnir/SleipnirRxHier.hpp>
#include <gnuradio-4.0/sleipnir/SleipnirTxHier.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

using namespace boost::ut;
using namespace gnuradio4::sleipnir;
namespace sleipnir_detail = gnuradio4::sleipnir::detail;

namespace {

std::vector<float> tone(std::size_t n, float freq_hz = 440.0F)
{
    std::vector<float> audio(n);
    for (std::size_t i = 0UZ; i < n; ++i) {
        audio[i] = 0.25F * std::sin(2.0F * 3.14159265F * freq_hz * static_cast<float>(i) / 48000.0F);
    }
    return audio;
}

double rms(const std::vector<float>& x)
{
    double acc = 0.0;
    for (float s : x) {
        acc += static_cast<double>(s) * static_cast<double>(s);
    }
    return x.empty() ? 0.0 : std::sqrt(acc / static_cast<double>(x.size()));
}

} // namespace

const suite<"AudioIo"> AudioIoSuite = [] {

    "wav_file_sink_then_source_roundtrip"_test = [] {
        const auto path = (std::filesystem::temp_directory_path() / "sleipnir_qa_audioio.wav").string();
        std::filesystem::remove(path);

        WavAudioSink sink{gr::property_map{
            {"name", std::string("wav_sink")},
            {"file_path", path},
            {"sample_rate", 48000}}};
        sink.init(std::make_shared<gr::Sequence>());
        sink.start();

        auto audio = tone(4800UZ);
        std::ignore = sink.processBulk(std::span<const float>(audio.data(), audio.size()));
        sink.stop();
        expect(std::filesystem::exists(path)) << "WAV file must be written";

        WavAudioSource src{gr::property_map{
            {"name", std::string("wav_src")},
            {"file_path", path},
            {"repeat", false}}};
        src.init(std::make_shared<gr::Sequence>());
        src.start();
        expect(src.load()) << "WAV file must load";
        expect(src._samples.size() == audio.size()) << "loaded sample count must match";
        expect(rms(src._samples) > 0.1) << "loaded WAV must contain the tone";

        double err = 0.0;
        for (std::size_t i = 0UZ; i < audio.size(); ++i) {
            const double d = static_cast<double>(src._samples[i] - audio[i]);
            err += d * d;
        }
        err = std::sqrt(err / static_cast<double>(audio.size()));
        expect(err < 0.01) << "WAV roundtrip RMS error too high: " << err;
        src.stop();
        std::filesystem::remove(path);
    };

    "file_path_feeds_tx_hier"_test = [] {
        const auto path = (std::filesystem::temp_directory_path() / "sleipnir_qa_tx_in.wav").string();
        std::filesystem::remove(path);

        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        auto          audio = tone(static_cast<std::size_t>(2 * kFss));

        WavAudioSink sink{gr::property_map{
            {"name", std::string("wav_sink_tx")},
            {"file_path", path},
            {"sample_rate", 48000}}};
        sink.init(std::make_shared<gr::Sequence>());
        sink.start();
        std::ignore = sink.processBulk(std::span<const float>(audio.data(), audio.size()));
        sink.stop();

        WavAudioSource src{gr::property_map{
            {"name", std::string("wav_src_tx")},
            {"file_path", path}}};
        src.init(std::make_shared<gr::Sequence>());
        src.start();
        expect(src._samples.size() == audio.size());

        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_from_file")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());
        gr::MsgPortIn pdu_sink;
        expect(tx.control_out.connect(pdu_sink).has_value());
        std::ignore = tx.processBulk(std::span<const float>(src._samples.data(), src._samples.size()));
        expect(pdu_sink.streamReader().available() >= 1UZ)
            << "TX must emit a superframe from file-path audio";
        src.stop();
        std::filesystem::remove(path);
    };

#ifdef GR_SLEIPNIR4_HAVE_ALSA
    "alsa_devices_open_or_skip_if_busy"_test = [] {
        AlsaAudioSource cap{gr::property_map{
            {"name", std::string("alsa_src")},
            {"device", std::string("default")},
            {"sample_rate", 48000}}};
        cap.init(std::make_shared<gr::Sequence>());
        const bool cap_ok = cap.openDevice();

        AlsaAudioSink play{gr::property_map{
            {"name", std::string("alsa_sink")},
            {"device", std::string("default")},
            {"sample_rate", 48000}}};
        play.init(std::make_shared<gr::Sequence>());
        const bool play_ok = play.openDevice();

        if (!cap_ok && !play_ok) {
            expect(true) << "no ALSA default device available in this environment";
            return;
        }
        if (play_ok) {
            auto silence = std::vector<float>(480UZ, 0.0F);
            const auto st = play.processBulk(std::span<const float>(silence.data(), silence.size()));
            expect(st == gr::work::Status::OK);
            play.closeDevice();
        }
        if (cap_ok) {
            expect(cap.isOpen());
            cap.closeDevice();
        }
    };
#endif
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
