"use client";

import { useState } from "react";
import { TEAM_MEMBERS } from "./teamMembers";

// First letters of the first two words of the name, e.g. "Yousef Amr" -> "YA"
const initials = (name) =>
  name
    .split(/\s+/)
    .filter(Boolean)
    .slice(0, 2)
    .map((w) => w[0].toUpperCase())
    .join("");

// Photo with an initials fallback: shown when there is no photo path or the file does not load
function Avatar({ member }) {
  const [failed, setFailed] = useState(false);
  if (!member.photo || failed) {
    return <div className="team-avatar team-initials" aria-hidden="true">{initials(member.name)}</div>;
  }
  // Plain <img>: the photos are small files in public/team, and a missing one falls back to initials
  return (
    // eslint-disable-next-line @next/next/no-img-element
    <img
      className="team-avatar"
      src={member.photo}
      alt={member.name}
      onError={() => setFailed(true)}
    />
  );
}

function TeamCard({ member }) {
  return (
    <li className="team-card">
      <Avatar member={member} />
      <h3>{member.name}</h3>
      <p className="team-role">{member.role}</p>
      <div className="team-links">
        {member.linkedin && (
          <a href={member.linkedin} target="_blank" rel="noopener noreferrer">LinkedIn</a>
        )}
        {member.github && (
          <a href={member.github} target="_blank" rel="noopener noreferrer">GitHub</a>
        )}
      </div>
    </li>
  );
}

// All team members are shown at once; when they don't fit in one row, the rest wrap onto the next rows.
export default function TeamCarousel({ members = TEAM_MEMBERS }) {
  return (
    <section className="team-carousel" aria-label="Project team">
      <ul className="team-track" tabIndex={0} aria-label="Team members, scroll with arrow keys">
        {members.map((m, i) => <TeamCard key={m.name + i} member={m} />)}
      </ul>
    </section>
  );
}