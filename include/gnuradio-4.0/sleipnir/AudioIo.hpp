// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_AUDIOIO_HPP
#define GNURADIO4_SLEIPNIR_AUDIOIO_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/annotated.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#ifdef GR_SLEIPNIR4_HAVE_ALSA
#include <alsa/asoundlib.h>
#endif

namespace gnuradio4::sleipnir {

inline constexpr int kAudioIoSampleRateHz = 48000;

namespace detail_audio {

inline void writeLe16(std::ostream& os, std::uint16_t v)
{
    const char b[2] = {static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8) & 0xFFU)};
    os.write(b, 2);
}

inline void writeLe32(std::ostream& os, std::uint32_t v)
{
    const char b[4] = {static_cast<char>(v & 0xFFU), static_cast<char>((v >> 8) & 0xFFU),
                       static_cast<char>((v >> 16) & 0xFFU), static_cast<char>((v >> 24) & 0xFFU)};
    os.write(b, 4);
}

inline std::uint16_t readLe16(const unsigned char* p)
{
    return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}

inline std::uint32_t readLe32(const unsigned char* p)
{
    return static_cast<std::uint32_t>(p[0] | (static_cast<unsigned>(p[1]) << 8)
                                      | (static_cast<unsigned>(p[2]) << 16)
                                      | (static_cast<unsigned>(p[3]) << 24));
}

inline std::int16_t floatToS16(float s) noexcept
{
    const float c = std::max(-1.0F, std::min(1.0F, s));
    return static_cast<std::int16_t>(c * 32767.0F);
}

inline float s16ToFloat(std::int16_t s) noexcept
{
    return static_cast<float>(s) / 32768.0F;
}

} // namespace detail_audio

GR_REGISTER_BLOCK(gnuradio4::sleipnir::WavAudioSource)

/** File-path audio source: reads a mono 16-bit PCM WAV and emits float32 samples. */
struct WavAudioSource : gr::Block<WavAudioSource> {
    using Description = gr::Doc<"Read mono WAV file and emit float32 audio samples.">;

    gr::PortOut<float> out{};

    gr::Annotated<std::string, "file_path", gr::Doc<"Path to input WAV file">> file_path = std::string("");
    gr::Annotated<bool, "repeat", gr::Doc<"Restart from the beginning at EOF">> repeat    = false;

    GR_MAKE_REFLECTABLE(WavAudioSource, out, file_path, repeat);

    std::vector<float> _samples{};
    std::size_t        _index{0UZ};
    bool               _loaded{false};
    bool               _eof{false};

    bool load() noexcept
    {
        _samples.clear();
        _index  = 0UZ;
        _loaded = false;
        _eof    = false;
        const std::string path = static_cast<std::string>(file_path);
        if (path.empty()) {
            return false;
        }
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            return false;
        }
        unsigned char hdr[12]{};
        in.read(reinterpret_cast<char*>(hdr), 12);
        if (!in || std::memcmp(hdr, "RIFF", 4) != 0 || std::memcmp(hdr + 8, "WAVE", 4) != 0) {
            return false;
        }

        std::uint16_t channels = 0;
        std::uint16_t bits     = 0;
        std::uint32_t rate     = 0;
        bool          got_fmt  = false;
        std::vector<unsigned char> data;

        while (in) {
            unsigned char chdr[8]{};
            in.read(reinterpret_cast<char*>(chdr), 8);
            if (!in) {
                break;
            }
            const std::uint32_t sz = detail_audio::readLe32(chdr + 4);
            std::vector<unsigned char> chunk(sz);
            if (sz > 0U) {
                in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(sz));
            }
            if (sz & 1U) {
                in.ignore(1);
            }
            if (std::memcmp(chdr, "fmt ", 4) == 0 && sz >= 16U) {
                const std::uint16_t fmt = detail_audio::readLe16(chunk.data());
                channels                = detail_audio::readLe16(chunk.data() + 2);
                rate                    = detail_audio::readLe32(chunk.data() + 4);
                bits                    = detail_audio::readLe16(chunk.data() + 14);
                if (fmt != 1U) {
                    return false;
                }
                got_fmt = true;
            } else if (std::memcmp(chdr, "data", 4) == 0) {
                data = std::move(chunk);
            }
        }

        if (!got_fmt || channels == 0U || bits != 16U || data.empty()) {
            return false;
        }
        (void)rate;
        const std::size_t frame_bytes = static_cast<std::size_t>(channels) * 2UZ;
        const std::size_t nframes     = data.size() / frame_bytes;
        _samples.resize(nframes);
        for (std::size_t i = 0UZ; i < nframes; ++i) {
            const unsigned char* p = data.data() + i * frame_bytes;
            const auto s           = static_cast<std::int16_t>(detail_audio::readLe16(p));
            _samples[i]            = detail_audio::s16ToFloat(s);
        }
        _loaded = true;
        return true;
    }

    void start() noexcept { (void)load(); }

    void stop() noexcept
    {
        _samples.clear();
        _index  = 0UZ;
        _loaded = false;
    }

    [[nodiscard]] gr::work::Status processBulk(gr::OutputSpanLike auto& output) noexcept
    {
        if (!_loaded && !load()) {
            std::fill(output.begin(), output.end(), 0.0F);
            output.publish(output.size());
            return gr::work::Status::ERROR;
        }
        const std::size_t n = output.size();
        std::size_t       i = 0UZ;
        while (i < n) {
            if (_index >= _samples.size()) {
                if (static_cast<bool>(repeat) && !_samples.empty()) {
                    _index = 0UZ;
                } else {
                    _eof = true;
                    break;
                }
            }
            output[i++] = _samples[_index++];
        }
        if (i < n) {
            std::fill(output.begin() + static_cast<std::ptrdiff_t>(i), output.end(), 0.0F);
        }
        output.publish(n);
        return _eof ? gr::work::Status::DONE : gr::work::Status::OK;
    }
};

