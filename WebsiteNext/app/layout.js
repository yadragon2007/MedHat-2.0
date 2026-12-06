import "./globals.css";

export const metadata = {
  title: "MedHat ECG Monitor",
  description: "Live synthetic ECG from the MedHat ESP32 (educational simulation)",
};

export default function RootLayout({ children }) {
  return (
    <html lang="en" suppressHydrationWarning>
      <body>{children}</body>
    </html>
  );
}
