#pragma once
#include <shcore.h>
#include <shlwapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
namespace Live {
namespace ui = winrt::Windows::UI::Composition;
namespace media = winrt::Windows::Media::Playback;
using Stream = winrt::Windows::Storage::Streams::IRandomAccessStream;
struct Player {
    media::MediaPlayer player{nullptr};
    media::MediaPlayerSurface surface{nullptr};
    ui::SpriteVisual visual{nullptr};
    ui::ContainerVisual root{nullptr};
    std::shared_ptr<std::atomic<int>> status;
    bool playing() const { return bool(player); }
    void stop() noexcept {
        try {
            if (visual && root) root.Children().Remove(visual);
        } catch (...) {
        }
        try {
            if (player) player.Close();
        } catch (...) {
        }
        try {
            if (surface) surface.Close();
        } catch (...) {
        }
        player = nullptr;
        surface = nullptr;
        visual = nullptr;
        root = nullptr;
        status.reset();
    }
    ~Player() { stop(); }
    void layout(float w, float h) noexcept {
        if (!visual) return;
        try {
            visual.Size({w, h});
        } catch (...) {
            *status = -1;
        }
    }
    bool start(const LiveClip &clip, float w, float h) noexcept {
        stop();
        try {
            Stream stream{nullptr};
            Mapped map(clip.path);
            auto length = clip.length ? clip.length : map.size;
            if (!map.bytes || clip.offset > map.size || length > map.size - clip.offset ||
                length > (128u << 20))
                return false;
            ComPtr<IStream> mem;
            mem.Attach(SHCreateMemStream(map.bytes + clip.offset, UINT(length)));
            if (!mem) return false;
            winrt::check_hresult(CreateRandomAccessStreamOverStream(
                mem.Get(), BSOS_DEFAULT, winrt::guid_of<Stream>(), winrt::put_abi(stream)));
            ui::Visual parent{nullptr};
            winrt::copy_from_abi(parent, bz_root());
            root = parent.as<ui::ContainerVisual>();
            auto comp = parent.Compositor();
            player = media::MediaPlayer();
            player.AutoPlay(false);
            auto state = status = std::make_shared<std::atomic<int>>(0);
            player.MediaEnded([state](auto const &, auto const &) { *state = 2; });
            player.MediaFailed([state](auto const &, auto const &) { *state = -1; });
            player.MediaOpened([state](auto const &, auto const &) { *state = 1; });
            player.Source(winrt::Windows::Media::Core::MediaSource::CreateFromStream(stream, L"video/mp4"));
            player.SetSurfaceSize({w, h});
            surface = player.GetSurface(comp);
            auto brush = comp.CreateSurfaceBrush(surface.CompositionSurface());
            brush.Stretch(ui::CompositionStretch::Uniform);
            visual = comp.CreateSpriteVisual();
            visual.Brush(brush);
            layout(w, h);
            root.Children().InsertAtTop(visual);
            player.Play();
            return true;
        } catch (...) {
            stop();
            return false;
        }
    }
};
} // namespace Live
