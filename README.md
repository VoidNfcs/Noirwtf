# Noir

Aplikasi desktop **Windows C++20** (overlay DirectX 11 + ImGui) dengan sistem lisensi serial key serta backend **Next.js 16 + PostgreSQL (NeonDB)** untuk toko dan manajemen lisensi.

Repo ini terdiri dari dua bagian utama:

| Bagian | Lokasi | Keterangan |
|---|---|---|
| Client C++ | root (`src/`, `main.cpp`, `ext/`, `res/`) | Aplikasi Windows x64, overlay menu, validasi lisensi online, auto-update offsets |
| Server | `server/` | Landing toko, pembayaran QRIS (Premku), dashboard admin, REST API lisensi |

**Production server:** <https://noirwtf.vercel.app/> (`GET /health`)

Detail lengkap server (endpoint, alur pembayaran, deploy) ada di [`server/README.md`](server/README.md).

---

## Fitur

### Client
- **License gate fail-closed** - setiap startup memvalidasi serial key + HWID perangkat ke `POST /api/v1/validate`. Tidak ada bypass offline; `key.dat` hanya untuk auto-fill.
- **Attach otomatis ke Roblox** - mencari window Roblox, menjalankan Roblox bila belum terbuka, attach ke proses, dan menutup aplikasi saat Roblox keluar.
- **Auto-update offsets** - cek manifest, bandingkan versi, unduh offsets baru, simpan cache lokal (`%LOCALAPPDATA%\noir\offsets`), fallback ke offsets bawaan bila gagal.
- **Visual** - ESP, native chams & highlight chams, lighting (skybox, fog, shadows, exposure, dll), radar, skinchanger, avatar manager, name spoof, hit effects.
- **Combat** - aimbot, silent aim, triggerbot, dan berbagai fitur rage (autokill, desync, fling, magic bullet, rapid fire, hitsound, dll).
- **Movement & exploits** - bhop, fly, speed, jump, gravity, tickrate, freecam, anim changer, anti-AFK, korblox, dll.
- **Utility** - explorer (bytecode, decompiler, texture), Spotify overlay, config system, keybinds, console, game support (Lumber Tycoon 2).
- **Menu overlay** - ImGui + `lazyui` dengan tema noir, font/icon kustom, dan runtime data terpusat.

### Server (`server/`)
- **Landing toko (`/`)** - price list dari database, trial gratis (1 key per IP), tombol download.
- **Pembayaran QRIS via Premku** - checkout membuat deposit QRIS, polling status aman (single-flight + throttle), key terbit otomatis setelah `paid`. Fallback ke QRIS mock bila `PREMKU_API_KEY` kosong.
- **Download terproteksi (`/download`)** - key dicek ada, tidak di-revoke, dan belum expired sebelum redirect ke file mod.
- **Dashboard admin (`/admin`)** - kelola keys, orders, plans/harga, settings, dan statistik.
- **REST API lisensi** - `POST /api/v1/validate` plus endpoint admin (`/api/v1/admin/*`) dengan autentikasi `ADMIN_TOKEN`.
- **Database otomatis** - schema dan seed plans dibuat otomatis saat query pertama (`pg` Pool ke PostgreSQL/Neon).
- **Production-ready** - rate limiter per IP, CORS opsional, body limit, security headers, siap deploy ke Vercel (region `sin1`).

---

## Tech stack

| Layer | Teknologi |
|---|---|
| Client | C++20, Win32, DirectX 11, ImGui, FreeType, WinHTTP, bcrypt, BLAKE3, zstd, libcurl |
| Build client | Visual Studio (`noir.sln` / `noir.vcxproj`, toolset v145, Windows SDK 10) |
| Server | Next.js 16 (App Router), React 19, Tailwind CSS 4, Node.js >= 22 |
| Database | PostgreSQL / NeonDB (`pg` driver, connection pool) |
| Payment | Premku API Deposit (QRIS) dengan fallback QRIS mock |
| Deploy | Vercel (`server/`, region `sin1`) |
| Test | Smoke test end-to-end (`server/test/smoke.mjs`) + `admin-check.mjs` (Playwright) |

---

## Struktur repository

