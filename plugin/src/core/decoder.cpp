#include "core/decoder.hpp"

#include "core/mp3_index.hpp"

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <mmreg.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

namespace abvi {
namespace {

using Microsoft::WRL::ComPtr;

std::string code(const char* what, HRESULT hr)
{
    char text[96];
    std::snprintf(text, sizeof text, "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

// Any number of channels to two. The middle one of a surround file carries the voice.
void to_stereo(const float* in, std::size_t frames, int channels, std::vector<float>& out)
{
    out.resize(frames * 2);
    for (std::size_t i = 0; i < frames; ++i, in += channels) {
        float l = in[0], r = channels > 1 ? in[1] : in[0];
        if (channels > 2) { l = l * 0.6f + in[2] * 0.6f; r = r * 0.6f + in[2] * 0.6f; }
        out[i * 2] = l;
        out[i * 2 + 1] = r;
    }
}

// Cuts what comes before `from` off the piece. False if nothing is left.
bool trim(std::vector<float>& stereo, double& start, double from, int rate)
{
    if (start >= from) return !stereo.empty();
    const auto cut = static_cast<std::size_t>(std::llround((from - start) * rate));
    if (cut * 2 >= stereo.size()) return false;
    stereo.erase(stereo.begin(), stereo.begin() + static_cast<std::ptrdiff_t>(cut * 2));
    start += static_cast<double>(cut) / rate;
    return true;
}

// Everything but MP3.
class ReaderDecoder final : public Decoder {
public:
    bool open(const std::filesystem::path& file, const wchar_t* type, std::string& why)
    {
        ComPtr<IMFByteStream> stream;
        HRESULT hr = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file.c_str(), &stream);
        if (FAILED(hr)) { why = code("the file can't be opened", hr); return false; }
        ComPtr<IMFAttributes> about;
        // Windows goes by the name, and doesn't know .m4b.
        if (type && SUCCEEDED(stream.As(&about))) about->SetString(MF_BYTESTREAM_CONTENT_TYPE, type);
        hr = MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, &reader_);
        if (FAILED(hr)) { why = code("Windows can't read this file", hr); return false; }
        reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        hr = reader_->SetStreamSelection(kAudio, TRUE);
        ComPtr<IMFMediaType> want;
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&want);
        if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (SUCCEEDED(hr)) hr = reader_->SetCurrentMediaType(kAudio, nullptr, want.Get());
        if (FAILED(hr) || !format()) { why = code("no sound in it that Windows can decode", hr); return false; }
        PROPVARIANT length;
        PropVariantInit(&length);
        if (SUCCEEDED(reader_->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &length)) && length.vt == VT_UI8)
            seconds_ = static_cast<double>(length.uhVal.QuadPart) / 1e7;
        PropVariantClear(&length);
        // The first piece can still change the rate (AAC with its high band apart).
        std::vector<float> piece;
        double at = 0;
        if (!read(piece, at)) { why = "it has no sound"; return false; }
        return seek(0);
    }

    bool read(std::vector<float>& stereo, double& start) override
    {
        for (;;) {
            DWORD flags = 0;
            LONGLONG time = 0;
            ComPtr<IMFSample> sample;
            if (FAILED(reader_->ReadSample(kAudio, 0, nullptr, &flags, &time, &sample)) || (flags & MF_SOURCE_READERF_ERROR)) return false;
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !format()) return false;
            if (sample) {
                ComPtr<IMFMediaBuffer> buffer;
                BYTE* data = nullptr;
                DWORD size = 0;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &size))) return false;
                to_stereo(reinterpret_cast<const float*>(data), size / sizeof(float) / static_cast<std::size_t>(channels_), channels_, stereo);
                buffer->Unlock();
                start = static_cast<double>(time) / 1e7;
                if (trim(stereo, start, from_, rate_)) return true;
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return false;
        }
    }

    bool seek(double seconds) override
    {
        from_ = std::max(0.0, seconds);
        PROPVARIANT to;
        PropVariantInit(&to);
        to.vt = VT_I8;
        to.hVal.QuadPart = static_cast<LONGLONG>(std::max(0.0, from_ - 0.1) * 1e7); // a little run-up: a decoder's first piece isn't clean
        return SUCCEEDED(reader_->SetCurrentPosition(GUID_NULL, to));
    }