GR_REGISTER_BLOCK(gnuradio4::sleipnir::WavAudioSink)

/** File-path audio sink: writes float32 samples as a mono 16-bit PCM WAV. */
struct WavAudioSink : gr::Block<WavAudioSink> {
    using Description = gr::Doc<"Write float32 audio samples to a mono 16-bit WAV file.">;

    gr::PortIn<float> in{};

    gr::Annotated<std::string, "file_path", gr::Doc<"Path to output WAV file">> file_path   = std::string("");
    gr::Annotated<int, "sample_rate", gr::Doc<"WAV sample rate in Hz">>         sample_rate = kAudioIoSampleRateHz;

    GR_MAKE_REFLECTABLE(WavAudioSink, in, file_path, sample_rate);

    std::vector<std::int16_t> _pcm{};

    void start() noexcept { _pcm.clear(); }

    void stop() noexcept { (void)flush(); }

    [[nodiscard]] bool flush() noexcept
    {
        const std::string path = static_cast<std::string>(file_path);
        if (path.empty()) {
            return false;
        }
        std::ofstream out(path, std::ios::binary);
        if (!out) {
            return false;
        }
        const std::uint32_t data_bytes = static_cast<std::uint32_t>(_pcm.size() * 2UZ);
        const int           sr         = static_cast<int>(sample_rate) > 0 ? static_cast<int>(sample_rate)
                                                                           : kAudioIoSampleRateHz;
        out.write("RIFF", 4);
        detail_audio::writeLe32(out, 36U + data_bytes);
        out.write("WAVE", 4);
        out.write("fmt ", 4);
        detail_audio::writeLe32(out, 16U);
        detail_audio::writeLe16(out, 1U);
        detail_audio::writeLe16(out, 1U);
        detail_audio::writeLe32(out, static_cast<std::uint32_t>(sr));
        detail_audio::writeLe32(out, static_cast<std::uint32_t>(sr * 2));
        detail_audio::writeLe16(out, 2U);
        detail_audio::writeLe16(out, 16U);
        out.write("data", 4);
        detail_audio::writeLe32(out, data_bytes);
        if (!_pcm.empty()) {
            out.write(reinterpret_cast<const char*>(_pcm.data()),
                      static_cast<std::streamsize>(_pcm.size() * sizeof(std::int16_t)));
        }
        return static_cast<bool>(out);
    }

    [[nodiscard]] gr::work::Status processBulk(std::span<const float> input) noexcept
    {
        _pcm.reserve(_pcm.size() + input.size());
        for (float s : input) {
            _pcm.push_back(detail_audio::floatToS16(s));
        }
        return gr::work::Status::OK;
    }
};

#ifdef GR_SLEIPNIR4_HAVE_ALSA

GR_REGISTER_BLOCK(gnuradio4::sleipnir::AlsaAudioSource)

/** Soundcard audio source: captures mono float32 samples from an ALSA PCM device. */
struct AlsaAudioSource : gr::Block<AlsaAudioSource> {
    using Description = gr::Doc<"Capture float32 audio samples from an ALSA capture device.">;

    gr::PortOut<float> out{};

    gr::Annotated<std::string, "device", gr::Doc<"ALSA capture device (default, hw:X,Y, ...)">> device      = std::string("default");
    gr::Annotated<int, "sample_rate", gr::Doc<"Capture sample rate in Hz">>                     sample_rate = kAudioIoSampleRateHz;

    GR_MAKE_REFLECTABLE(AlsaAudioSource, out, device, sample_rate);

    snd_pcm_t* _pcm{nullptr};

