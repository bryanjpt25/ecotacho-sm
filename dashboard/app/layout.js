import "./globals.css";

export const metadata = {
  title: "EcoTacho SM · Monitoreo en tiempo real",
  description: "Dashboard del tacho inteligente EcoTacho SM",
};

export const viewport = {
  width: "device-width",
  initialScale: 1,
};

export default function RootLayout({ children }) {
  return (
    <html lang="es" data-tema="claro" suppressHydrationWarning>
      <body>{children}</body>
    </html>
  );
}
