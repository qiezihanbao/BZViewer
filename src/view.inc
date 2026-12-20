// Shared geometry for the main canvas, magnified detail layer and overview.
Orientation orientation;
UINT viewWidth() const { return orientation.swap ? height : width; }
UINT viewHeight() const { return orientation.swap ? width : height; }
ComPtr<ID2D1BitmapBrush> grid;
void backdrop(float x, float y, float a, float b) {
    int mode = prefs.opt[Backdrop];
    if (!mode) return;
    auto rect = RectF(x, y, x + a, y + b);
    if (mode == 1) {
        // Tile four pixels rather than issuing thousands of fill commands on each drag.
        if (!grid) {
            constexpr UINT pixels[] = {0xffb8b8b8, 0xffe8e8e8, 0xffe8e8e8, 0xffb8b8b8};
            ComPtr<ID2D1Bitmap> tile;
            auto props = BitmapProperties(
                PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            ID2D1RenderTarget *rt = dc;
            if (FAILED(rt->CreateBitmap(SizeU(2, 2), pixels, 8, props, &tile))) return;
            auto repeat = BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
                                                D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            if (FAILED(rt->CreateBitmapBrush(tile.Get(), repeat, &grid))) return;
        }
        float cell = std::max(1.f, std::round(10.f * dpi)) / dpi;
        grid->SetTransform(Matrix3x2F::Scale(cell, cell) * Matrix3x2F::Translation(x, y));
        dc->FillRectangle(rect, grid.Get());
    } else {
        ink->SetColor(uiColor(mode == 2 ? 0xffffff : 0));
        dc->FillRectangle(rect, ink.Get());
    }
}
void drawPhoto(float x, float y, float a, float b, bool withDetail) {
    backdrop(x, y, a, b);
    dc->SetTransform(orientation.matrix(x, y, a, b));
    if (orientation.swap) std::swap(a, b);
    base.draw(dc, 0, 0, a, b, dpi);
    if (withDetail && detail.image) detail.draw(dc, 0, 0, a, b, dpi);
    dc->SetTransform(Matrix3x2F::Identity());
}
void transformPhoto(Cmd c) {
    if (GetCapture() == hwnd) ReleaseCapture();
    if (c == RestoreView) {
        orientation = {};
        reset();
    } else {
        if (c == TurnRight || c == TurnLeft) {
            orientation.turn(c == TurnRight);
            std::swap(dx, dy);
            (c == TurnRight ? dx : dy) *= -1;
        } else if (c == TurnAround) {
            orientation.sx *= -1;
            orientation.sy *= -1;
            dx = -dx;
            dy = -dy;
        } else {
            (c == MirrorX ? orientation.sx : orientation.sy) *= -1;
            (c == MirrorX ? dx : dy) *= -1;
        }
        if (fit) zoom = fitted();
        if (readMode) {
            zoom = std::clamp(w * dpi / viewWidth(), std::min(.01f, fitted()), 32.f);
            dx = 0;
            dy = std::max(0.f, (viewHeight() * zoom / dpi - area()) / 2);
        }
        clampPan();
    }
    SetTimer(hwnd, Refine, 100, nullptr);
    hint(label(c));
}
