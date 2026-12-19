// Footer shared by every page of the website (main monitor, /cases, /team)
const CREDITS = [
  { name: "yadragon2007", url: "https://github.com/yadragon2007" },
  { name: "Malak-Okasha", url: "https://github.com/Malak-Okasha" },
];

export default function SiteFooter() {
  return (
    <footer className="site-footer">
      <p>
        This website was designed and developed by{" "}
        {CREDITS.map((c, i) => (
          <span key={c.url}>
            {i > 0 && (i === CREDITS.length - 1 ? " and " : ", ")}
            <a href={c.url} target="_blank" rel="noopener noreferrer">{c.name}</a>
          </span>
        ))}
        .
      </p>
      <p className="site-copyright">© 2026 MedHat team. Source-available, noncommercial use only.</p>
    </footer>
  );
}
