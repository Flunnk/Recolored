---
trigger: model_decision
description: Style and structure rules when writing or updating CHANGELOG.md, docs/RELEASE_NOTES_*.md, or GitHub release/pre-release descriptions for Recolored.
---

# Release Notes & Changelog Style

When writing `CHANGELOG.md` entries, `docs/RELEASE_NOTES_*.md`, or GitHub release/pre-release notes:

- **Plain, audience-friendly language:** Write naturally so any player can understand the changes. Avoid hex addresses, internal function/struct names, and unnecessary technical jargon.
- **Always answer two core questions per change:**
  1. **What was fixed or improved?**
  2. **Why was it happening, and how was it fixed?**
- **Keep it brief and direct:** Use short, scannable bullet points (1–3 sentences per item). Do not bloat changelogs with implementation details.
- **Bilingual structure for release notes (`docs/RELEASE_NOTES_*.md` and GitHub Releases):**
  - English first, followed by `---` and `## Español`.
  - Keep both sections aligned in content, tone, and brevity.
  - Include download link (with exact MiB size), `SHA256SUMS.txt`, and short update / first-install steps.