    bool openDevice() noexcept
    {
        closeDevice();
        const std::string dev = static_cast<std::string>(device);
        if (snd_pcm_open(&_pcm, dev.c_str(), SND_PCM_STREAM_CAPTURE, 0) < 0) {
            _pcm = nullptr;
            return false;
        }
        unsigned int rate = static_cast<unsigned int>(static_cast<int>(sample_rate) > 0 ? static_cast<int>(sample_rate)
                                                                                         : kAudioIoSampleRateHz);
        if (snd_pcm_set_params(_pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1U, rate, 1, 40000) < 0) {
            closeDevice();
            return false;
        }
        return true;
    }

    void closeDevice() noexcept
    {
        if (_pcm != nullptr) {
            snd_pcm_close(_pcm);
            _pcm = nullptr;
        }
    }

    void start() noexcept { (void)openDevice(); }

    void stop() noexcept { closeDevice(); }

    [[nodiscard]] bool isOpen() const noexcept { return _pcm != nullptr; }

    [[nodiscard]] gr::work::Status processBulk(gr::OutputSpanLike auto& output) noexcept
    {
        if (_pcm == nullptr && !openDevice()) {
            std::fill(output.begin(), output.end(), 0.0F);
            output.publish(output.size());
            return gr::work::Status::ERROR;
        }
        std::vector<std::int16_t> tmp(output.size());
        const snd_pcm_sframes_t got = snd_pcm_readi(_pcm, tmp.data(), static_cast<snd_pcm_uframes_t>(tmp.size()));
        if (got < 0) {
            snd_pcm_recover(_pcm, static_cast<int>(got), 1);
            std::fill(output.begin(), output.end(), 0.0F);
            output.publish(output.size());
            return gr::work::Status::OK;
        }
        for (snd_pcm_sframes_t i = 0; i < got; ++i) {
            output[static_cast<std::size_t>(i)] = detail_audio::s16ToFloat(tmp[static_cast<std::size_t>(i)]);
        }
        if (static_cast<std::size_t>(got) < output.size()) {
            std::fill(output.begin() + got, output.end(), 0.0F);
        }
        output.publish(output.size());
        return gr::work::Status::OK;
    }
};

GR_REGISTER_BLOCK(gnuradio4::sleipnir::AlsaAudioSink)

/** Soundcard audio sink: plays mono float32 samples on an ALSA PCM device. */
struct AlsaAudioSink : gr::Block<AlsaAudioSink> {
    using Description = gr::Doc<"Play float32 audio samples on an ALSA playback device.">;

    gr::PortIn<float> in{};

    gr::Annotated<std::string, "device", gr::Doc<"ALSA playback device (default, hw:X,Y, ...)">> device      = std::string("default");
    gr::Annotated<int, "sample_rate", gr::Doc<"Playback sample rate in Hz">>                    sample_rate = kAudioIoSampleRateHz;

    GR_MAKE_REFLECTABLE(AlsaAudioSink, in, device, sample_rate);

    snd_pcm_t* _pcm{nullptr};

    bool openDevice() noexcept
    {
        closeDevice();
        const std::string dev = static_cast<std::string>(device);
        if (snd_pcm_open(&_pcm, dev.c_str(), SND_PCM_STREAM_PLAYBACK, 0) < 0) {
            _pcm = nullptr;
            return false;
        }
        unsigned int rate = static_cast<unsigned int>(static_cast<int>(sample_rate) > 0 ? static_cast<int>(sample_rate)
                                                                                         : kAudioIoSampleRateHz);
        if (snd_pcm_set_params(_pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1U, rate, 1, 40000) < 0) {
            closeDevice();
            return false;
        }
        return true;
    }

    void closeDevice() noexcept
    {
        if (_pcm != nullptr) {
            snd_pcm_drain(_pcm);
            snd_pcm_close(_pcm);
            _pcm = nullptr;
        }
    }

    void start() noexcept { (void)openDevice(); }

    void stop() noexcept { closeDevice(); }

    [[nodiscard]] bool isOpen() const noexcept { return _pcm != nullptr; }

    [[nodiscard]] gr::work::Status processBulk(std::span<const float> input) noexcept
    {
        if (_pcm == nullptr && !openDevice()) {
            return gr::work::Status::ERROR;
        }
        std::vector<std::int16_t> tmp(input.size());
        for (std::size_t i = 0UZ; i < input.size(); ++i) {
            tmp[i] = detail_audio::floatToS16(input[i]);
        }
        std::size_t offset = 0UZ;
        while (offset < tmp.size()) {
            const snd_pcm_sframes_t wrote =
                snd_pcm_writei(_pcm, tmp.data() + offset, static_cast<snd_pcm_uframes_t>(tmp.size() - offset));
            if (wrote < 0) {
                snd_pcm_recover(_pcm, static_cast<int>(wrote), 1);
                break;
            }
            offset += static_cast<std::size_t>(wrote);
        }
        return gr::work::Status::OK;
    }
};

#endif // GR_SLEIPNIR4_HAVE_ALSA

} // namespace gnuradio4::sleipnir

#endif
