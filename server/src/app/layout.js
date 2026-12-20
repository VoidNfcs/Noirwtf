import { Inter, JetBrains_Mono } from "next/font/google";
import "./globals.css";

const inter = Inter({
  subsets: ["latin"],
  variable: "--font-inter",
  display: "swap",
});

const jetbrainsMono = JetBrains_Mono({
  subsets: ["latin"],
  variable: "--font-jetbrains-mono",
  display: "swap",
});

export const metadata = {
  title: "noir · license store",
  description: "Akses penuh ke noir mod menu. Bayar QRIS, key langsung terbit otomatis.",
};

export default function RootLayout({ children }) {
  return (
    <html lang="id" className={`dark scroll-smooth ${inter.variable} ${jetbrainsMono.variable}`}>
      <body className="antialiased selection:bg-violet-500/30 selection:text-violet-200">
        {children}
      </body>
    </html>
  );
}