```text
Noirbeta/
├── main.cpp                    # Entry point client: startup, license gate, attach Roblox, updater, loop
├── noir.sln                    # Visual Studio solution
├── noir.vcxproj                # Project C++ (x64, Debug/Release, C++20)
├── .gitignore                  # Artefak build Visual Studio/C++ (.vs, build, dist, *.obj, dll)
│
├── src/                        # Source code client C++
│   ├── runtime_paths.hpp       # Lokasi runtime data (%LOCALAPPDATA%\noir atau mode portable)
│   ├── settings.h              # State/toggle fitur & menu
│   ├── Offsets/
│   │   ├── Offsets.hpp         # Definisi offset Roblox
│   │   ├── FFlags.hpp          # Daftar FFlag
│   │   ├── OffsetLoader.hpp    # Load/validasi offsets.json
│   │   └── AutoUpdater.hpp     # Cek manifest & unduh offsets baru
│   ├── features/               # Semua fitur aplikasi
│   │   ├── license/            # Validasi key online, HWID, UI login (license.cpp/.h, license_ui.*)
│   │   ├── aimbot/ silentaim/ triggerbot/ rage/
│   │   ├── esp/ esp_preview/ radar/
│   │   ├── native_chams/ highlight_chams/
│   │   ├── lighting/           # ambient, clocktime, exposure, fog, lightning, shadows, skybox, skyshader
│   │   ├── movement/           # bhop, fly, freecam, gravity, jump, speed, tickrate
│   │   ├── exploits/           # animchanger, antiafk, client, displayfps, freezeplayer, headless, korblox
│   │   ├── explorer/           # bytecode, decompiler, texture
│   │   ├── avatarmanager/ skinchanger/ namespoof/ spotify/
│   │   └── config/ keybind/ console/
│   ├── memory/                 # Memory access, syscall gate, evasion, indirect asm
│   ├── sdk/                    # SDK Roblox & math
│   ├── cache/                  # Cache entity, bodyparts, custom entities
│   ├── game/                   # Game state & rescan
│   ├── gamesupport/            # Dukungan game spesifik (LumberTycoon2)
│   ├── render/                 # Renderer DirectX 11, texture, 3D viewer (OBJ/MTL, thumbnail API)
│   ├── ui/                     # Menu ImGui, font, asset, theme
│   ├── lazyui/                 # Runtime UI: blur, image, komponen
│   └── wallcheck/              # Visibility check (OBB)
│
├── ext/                        # Dependency pihak ketiga (sudah dibundel)
│   ├── imgui/                  # Dear ImGui + backends
│   ├── ft/                     # FreeType (header + lib)
│   ├── Clipper2Lib/            # Clipper2
│   ├── json/                   # nlohmann/json
│   ├── blake3/ xxhash/ zstd/   # Hashing & kompresi
│   ├── libs/                   # Library prebuilt (blake3.lib, zstd_static.lib)
│   ├── font/ dicons/           # Font & icon
│   └── ...
│
├── res/                        # Resource Windows: app.manifest, noir.ico, resource.rc
│
└── server/                     # Backend Next.js + PostgreSQL
    ├── package.json            # Script dev/build/start/lint/keygen/test/admin-check
    ├── vercel.json             # Konfigurasi deploy Vercel (region sin1)
    ├── next.config.mjs         # Config Next.js (cacheComponents, external pg, tailwind)
    ├── .env.example            # Contoh environment variable (tanpa secret)
    ├── README.md               # Dokumentasi lengkap server
    ├── scripts/keygen.js       # CLI generator key
    ├── test/smoke.mjs          # End-to-end smoke test
    ├── admin-check.mjs         # Pengecekan UI admin/toko via Playwright
    ├── public/download/        # (kosong) zip mod tidak di-commit, di-host terpisah
    ├── public/<key>.txt        # Verification key IndexNow (Bing/Yandex/Naver)
    └── src/
        ├── app/
        │   ├── layout.js               # Metadata global, font, viewport
        │   ├── page.js                 # Landing toko + FAQ + JSON-LD
        │   ├── pay/page.js             # Halaman pembayaran QRIS + key
        │   ├── pay/layout.js           # Metadata noindex pembayaran
        │   ├── download/page.js        # Halaman download + info key
        │   ├── admin/page.js           # Dashboard admin
        │   ├── admin/layout.js         # Metadata noindex admin
        │   ├── health/route.js         # Health check
        │   ├── robots.js               # robots.txt
        │   ├── sitemap.js              # sitemap.xml
        │   ├── manifest.js             # manifest.webmanifest
        │   ├── opengraph-image.js      # OG image 1200x630
        │   ├── twitter-image.js        # Twitter card image 1200x630
        │   └── api/
        │       ├── v1/validate/        # Validasi lisensi untuk client C++
        │       ├── v1/admin/           # keys, orders, plans, settings, stats, demo-token
        │       ├── trial/              # Trial gratis per IP
        │       ├── checkout/           # Buat order + QRIS Premku
        │       ├── orders/sync/        # Polling status pembayaran (aman dari race)
        │       ├── orders/cancel/      # Batalkan order pending
        │       ├── mock-pay/           # Fallback QRIS mock (dev/test)
        │       ├── download/           # Download tervalidasi key
        │       └── (fallback)/         # 404 JSON untuk route tak dikenal
        ├── components/
        │   ├── store/                  # StoreProvider, modal checkout, QR Premku, header
        │   └── admin/                  # Tabel keys/orders/plans, dialog, settings, token gate
        └── lib/
            ├── config.js db.js         # Env & koneksi PostgreSQL + schema/seed
            ├── keys.js key-repo.js     # Generate/normalisasi/query key
            ├── orders.js premku.js     # Lifecycle order + integrasi Premku
            ├── plans.js settings.js trials.js download.js
            ├── admin-api.js admin-auth.js admin-route.js admin-client.js
            ├── rate-limit.js http.js stats.js format.js
            ├── seo.js og-image.js          # Konstanta SEO + renderer OG/Twitter image
            └── ...
```

