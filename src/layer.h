#pragma once
#include <d2d1_3.h>
#include <d2d1effects.h>

inline ComPtr<ID3D11Device> graphicsDevice(ID2D1DeviceContext *dc) {
    ComPtr<ID2D1Device> base;
    dc->GetDevice(&base);
    ComPtr<ID2D1Device2> dev;
    ComPtr<IDXGIDevice> dx;
    ComPtr<ID3D11Device> gpu;
    if (base && SUCCEEDED(base.As(&dev)) && SUCCEEDED(dev->GetDxgiDevice(&dx))) dx.As(&gpu);
    return gpu;
}
struct Layer {
    std::vector<BYTE> profile;
    // Read back just one WARP layer at handoff; mapped pitch can exceed width * 4.
    bool migrate(ID2D1DeviceContext *warp, ID2D1DeviceContext *gpu, const Layer &old) {
        if (!old.image) return true;
        auto size = old.image->GetPixelSize();
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                             old.image->GetPixelFormat(), 96, 96);
        ComPtr<ID2D1Bitmap1> staging;
        D2D1_MAPPED_RECT map{};
        if (FAILED(warp->CreateBitmap(size, nullptr, 0, props, &staging)) ||
            FAILED(staging->CopyFromBitmap(nullptr, old.image.Get(), nullptr)) ||
            FAILED(staging->Map(D2D1_MAP_OPTIONS_READ, &map)))
            return false;
        props.bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
        HRESULT hr = gpu->CreateBitmap(size, map.bits, map.pitch, props, &image);
        if (FAILED(staging->Unmap()) || FAILED(hr)) return false;
        x = old.x;
        y = old.y;
        w = old.w;
        h = old.h;
        totalW = old.totalW;
        totalH = old.totalH;
        applyProfile(gpu, old.profile);
        return bool(color) == bool(old.color);
    }
    ComPtr<ID2D1Bitmap1> image;
    ComPtr<ID2D1Effect> color;
    std::vector<ComPtr<ID2D1Bitmap1>> levels;
    UINT x{}, y{}, w{}, h{}, totalW{}, totalH{};
    bool build(ID2D1DeviceContext *dc, const Frame &f) {
        auto props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (!f.linear.empty()) {
            props.pixelFormat.format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            if (FAILED(dc->CreateBitmap(D2D1::SizeU(f.w, f.h), f.linear.data(), f.w * 16, props, &image)))
                return false;
        } else if (f.texture) {
            if (FAILED(dc->CreateBitmapFromDxgiSurface(f.texture.Get(), props, &image))) return false;
        } else if (f.bgra.empty() ||
                   FAILED(dc->CreateBitmap(D2D1::SizeU(f.w, f.h), f.bgra.data(), 4 * f.w, props, &image)))
            return false;
        x = f.x;
        y = f.y;
        w = f.w;
        h = f.h;
        totalW = f.fullW;
        totalH = f.fullH;
        applyProfile(dc, f.icc);
        return true;
    }
    void applyProfile(ID2D1DeviceContext *dc, const std::vector<BYTE> &icc) {
        if (icc.size() >= 128 && !memcmp(icc.data() + 16, "RGB ", 4) && !memcmp(icc.data() + 36, "acsp", 4)) {
            ComPtr<ID2D1ColorContext> src, dst;
            ComPtr<ID2D1Effect> effect;
            if (SUCCEEDED(
                    dc->CreateColorContext(D2D1_COLOR_SPACE_CUSTOM, icc.data(), UINT(icc.size()), &src)) &&
                SUCCEEDED(dc->CreateColorContext(D2D1_COLOR_SPACE_SRGB, nullptr, 0, &dst)) &&
                SUCCEEDED(dc->CreateEffect(CLSID_D2D1ColorManagement, &effect)) &&
                SUCCEEDED(effect->SetValue(D2D1_COLORMANAGEMENT_PROP_SOURCE_COLOR_CONTEXT, src.Get())) &&
                SUCCEEDED(effect->SetValue(D2D1_COLORMANAGEMENT_PROP_DESTINATION_COLOR_CONTEXT, dst.Get()))) {
                effect->SetInput(0, image.Get());
                color = effect;
            }
        }
    }
    // Build only requested half-size levels on the same D2D device; one extra chain per active layer.
    ID2D1Bitmap1 *sample(ID2D1DeviceContext *dc, float ratio) {
        auto current = image.Get();
        size_t i = 0;
        while (ratio < 0.5f && i < 7) {
            auto size = current->GetPixelSize();
            if (size.width < 2 || size.height < 2) break;
            if (i == levels.size()) {
                const UINT a = (size.width + 1) / 2, b = (size.height + 1) / 2;
                auto props =
                    D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, current->GetPixelFormat(), 96, 96);
                ComPtr<ID2D1Bitmap1> level;
                if (FAILED(dc->CreateBitmap(D2D1::SizeU(a, b), nullptr, 0, props, &level))) break;
                ComPtr<ID2D1Image> old;
                dc->GetTarget(&old);
                float px, py;
                dc->GetDpi(&px, &py);
                dc->SetTarget(level.Get());
                dc->SetDpi(96, 96);
                dc->Clear(D2D1::ColorF(0, 0.f));
                dc->DrawBitmap(current, D2D1::RectF(0, 0, float(a), float(b)), 1,
                               D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                dc->SetTarget(old.Get());
                dc->SetDpi(px, py);
                levels.push_back(level);
            }
            current = levels[i++].Get();
            ratio *= 2;
        }
        return current;
    }
    void draw(ID2D1DeviceContext *dc, float left, float top, float a, float b, float dpi) {
        if (!image) return;
        float sx = a / totalW, sy = b / totalH;
        left += sx * x;
        top += sy * y;
        auto bitmap = image.Get();
        float ratio = sx * dpi;
        for (auto &level : levels) {
            if (ratio >= .5f) break;
            bitmap = level.Get();
            ratio *= 2;
        }
        if (color) {
            // ColorManagement uses graph pixels, not bitmap DIPs. Render the effect at
            // 96 DPI and express its destination in physical pixels exactly once.
            auto size = bitmap->GetPixelSize();
            float px, py;
            dc->GetDpi(&px, &py);
            D2D1_MATRIX_3X2_F old;
            dc->GetTransform(&old);
            auto physical = old;
            physical._31 *= px/96;
            physical._32 *= py/96;
            dc->SetDpi(96, 96);
            color->SetInput(0, bitmap);
            dc->SetTransform(
                D2D1::Matrix3x2F::Scale(w * sx * px / (96 * size.width), h * sy * py / (96 * size.height)) *
                D2D1::Matrix3x2F::Translation(left * px / 96, top * py / 96) * physical);
            dc->DrawImage(color.Get());
            dc->SetTransform(old);
            dc->SetDpi(px, py);
        } else
            dc->DrawBitmap(bitmap, D2D1::RectF(left, top, left + sx * w, top + sy * h), 1,
                           D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
};
