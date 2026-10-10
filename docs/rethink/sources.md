# Source register

Reviewed checkout: `2cd3091a`. Pi installed version: `1.0.0`.

## Behavioral sources

### OFFICIAL-OLED-4.1

- Official product page: https://synthstrom.com/product/deluge/
- Linked PDF: https://synthstrom-audible-deluge.s3.us-east-2.amazonaws.com/Deluge-Guidebook-4p1-OLED.pdf
- Downloaded and selectively read during this planning pass: 338 PDF pages.
- SHA-256: `436a5d208f2b274fa06ffaa922008fc7d010b13083ea6412e6ea038b93996e2c`.
- Relevant inspected PDF pages: 46–48, 53–55, 67–71, 75–77. Printed page number generally differs by six in these sections; record both, not a blanket offset for the whole book.
- Primary sections: step recording, note length/drone, duplication, cross-screen editing, probability/iteration, automation deletion/copy, Euclidean sequencing.
- Not read cover to cover. PDF extraction joins many words; consult the original diagrams for gestures. Do not claim complete behavioral coverage from extracted text.
- PDF downloaded outside the repo; do not commit/reproduce the complete manual. Store citations and independently written specifications.

### OFFICIAL-NUMERIC-4.0

- Linked PDF: https://synthstrom-audible-deluge.s3.us-east-2.amazonaws.com/Deluge-Guidebook-4p0.pdf
- Downloaded during baseline follow-up: 338 PDF pages; SHA-256 `87604429a70f2f74bb2c2ccacfe5fa003d072acb6cc6cec6d79ed46f76cbdf39`.
- Selectively read PDF pages 68–71 / printed 62–65: cross-screen captured interval and probability/iteration behavior. Classic probability UI describes a dotted value where the OLED manual describes LATCHING. Full classic-display/gesture parity remains unverified; not read cover to cover.

### COMMUNITY-CHECKOUT

- `website/src/content/docs/features/community_features.mdx`: feature delta, not original behavior authority.
- `website/src/content/docs/manual/introduction/concepts.mdx`: useful current vocabulary but includes community-only concepts and placeholders.
- `website/src/content/docs/manual/device_overview/sequencer.mdx`: useful detail, mixed original and community semantics.
- `website/src/content/docs/manual/device_overview/playback.mdx`: distinction between view navigation and active playback mode.
- `src/deluge/model/settings/runtime_feature_settings.h`: 25 settings, not a complete feature switchboard.
- First open-source commit `02b83d51`: historical source oracle, exact official release equivalence unverified.

## Pi sources

- https://pi.dev/ fetched during this planning pass.
- Installed package docs read: README, docs/index.md, sdk.md, extensions.md, cli-integration.md, cli.md, json.md, security.md, containerization.md, configuration.md, prompt-templates.md, settings.md, packages.md; SDK example README. Installed CLI help was also checked.
- Documentation root on this workstation: `C:/Users/OEM/.pi/agent/install/releases/1.0.0/node_modules/@earendil-works/pi-coding-agent/docs`.
- Public source: https://github.com/earendil-works/pi
- Re-check installed version/API before implementing the supervisor; do not copy older provider/package APIs from memory.

## Evidence hierarchy

1. Selected official manual behavior, with version/section/page and a precise interpretation.
2. Official source/binary or observed device behavior when available, with verified provenance.
3. Current code characterization, labeled community or historical source behavior.
4. Inferred desirable behavior, explicitly a fork decision.

Conflicts become recorded decisions/tests, not silent changes. Manuals specify intent but can contain errors, omissions, inconsistent wording and gesture diagrams that text extraction misses.
