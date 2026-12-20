#pragma once
// Signed permutation of the two axes, applied AFTER the decoder's EXIF orientation.
// The decoded pixels, cache keys and ROI coordinates stay in source space.
struct Orientation {
    bool swap{};
    int sx = 1, sy = 1;
    void turn(bool clockwise) {
        swap = !swap;
        std::swap(sx, sy);
        (clockwise ? sx : sy) *= -1;
    }
    bool original() const { return !swap && sx == 1 && sy == 1; }
    D2D1::Matrix3x2F matrix(float x, float y, float a, float b) const {
        return {float(swap ? 0 : sx), float(swap ? sy : 0), float(swap ? sx : 0),
                float(swap ? 0 : sy), x + (sx < 0 ? a : 0), y + (sy < 0 ? b : 0)};
    }
    View source(View r) const {
        if (sx < 0) std::tie(r.x0, r.x1) = std::pair{1.f - r.x1, 1.f - r.x0};
        if (sy < 0) std::tie(r.y0, r.y1) = std::pair{1.f - r.y1, 1.f - r.y0};
        if (swap) {
            std::swap(r.x0, r.y0);
            std::swap(r.x1, r.y1);
        }
        return r;
    }
};
