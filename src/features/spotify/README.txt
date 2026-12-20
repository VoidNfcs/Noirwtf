Spotify overlay — drop-in source pack
=====================================

This folder is the Spotify overlay extracted from the ImGui + DirectX 11 project.
It is NOT a standalone .exe. Your friend needs an existing D3D11 + ImGui app
to drop these files into.

What you get
------------
spotify.h / spotify.cpp
    Floating pill widget. Reads now-playing via Windows SMTC (WinRT),
    loads album art with WIC, draws title/artist/progress/logo, fetches
    synced lyrics from lrclib.net.

Lyrics.h / Lyrics.cpp
    LRC parser + HTTPS fetch (WinHTTP). Needs nlohmann json.

spotify_now.h
    Legacy interface. Real implementation is in glue/menu_spotify.cpp
    (polls Spotify.exe window title + Chromium cache for cover art).

g_spotify_logo.h
g_sp_play.h  g_sp_pause.h  g_sp_next.h  g_sp_prev.h
    Embedded PNG byte arrays for the logo and transport icons.

glue/menu_spotify.cpp
    Menu-side island: textures, fonts, seek bar, prev/play/next.
    Paste these pieces into your menu.cpp (or equivalent).

glue/render_spotify.cpp
    Init / tick / render / shutdown + click-through hit testing.
    Paste these pieces into your render loop.

How to wire it
--------------
1. Add spotify.cpp and Lyrics.cpp to the project.
2. Enable C++/WinRT (Windows.Media.Control).
3. Link: windowsapp.lib  shcore.lib  windowscodecs.lib  winhttp.lib
4. Call spotify::init(device, context) after D3D11 is ready.
5. Every frame: spotify::tick()
   When the floating overlay should show: spotify::enabled = true; spotify::render();
6. Call spotify::shutdown() on teardown.
7. Optionally paste the menu island from glue/menu_spotify.cpp.

spotify.cpp currently includes <menu/menu_theme.h>, <settings.h>, and
<render/render.h>. MenuTheme::Fonts::SemiBold is optional (falls back to
the default ImGui font). Stub or retarget those includes for your project.

Dependencies
------------
- Windows 10/11, C++17 or later
- Direct3D 11 + ImGui
- C++/WinRT
- nlohmann json (for Lyrics.cpp)
- Spotify (or any SMTC media session) running
