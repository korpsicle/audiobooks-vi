#include "core/cover.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace abvi {
namespace {

using Microsoft::WRL::ComPtr;
constexpr int side = Picture::side;
constexpr std::uint64_t most_bytes = 32 << 20;
constexpr UINT most_side = 8192;

// Whole, in the middle; what's left over beside it is see-through.
bool decode(std::vector<std::uint8_t>& file, Picture& to)
{
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> plain, colours;
    ComPtr<IWICBitmapScaler> scaled;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(file.data(), static_cast<DWORD>(file.size()))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > most_side || h > most_side)
        return false;
    const double by = static_cast<double>(side) / std::max(w, h);
    const UINT to_w = std::clamp(static_cast<UINT>(std::lround(w * by)), 1u, static_cast<UINT>(side));
    const UINT to_h = std::clamp(static_cast<UINT>(std::lround(h * by)), 1u, static_cast<UINT>(side));
    // Red first only at the end: the scaler takes RGBA and gives BGRA back, without a word.
    if (FAILED(wic->CreateFormatConverter(&plain)) || FAILED(wic->CreateFormatConverter(&colours)) || FAILED(wic->CreateBitmapScaler(&scaled)) ||
        FAILED(plain->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(scaled->Initialize(plain.Get(), to_w, to_h, WICBitmapInterpolationModeFant)) ||
        FAILED(colours->Initialize(scaled.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return false;
    to.rgba.assign(static_cast<std::size_t>(side) * side * 4, 0);
    const std::size_t start = ((side - to_h) / 2 * static_cast<std::size_t>(side) + (side - to_w) / 2) * 4;
    return SUCCEEDED(colours->CopyPixels(nullptr, side * 4, static_cast<UINT>(to.rgba.size() - start), to.rgba.data() + start));
}

// An open book: two pages that rise to the outside, on a dark ground
void draw(Picture& to)
{
    to.drawn = true;
    to.rgba.resize(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const double u = (x + 0.5) / side, v = (y + 0.5) / side, out = std::fabs(u - 0.5) / 0.34; // 0 at the fold, 1 at the edge
            const double curve = 0.05 * std::sin(out * 3.14159), top = 0.32 - curve, bottom = 0.70 - curve;
            const bool page = out > 0.05 && out < 1 && v > top && v < bottom;
            const double line = std::fmod((v - top) / 0.075, 1.0);
            const bool words = page && out > 0.18 && out < 0.86 && v > top + 0.06 && v < bottom - 0.05 && line < 0.28;
            const std::uint8_t c[4] = {static_cast<std::uint8_t>(words ? 96 : page ? 245 : 58), static_cast<std::uint8_t>(words ? 70 : page ? 238 : 30),
                                       static_cast<std::uint8_t>(words ? 110 : page ? 224 : 84), 255};
            std::copy(c, c + 4, to.rgba.data() + (static_cast<std::size_t>(y) * side + x) * 4);
        }
}

} // namespace

std::shared_ptr<const Picture> picture_of(const Book& book)
{
    auto p = std::make_shared<Picture>();
    if (book.cover.size > 0 && book.cover.size <= most_bytes) {
        std::vector<std::uint8_t> file(static_cast<std::size_t>(book.cover.size));
        std::ifstream f(book.cover_file, std::ios::binary);
        if (f.seekg(static_cast<std::streamoff>(book.cover.at)) && f.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size())) && decode(file, *p)) return p;
    }
    draw(*p);
    return p;
}

} // namespace abvi
