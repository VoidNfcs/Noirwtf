#pragma once
// spotify_now.h — shared interface between menu.cpp and spotify.cpp
// Provides access to the Spotify track info and album-art texture that
// menu.cpp polls via the Spotify window title + Chromium cache.

#include <string>
#include <d3d11.h>

namespace spotify_now
{
    struct Track
    {
        std::string artist;
        std::string title;
        bool        playing  = false;
        std::string art_path;
    };

    // Returns a snapshot of the current track (thread-safe).
    Track get();

    // Returns (and caches) the D3D11 SRV for the current cover art.
    // Must be called from the render thread.
    ID3D11ShaderResourceView* get_art_srv(const std::string& path);

    // Starts the background polling thread (idempotent).
    void ensure_started();
}
