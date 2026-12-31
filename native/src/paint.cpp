#include "paint.hpp"
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

using Microsoft::WRL::ComPtr;

namespace paint {
namespace {

constexpr UINT W = page::kWidth, H = page::kHeight;
constexpr size_t kPictures = 24;

std::string code(const char* what, HRESULT hr)
{
    char s[96];
    std::snprintf(s, sizeof s, "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return s;
}

D2D1_COLOR_F tint(uint32_t c)
{
    return D2D1::ColorF((c >> 24) / 255.f, (c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f);
}

} // namespace

struct Painter::Tools {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::map<std::wstring, ComPtr<ID2D1Bitmap>> pictures;
    bool com = false;

    HRESULT open()
    {
        if (target)
            return S_OK;
        HRESULT hr = S_OK;
        if (!com) {
            hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
                return hr;
            com = true;
        }
        if (FAILED(hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.ReleaseAndGetAddressOf())) ||
            FAILED(hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                            reinterpret_cast<IUnknown**>(write.ReleaseAndGetAddressOf()))) ||
            FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(&imaging))) ||
            FAILED(hr = imaging->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)))
            return hr;
        const auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
        if (FAILED(hr = d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target)))
            return hr;
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        return target->CreateSolidColorBrush(D2D1::ColorF(0), &brush);
    }

    // The picture cut to the shape of the place and scaled once, then kept.
    ID2D1Bitmap* picture(const page::Op& op)
    {
        const UINT w = static_cast<UINT>(std::lround(op.w)), h = static_cast<UINT>(std::lround(op.h));
        if (!w || !h || w > 1024 || h > 1024)
            return nullptr;
        const auto key = op.file.wstring() + L"|" + std::to_wstring(w) + L"x" + std::to_wstring(h);
        if (const auto it = pictures.find(key); it != pictures.end())
            return it->second.Get();
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> scale;
        ComPtr<IWICFormatConverter> convert;
        ComPtr<ID2D1Bitmap> out;
        UINT iw = 0, ih = 0;
        if (FAILED(imaging->CreateDecoderFromFilename(op.file.c_str(), nullptr, GENERIC_READ,
                                                      WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&iw, &ih)) || !iw || !ih || iw > 4096 ||
            ih > 4096)
            return nullptr;
        const double fit = std::min(double(iw) / w, double(ih) / h);
        const INT cw = std::clamp<INT>(static_cast<INT>(std::lround(w * fit)), 1, static_cast<INT>(iw));
        const INT ch = std::clamp<INT>(static_cast<INT>(std::lround(h * fit)), 1, static_cast<INT>(ih));
        const WICRect part{(static_cast<INT>(iw) - cw) / 2, (static_cast<INT>(ih) - ch) / 2, cw, ch};
        if (FAILED(imaging->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(frame.Get(), &part)) ||
            FAILED(imaging->CreateBitmapScaler(&scale)) ||
            FAILED(scale->Initialize(clip.Get(), w, h, WICBitmapInterpolationModeFant)) ||
            FAILED(imaging->CreateFormatConverter(&convert)) ||
            FAILED(convert->Initialize(scale.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr,
                                       0, WICBitmapPaletteTypeCustom)) ||
            FAILED(target->CreateBitmapFromWicBitmap(convert.Get(), &out)))
            return nullptr;
        if (pictures.size() >= kPictures)
            pictures.clear();
        return pictures.emplace(key, out).first->second.Get();
    }

    HRESULT text(const page::Op& op)
    {
        ComPtr<IDWriteTextFormat> format;
        ComPtr<IDWriteTextLayout> layout;
        ComPtr<IDWriteInlineObject> dots;
        HRESULT hr = write->CreateTextFormat(L"Segoe UI", nullptr, static_cast<DWRITE_FONT_WEIGHT>(op.weight),
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, op.size, L"",
                                             &format);
        if (FAILED(hr))
            return hr;
        format->SetTextAlignment(op.align == 'r'   ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                 : op.align == 'c' ? DWRITE_TEXT_ALIGNMENT_CENTER
                                                   : DWRITE_TEXT_ALIGNMENT_LEADING);
        format->SetWordWrapping(op.lines > 1 ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        const float line = std::ceil(op.size * 1.32f);
        const float high = std::min(op.h, line * static_cast<float>(op.lines));
        if (FAILED(hr = format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, op.size * 1.03f)) ||
            FAILED(hr = write->CreateTextLayout(op.text.c_str(), static_cast<UINT32>(op.text.size()), format.Get(),
                                                op.w, high, &layout)))
            return hr;
        if (op.lines == 1) {
            // A word too long for its place gets smaller first, down to 70 %, then dots.
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(layout->GetMetrics(&m)) && m.widthIncludingTrailingWhitespace > op.w && m.width > 0) {
                const float f = std::max(.7f, op.w / m.widthIncludingTrailingWhitespace * .995f);
                layout->SetFontSize(op.size * f, {0, static_cast<UINT32>(op.text.size())});
            }
        }
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(format.Get(), &dots))) {
            const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            layout->SetTrimming(&trim, dots.Get());
        }
        brush->SetColor(tint(op.color));
        target->DrawTextLayout({op.x, op.y}, layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        return S_OK;
    }

    HRESULT one(const page::Op& op)
    {
        const auto box = D2D1::RectF(op.x, op.y, op.x + op.w, op.y + op.h);
        const float r = std::min({op.radius, op.w / 2, op.h / 2});
        const auto round = D2D1::RoundedRect(box, r, r);
        switch (op.kind) {
        case page::Op::Kind::fill: target->Clear(tint(op.color | 0xFF)); return S_OK;
        case page::Op::Kind::rect:
            brush->SetColor(tint(op.color));
            if (r > 0)
                target->FillRoundedRectangle(round, brush.Get());
            else
                target->FillRectangle(box, brush.Get());
            return S_OK;
        case page::Op::Kind::grad: {
            const D2D1_GRADIENT_STOP stops[]{{0.f, tint(op.color)}, {1.f, tint(op.color2)}};
            ComPtr<ID2D1GradientStopCollection> list;
            ComPtr<ID2D1LinearGradientBrush> fade;
            HRESULT hr = target->CreateGradientStopCollection(stops, 2, &list);
            if (SUCCEEDED(hr))
                hr = target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties({op.x, op.y}, {op.x, op.y + op.h}), list.Get(), &fade);
            if (SUCCEEDED(hr))
                target->FillRoundedRectangle(round, fade.Get());
            return hr;
        }
        case page::Op::Kind::image: {
            auto* picture_ = picture(op);
            if (!picture_) {
                // A missing picture must not take the page away.
                brush->SetColor(tint(0x8080803C));
                target->FillRoundedRectangle(round, brush.Get());
                return S_OK;
            }
            ComPtr<ID2D1BitmapBrush> fill;
            const HRESULT hr = target->CreateBitmapBrush(
                picture_, D2D1::BitmapBrushProperties(),
                D2D1::BrushProperties(op.opacity, D2D1::Matrix3x2F::Translation(op.x, op.y)), &fill);
            if (SUCCEEDED(hr))
                target->FillRoundedRectangle(round, fill.Get());
            return hr;
        }
        case page::Op::Kind::text: return text(op);
        }
        return E_INVALIDARG;
    }
};