Tabel database: `keys`, `plans`, `orders`, `trials`, `settings` (dibuat otomatis saat query pertama).

---

## Arsitektur & alur

### 1. Startup client C++ (`main.cpp`)
1. Set working directory ke folder `.exe`, migrasi data layout lama, load config eksternal (`external_config`).
2. Ambil **HWID** (SHA-256 `MachineGuid`) -> validasi serial key ke `https://noirwtf.vercel.app/api/v1/validate` dengan body `{ key, hwid }`.
3. Bila key tersimpan gagal/kosong, tampilkan **overlay license gate** untuk input key. Semua kegagalan (timeout, non-200, respons tidak valid) = gagal (fail-closed).
4. Cari window Roblox; bila belum ada, jalankan Roblox otomatis, lalu attach ke prosesnya.
5. Jalankan **AutoUpdater** offsets (manifest -> versi -> unduh -> cache), lalu `OffsetLoader::LoadOffsets()`.
6. Jalankan fitur, overlay menu, dan loop utama. Aplikasi menutup otomatis saat Roblox keluar.

### 2. Validasi lisensi
```text
Client C++ ──POST /api/v1/validate {key, hwid}──> Next.js API ──> PostgreSQL (Neon)
     <── {success, expires_at, ...} / error ──────
```
- Serial key diformat `NOIR-XXXX-XXXX` (prefix mengikuti `KEY_PREFIX`).
- Server mengecek key ada, tidak di-revoke, belum expired, dan HWID cocok/terdaftar.

### 3. Pembelian & pembayaran
```text
Landing (/) -> POST /api/checkout -> order pending + QRIS Premku -> /pay?order=...
  -> polling POST /api/orders/sync (single-flight + throttle) -> paid -> key terbit otomatis
```
- Tanpa `PREMKU_API_KEY`, checkout memakai QRIS mock (`POST /api/mock-pay`) untuk development/test.
- Tombol tutup modal saat order masih pending meminta konfirmasi dan memanggil `POST /api/orders/cancel`.