private:
    static constexpr DWORD kAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    ComPtr<IMFSourceReader> reader_;
    int channels_ = 0;
    double from_ = 0;

    bool format()
    {
        ComPtr<IMFMediaType> now;
        UINT32 rate = 0, channels = 0;
        if (FAILED(reader_->GetCurrentMediaType(kAudio, &now)) || FAILED(now->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) ||
            FAILED(now->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || rate == 0 || channels == 0)
            return false;
        rate_ = static_cast<int>(rate);
        channels_ = static_cast<int>(channels);
        return true;
    }
};

// MP3: our index says where each frame is, Windows' MP3 decoder gets them one by one.
class Mp3Decoder final : public Decoder {
public:
    ~Mp3Decoder() override { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }

    bool open(const std::filesystem::path& path, std::string& why)
    {
        file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER size{};
        if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &size)) { why = "the file can't be opened"; return false; }
        size_ = static_cast<std::uint64_t>(size.QuadPart);
        if (!index_.build([this](std::uint64_t at, void* to, std::size_t n) { return bytes(at, to, n); }, size_)) {
            why = "no MP3 sound found in it";
            return false;
        }
        rate_ = index_.first().rate;
        seconds_ = index_.seconds();
        const HRESULT hr = make_decoder();
        if (FAILED(hr)) { why = code("Windows' MP3 decoder didn't start", hr); return false; }
        return seek(0);
    }

    bool read(std::vector<float>& stereo, double& start) override
    {
        for (;;) {
            if (drain(stereo, start)) {
                if (trim(stereo, start, from_, rate_)) return true;
                continue;
            }
            if (next_ >= index_.frames()) {
                if (ended_) return false;
                ended_ = true;
                mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
                mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
                continue;
            }
            if (!feed()) return false;
        }
    }

    bool seek(double seconds) override
    {
        from_ = std::max(0.0, seconds);
        const auto target = static_cast<std::uint64_t>(from_ * rate_ / index_.first().samples);
        const std::uint64_t run_up = 12; // a frame can use bytes from up to about 9 before it
        next_ = std::min(target > run_up ? target - run_up : 0, index_.frames());
        ended_ = false;
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        if (next_ >= index_.frames()) return true;
        at_ = index_.mark(next_);
        for (auto i = next_ % Mp3Index::every; i > 0; --i)
            if (!step()) return false;
        return true;
    }

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::uint64_t size_ = 0, next_ = 0, at_ = 0;
    Mp3Index index_;
    ComPtr<IMFTransform> mft_;
    bool ended_ = false, floats_ = false;
    int channels_ = 0;
    double from_ = 0;
    std::vector<std::uint8_t> cache_;
    std::uint64_t cache_at_ = 0;
    std::vector<float> plain_;

    std::size_t bytes(std::uint64_t at, void* to, std::size_t n)
    {
        OVERLAPPED where{};
        where.Offset = static_cast<DWORD>(at);
        where.OffsetHigh = static_cast<DWORD>(at >> 32);
        DWORD got = 0;
        return ReadFile(file_, to, static_cast<DWORD>(n), &got, &where) ? got : 0;
    }

    const std::uint8_t* look(std::uint64_t at, std::size_t n)
    {
        if (at < cache_at_ || at + n > cache_at_ + cache_.size()) {
            cache_.resize(65536);
            cache_at_ = at;
            cache_.resize(bytes(at, cache_.data(), cache_.size()));
            if (cache_.size() < n) return nullptr;
        }
        return cache_.data() + (at - cache_at_);
    }

    // at_ on the next frame's header, past anything between frames
    bool find(Mp3Frame& f)
    {
        for (; at_ + 4 <= size_; ++at_) {
            const auto* p = look(at_, 4);
            if (!p) return false;
            if (mp3_header(p, f) && f.rate == rate_ && f.samples == index_.first().samples) return true;
        }
        return false;
    }
    bool step()
    {
        Mp3Frame f;
        if (!find(f)) return false;
        at_ += static_cast<std::uint64_t>(f.bytes);
        return true;
    }

    HRESULT make_decoder()
    {
        MFT_REGISTER_TYPE_INFO in{MFMediaType_Audio, MFAudioFormat_MP3};
        IMFActivate** found = nullptr;
        UINT32 count = 0;
        HRESULT hr = MFTEnumEx(MFT_CATEGORY_AUDIO_DECODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in, nullptr, &found, &count);
        if (SUCCEEDED(hr)) hr = count ? found[0]->ActivateObject(IID_PPV_ARGS(&mft_)) : MF_E_TOPO_CODEC_NOT_FOUND;
        for (UINT32 i = 0; i < count; ++i) found[i]->Release();
        CoTaskMemFree(found);
        if (FAILED(hr)) return hr;

        const auto& f = index_.first();
        MPEGLAYER3WAVEFORMAT format{};
        format.wfx.wFormatTag = WAVE_FORMAT_MPEGLAYER3;
        format.wfx.nChannels = static_cast<WORD>(f.channels);
        format.wfx.nSamplesPerSec = static_cast<DWORD>(f.rate);
        format.wfx.nAvgBytesPerSec = static_cast<DWORD>(f.bitrate / 8);
        format.wfx.nBlockAlign = 1;
        format.wfx.cbSize = MPEGLAYER3_WFX_EXTRA_BYTES;
        format.wID = MPEGLAYER3_ID_MPEG;
        format.fdwFlags = MPEGLAYER3_FLAG_PADDING_OFF;
        format.nBlockSize = static_cast<WORD>(f.bytes);
        format.nFramesPerBlock = 1;
        ComPtr<IMFMediaType> type;
        if (FAILED(hr = MFCreateMediaType(&type)) || FAILED(hr = MFInitMediaTypeFromWaveFormatEx(type.Get(), &format.wfx, sizeof format)) ||
            FAILED(hr = mft_->SetInputType(0, type.Get(), 0)))
            return hr;
        return choose_output();
    }

    HRESULT choose_output()
    {
        for (const bool floats : {true, false})
            for (DWORD i = 0;; ++i) {
                ComPtr<IMFMediaType> type;
                GUID kind{};
                UINT32 bits = 0, rate = 0, channels = 0;
                if (FAILED(mft_->GetOutputAvailableType(0, i, &type))) break;
                type->GetGUID(MF_MT_SUBTYPE, &kind);
                type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
                type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
                type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
                if (static_cast<int>(rate) != rate_ || channels == 0 || (floats ? kind != MFAudioFormat_Float : kind != MFAudioFormat_PCM || bits != 16)) continue;
                if (FAILED(mft_->SetOutputType(0, type.Get(), 0))) continue;
                floats_ = floats;
                channels_ = static_cast<int>(channels);
                return S_OK;
            }
        return MF_E_INVALIDMEDIATYPE;
    }

    bool feed()
    {
        Mp3Frame f;
        if (!find(f)) { next_ = index_.frames(); return true; }
        const auto* p = look(at_, static_cast<std::size_t>(f.bytes));
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        BYTE* to = nullptr;
        if (!p) { next_ = index_.frames(); return true; } // cut off at the end
        if (FAILED(MFCreateMemoryBuffer(static_cast<DWORD>(f.bytes), &buffer)) || FAILED(buffer->Lock(&to, nullptr, nullptr))) return false;
        std::memcpy(to, p, static_cast<std::size_t>(f.bytes));
        buffer->Unlock();
        buffer->SetCurrentLength(static_cast<DWORD>(f.bytes));
        const double time = static_cast<double>(next_) * f.samples / rate_;
        if (FAILED(MFCreateSample(&sample)) || FAILED(sample->AddBuffer(buffer.Get()))) return false;
        sample->SetSampleTime(std::llround(time * 1e7));
        sample->SetSampleDuration(std::llround(1e7 * f.samples / rate_));
        at_ += static_cast<std::uint64_t>(f.bytes);
        ++next_;
        const HRESULT hr = mft_->ProcessInput(0, sample.Get(), 0);
        return SUCCEEDED(hr) || hr == MF_E_NOTACCEPTING;
    }

    bool drain(std::vector<float>& stereo, double& start)
    {
        MFT_OUTPUT_STREAM_INFO info{};
        if (FAILED(mft_->GetOutputStreamInfo(0, &info))) return false;
        MFT_OUTPUT_DATA_BUFFER out{};
        ComPtr<IMFSample> sample;
        ComPtr<IMFMediaBuffer> buffer;
        if (!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)) {
            if (FAILED(MFCreateSample(&sample)) || FAILED(MFCreateMemoryBuffer(std::max<DWORD>(info.cbSize, 1152 * 2 * 4 * 2), &buffer)) ||
                FAILED(sample->AddBuffer(buffer.Get())))
                return false;
            out.pSample = sample.Get();
        }
        DWORD status = 0;
        const HRESULT hr = mft_->ProcessOutput(0, 1, &out, &status);
        if (out.pEvents) out.pEvents->Release();
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) return SUCCEEDED(choose_output()) && drain(stereo, start);
        if (!sample && out.pSample) sample.Attach(out.pSample);
        if (FAILED(hr) || !sample) return false;
        LONGLONG time = 0;
        ComPtr<IMFMediaBuffer> whole;
        BYTE* data = nullptr;
        DWORD size = 0;
        if (FAILED(sample->GetSampleTime(&time)) || FAILED(sample->ConvertToContiguousBuffer(&whole)) || FAILED(whole->Lock(&data, nullptr, &size))) return false;
        const float* from = reinterpret_cast<const float*>(data);
        std::size_t values = size / (floats_ ? sizeof(float) : sizeof(std::int16_t));
        if (!floats_) {
            plain_.resize(values);
            const auto* pcm = reinterpret_cast<const std::int16_t*>(data);
            for (std::size_t i = 0; i < values; ++i) plain_[i] = pcm[i] / 32768.0f;
            from = plain_.data();
        }
        to_stereo(from, values / static_cast<std::size_t>(channels_), channels_, stereo);
        whole->Unlock();
        start = static_cast<double>(time) / 1e7;
        return true;
    }
};

} // namespace

MediaSession::MediaSession()
{
    com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    started_ = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
}
MediaSession::~MediaSession()
{
    if (started_) MFShutdown();
    if (com_) CoUninitialize();
}

std::unique_ptr<Decoder> open_audio(const std::filesystem::path& file, std::string& why)
{
    std::wstring kind = file.extension().wstring();
    std::transform(kind.begin(), kind.end(), kind.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    if (kind == L".aax" || kind == L".aa") { why = "it's a protected Audible file, which isn't supported"; return nullptr; }
    if (kind == L".mp3") {
        auto d = std::make_unique<Mp3Decoder>();
        if (d->open(file, why)) return d;
        return nullptr;
    }
    const bool mp4 = kind == L".m4b" || kind == L".m4a" || kind == L".mp4";
    auto d = std::make_unique<ReaderDecoder>();
    if (d->open(file, mp4 ? L"audio/mp4" : nullptr, why)) return d;
    return nullptr;
}

} // namespace abvi
