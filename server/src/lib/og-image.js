import { SITE_URL } from '@/lib/seo';
import { ImageResponse } from 'next/og';

export const ogAlt = 'noir — mod menu Roblox, ESP, aimbot, dan license store';
export const ogSize = { width: 1200, height: 630 };
export const ogContentType = 'image/png';

export function renderOgImage() {
  return new ImageResponse(
    (
      <div
        style={{
          width: '100%',
          height: '100%',
          display: 'flex',
          flexDirection: 'column',
          justifyContent: 'space-between',
          padding: '64px 72px',
          background:
            'radial-gradient(circle at 85% 15%, rgba(139, 92, 246, 0.45), transparent 45%), linear-gradient(135deg, #09090b 0%, #12101f 60%, #0b1224 100%)',
          color: '#ffffff',
          fontFamily: 'sans-serif',
        }}
      >
        <div style={{ display: 'flex', alignItems: 'center', gap: '18px' }}>
          <div
            style={{
              width: '58px',
              height: '58px',
              display: 'flex',
              alignItems: 'center',
              justifyContent: 'center',
              borderRadius: '16px',
              background: 'linear-gradient(135deg, #8b5cf6, #4f2bd0)',
              fontSize: '34px',
              fontWeight: 800,
            }}
          >
            N
          </div>
          <div style={{ display: 'flex', flexDirection: 'column' }}>
            <div style={{ fontSize: '32px', fontWeight: 700 }}>noir</div>
            <div
              style={{
                fontSize: '18px',
                color: '#a1a1aa',
                letterSpacing: '0.08em',
                textTransform: 'uppercase',
              }}
            >
              license store
            </div>
          </div>
        </div>

        <div style={{ display: 'flex', flexDirection: 'column', gap: '18px' }}>
          <div
            style={{
              fontSize: '84px',
              fontWeight: 800,
              lineHeight: 1.05,
              letterSpacing: '-0.03em',
            }}
          >
            mod menu Roblox
          </div>
          <div style={{ fontSize: '30px', color: '#c4b5fd', fontWeight: 600 }}>
            ESP · Aimbot · Movement · Auto Update
          </div>
        </div>

        <div
          style={{
            display: 'flex',
            alignItems: 'center',
            justifyContent: 'space-between',
          }}
        >
          <div style={{ display: 'flex', gap: '14px' }}>
            <div
              style={{
                padding: '12px 20px',
                borderRadius: '999px',
                border: '1px solid rgba(255,255,255,0.18)',
                background: 'rgba(255,255,255,0.06)',
                fontSize: '22px',
                color: '#e4e4e7',
              }}
            >
              Bayar QRIS
            </div>
            <div
              style={{
                padding: '12px 20px',
                borderRadius: '999px',
                border: '1px solid rgba(255,255,255,0.18)',
                background: 'rgba(255,255,255,0.06)',
                fontSize: '22px',
                color: '#e4e4e7',
              }}
            >
              Key otomatis
            </div>
            <div
              style={{
                padding: '12px 20px',
                borderRadius: '999px',
                border: '1px solid rgba(255,255,255,0.18)',
                background: 'rgba(255,255,255,0.06)',
                fontSize: '22px',
                color: '#e4e4e7',
              }}
            >
              Trial gratis
            </div>
          </div>
          <div style={{ fontSize: '22px', color: '#a1a1aa' }}>
            {SITE_URL.replace(/^https?:\/\//, '')}
          </div>
        </div>
      </div>
    ),
    ogSize,
  );
}