### 4. Data runtime client
- Default: `%LOCALAPPDATA%\noir\` (`offsets/`, `configs/`, `logs/`).
- **Portable mode**: buat file `portable` atau `portable.txt` di folder `.exe`, maka data disimpan di folder yang sama.

---

## Build & menjalankan client

**Prasyarat**
- Windows 10/11 x64
- Visual Studio dengan toolset **MSVC v145** dan **Windows SDK 10**
- Tidak perlu install dependency manual - semua library sudah ada di `ext/`

**Langkah**
1. Buka `noir.sln` di Visual Studio.
2. Pilih konfigurasi **Release | x64** (atau Debug | x64).
3. Build solution.
   - Output Release: `dist\noir.exe`
   - Output Debug: `build\noir.exe`
4. Jalankan `noir.exe`. Folder `build/`, `dist/`, `.vs/`, dan `*.vcxproj.user` dibuat ulang otomatis dan sudah di-ignore git.

**Konfigurasi URL server (compile-time)**

Default di `src/features/license/license.cpp` dan `license.h` sudah mengarah ke production:

```cpp
#define NOIR_LICENSE_SERVER_URL "https://noirwtf.vercel.app"
#define NOIR_KEY_PREFIX "NOIR"
```

Untuk override saat build, tambahkan preprocessor definition di `noir.vcxproj` (mis. `NOIR_LICENSE_SERVER_URL="http://127.0.0.1:3000"` untuk development lokal). Tidak ada override runtime; perubahan URL perlu build ulang.

---

## Menjalankan server (lokal)

**Prasyarat:** Node.js >= 22 (disarankan 24+), npm, database PostgreSQL/Neon.

```powershell
cd server
npm install
Copy-Item .env.example .env
# edit .env: isi DATABASE_URL, ADMIN_TOKEN, dan PREMKU_API_KEY (opsional)
npm run dev
```

Cek kesehatan:

```powershell
curl.exe http://127.0.0.1:3000/health
# {"success":true,"status":"ok","uptime":1,"admin_enabled":true,"rate_limit":true,"payment_provider":"premku"}
```

Script yang tersedia di `server/package.json`:

| Script | Fungsi |
|---|---|
| `npm run dev` | Development server (hot reload) |
| `npm run build` | Build production |
| `npm start` | Jalankan hasil build |
| `npm run lint` | ESLint |
| `npm run keygen` | Generate serial key lewat CLI |
| `npm test` | Smoke test end-to-end (`test/smoke.mjs`) |
| `npm run admin-check` | Pengecekan UI admin/toko via Playwright |

### Environment variables (`server/.env`)

| Variable | Default | Keterangan |
|---|---|---|
| `DATABASE_URL` | _(wajib)_ | Connection string PostgreSQL/Neon (gunakan endpoint pooler) |
| `PORT` | `3000` | Port HTTP server |
| `ADMIN_TOKEN` | _(kosong)_ | Token admin; kosong = endpoint admin & dashboard dimatikan |
| `KEY_PREFIX` | `NOIR` | Prefix serial key |
| `RATE_LIMIT_MAX` | `0` | Batas request per IP per window (`0` = mati; `.env.example` memakai `30`) |
| `RATE_LIMIT_WINDOW_MS` | `60000` | Panjang window rate limit |
| `TRUST_PROXY` | `0` | Set `1` di Vercel / reverse proxy agar IP client terbaca benar |
| `CORS_ORIGIN` | _(kosong)_ | Opsional, origin dashboard lain (pisahkan dengan koma) |
| `PREMKU_API_KEY` | _(kosong)_ | API key Premku; kosong = fallback QRIS mock |
| `PREMKU_SYNC_MIN_INTERVAL_MS` | `5000` | Jeda minimum cek status pembayaran ke Premku untuk order yang sama |

Jangan pernah meng-commit `server/.env` - file itu sudah di-ignore dan hanya `.env.example` yang ikut repo.

### Endpoint utama

| Method & Path | Keterangan |
|---|---|
| `POST /api/v1/validate` | Validasi serial key + HWID (dipakai client C++) |
| `GET /health` | Status server, `payment_provider` (`premku` / `mock`) |
| `POST /api/trial` | Ambil trial gratis (1x per IP) |
| `POST /api/checkout` | Buat order & QRIS |
| `POST /api/orders/sync` | Sinkronisasi status pembayaran order |
| `POST /api/orders/cancel` | Batalkan order pending |
| `GET /api/download?key=...` | Redirect ke file mod bila key valid |
| `/api/v1/admin/*` | CRUD keys, orders, plans, settings, stats (butuh `ADMIN_TOKEN`) |

Dokumentasi lengkap request/response ada di [`server/README.md`](server/README.md).

---

## Deployment

Production berjalan di Vercel:

- **URL:** <https://noirwtf.vercel.app/>
- **Project Vercel:** `noirwtf` (Root Directory = `server`)
- **Region:** `sin1` (Singapore, dekat NeonDB `ap-southeast-1`)
- **Build:** `npm ci` + `npm run build`, framework Next.js

**Environment variables di Vercel (Production, disimpan sebagai Secret):**

`DATABASE_URL`, `ADMIN_TOKEN`, `KEY_PREFIX`, `RATE_LIMIT_MAX`, `RATE_LIMIT_WINDOW_MS`, `PREMKU_API_KEY`, `PREMKU_SYNC_MIN_INTERVAL_MS`, `TRUST_PROXY=1`.

**Catatan deploy**
- Saat import repo ke Vercel, set **Root Directory = `server`**. Jangan import root repo sebagai project Next.js.
- Variabel `.env` lokal tidak ikut ter-deploy; isi ulang di dashboard Vercel.
- Build lokal dijalankan lewat `npx vercel deploy --prod --yes` dari folder `server` (jika CLI sudah ter-link).
- File zip mod (`public/download/*.zip`, ~144 MB) tidak di-commit ke git dan tidak ikut Vercel; upload ke hosting/CDN terpisah lalu isi URL absolutnya di admin -> **Settings -> File download**.
- Jika **IP Whitelist** Premku aktif, pastikan IP egress server/Vercel diizinkan.
- `public/offsets.json` (bila ada) ikut ter-deploy; untuk domain kustom arahkan DNS ke Vercel.

### SEO
- Metadata global di `server/src/app/layout.js` (title template, description, keywords, Open Graph, Twitter, robots/googlebot, manifest, theme color) dan konstanta terpusat di `src/lib/seo.js` (`SITE_URL` default `https://noirwtf.vercel.app`, bisa di-override lewat `NEXT_PUBLIC_SITE_URL`).
- `opengraph-image.js` dan `twitter-image.js` menghasilkan gambar 1200x630; `robots.js` mengizinkan `/` dan memblokir `/api/`, `/admin`, `/pay`, `/health`; `sitemap.js` mendaftarkan `/` dan `/download`.
- Landing page memuat JSON-LD `WebSite`, `Organization`, `SoftwareApplication` (offers dari paket aktif), dan `FAQPage`. `/admin` dan `/pay` memakai metadata `noindex`.
- Verifikasi Google Search Console / Bing Webmaster Tools didukung lewat env `GOOGLE_SITE_VERIFICATION` / `BING_SITE_VERIFICATION` di Vercel, lalu submit `https://noirwtf.vercel.app/sitemap.xml`.
- URL baru di-submit ke IndexNow (`api.indexnow.org`) memakai key di `server/public/<key>.txt` setiap kali konten penting berubah.

---

## Keamanan & catatan

- **Jangan commit secret**: `server/.env`, token, API key, dan connection string asli tidak boleh masuk repo. Root `.gitignore` dan `server/.gitignore` sudah mengecualikan artefak build, `node_modules`, `.next`, `.env*` (kecuali `.env.example`), `server/data/`, screenshot, dan zip mod.
- **Client fail-closed**: kegagalan validasi lisensi (timeout, error server, format salah) selalu menolak akses.
- **Admin**: gunakan `ADMIN_TOKEN` yang panjang dan random. Kosong = admin nonaktif.
- **Rate limit** in-memory per instance; di serverless sifatnya pengaman lunak, tambahkan limit di Vercel Firewall/WAF untuk proteksi ketat.
- **QRIS mock** hanya untuk development/smoke test. Untuk produksi isi `PREMKU_API_KEY` dan pastikan `/health` melaporkan `"payment_provider":"premku"`.
- Backup database PostgreSQL/Neon secara berkala.