Painter::Painter() : tools_(std::make_unique<Tools>()) {}
Painter::~Painter() = default;

bool Painter::draw(const page::Page& page, std::vector<uint8_t>& rgba, std::string& why)
{
    auto& t = *tools_;
    HRESULT hr = t.open();
    if (FAILED(hr)) {
        why = code("opening Direct2D", hr);
        t.target.Reset();
        return false;
    }
    t.target->BeginDraw();
    t.target->Clear(D2D1::ColorF(0, 1.f));
    HRESULT bad = S_OK;
    for (const auto& op : page.ops)
        if (FAILED(bad = t.one(op)))
            break;
    hr = t.target->EndDraw();
    if (FAILED(bad) || FAILED(hr)) {
        why = code("drawing", FAILED(bad) ? bad : hr);
        t.pictures.clear();
        t.target.Reset();
        return false;
    }
    std::vector<uint8_t> raw(size_t(W) * H * 4);
    if (FAILED(hr = t.bitmap->CopyPixels(nullptr, W * 4, static_cast<UINT>(raw.size()), raw.data()))) {
        why = code("reading the picture", hr);
        return false;
    }
    for (size_t i = 0; i < raw.size(); i += 4) {
        std::swap(raw[i], raw[i + 2]);
        raw[i + 3] = 255;
    }
    rgba = std::move(raw);
    return true;
}

bool save_png(const wchar_t* path, const std::vector<uint8_t>& rgba, std::string& why)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    auto bgr = std::vector<uint8_t>(size_t(W) * H * 3);
    for (size_t i = 0; i < size_t(W) * H; ++i) {
        bgr[i * 3] = rgba[i * 4 + 2];
        bgr[i * 3 + 1] = rgba[i * 4 + 1];
        bgr[i * 3 + 2] = rgba[i * 4];
    }
    GUID format = GUID_WICPixelFormat24bppBGR;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (SUCCEEDED(hr)) hr = f->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path, GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    if (SUCCEEDED(hr)) hr = enc->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = enc->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(W, H);
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr)) hr = frame->WritePixels(H, W * 3, static_cast<UINT>(bgr.size()), bgr.data());
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = enc->Commit();
    if (FAILED(hr)) why = code("writing the PNG", hr);
    return SUCCEEDED(hr);
}

} // namespace paint
