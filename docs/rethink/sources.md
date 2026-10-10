# Source register

Initial planning checkout: `2cd3091a`. Historical planning Pi installed version: `1.0.0` (not re-inventoried for T002). Initial T002 research checkout: `46760f7b126111321f82e46e9844e9c104997612`; selective pack refresh checkout: `a5f554d997eae4e8f46e6c9e5da7703e07ccb501`. Current local input manifest SHA-256 `d624da72e0195c6c3330e85aa94e3009cbd0b169ddc6575b3f31f732a6d053b9`, now including historical `functions.cpp`. See [sequencing-research.md](sequencing-research.md) and [sequencing-contracts.json](sequencing-contracts.json) for eight scenario contracts and evidence limits.

## Behavioral sources

### OFFICIAL-OLED-4.1

- Official product page: https://synthstrom.com/product/deluge/
- Linked PDF: https://synthstrom-audible-deluge.s3.us-east-2.amazonaws.com/Deluge-Guidebook-4p1-OLED.pdf
- Downloaded and selectively read during this planning pass: 338 PDF pages.
- SHA-256: `436a5d208f2b274fa06ffaa922008fc7d010b13083ea6412e6ea038b93996e2c`.
- Relevant inspected PDF pages from planning: 46–48, 53–55, 67–71, 75–77. T002 selectively used the host-supplied page-separated extraction for sequencing and synchronising playback (PDF 171 / printed 165); header identifies OS 4.1.0. Printed page number generally differs by six in these sections; record both, not a blanket offset for the whole book.
- Primary sections: step recording, note length/drone, duplication, cross-screen editing, probability/iteration, automation deletion/copy, Euclidean sequencing.
- Not read cover to cover. PDF extraction joins many words; consult the original diagrams for gestures. Do not claim complete behavioral coverage from extracted text.
- PDF downloaded outside the repo; do not commit/reproduce the complete manual. Store citations and independently written specifications.

### OFFICIAL-NUMERIC-4.0

- Linked PDF: https://synthstrom-audible-deluge.s3.us-east-2.amazonaws.com/Deluge-Guidebook-4p0.pdf
- Downloaded during baseline follow-up: 338 PDF pages; SHA-256 `87604429a70f2f74bb2c2ccacfe5fa003d072acb6cc6cec6d79ed46f76cbdf39`.
- T002 selectively read host-supplied page-separated text: §3.4 step/live recording PDF 46–48 / printed 40–42; note length/drone PDF 54 / printed 48; multiplying PDF 67 / printed 61; §3.10 cross-screen PDF 68–69 / printed 62–63; §3.11 probability/iteration PDF 70–71 / printed 64–65; arranger basics PDF 164–165 / printed 158–159; §8.5 synchronising playback PDF 171 / printed 165. Classic probability UI describes a dotted value where OLED describes LATCHING. Header identifies OS 4.0. Manuals are not read cover to cover and diagram extraction does not certify physical gesture/LED parity.
- Supplied extraction SHA-256: `799215806fdbbb0ef23b5d28bfaaeb7d75c2595f23899242440cdf78da4079cb`; supplied OLED extraction SHA-256: `fac08d80fe3d5546d1278ed13b3ed85c952cd6880e0922f1870d34e3871b212c`. Local read-only PDFs/text/manifest are research inputs, not deliverables to commit.

### COMMUNITY-CHECKOUT

- `website/src/content/docs/features/community_features.mdx`: feature delta, not original behavior authority.
- `website/src/content/docs/manual/introduction/concepts.mdx`: useful current vocabulary but includes community-only concepts and placeholders.
- `website/src/content/docs/manual/device_overview/sequencer.mdx`: useful detail, mixed original and community semantics.
- `website/src/content/docs/manual/device_overview/playback.mdx`: distinction between view navigation and active playback mode.
- `src/deluge/model/settings/runtime_feature_settings.h`: 25 settings, not a complete feature switchboard.
- Feature comparison in T002 uses the files at research checkout `46760f7b126111321f82e46e9844e9c104997612`, not a universal claim about all community releases. Feature register lines 823–832 labels fill c1.0 / not-fill c1.1; 935–936 row probability; 984–995 combined/custom iteration/editor semantics c1.3. Sequencer 289–303 describes exclusivity, correlation, latching and changed condition combinations. Playback 9–44 is useful but omits some original launch/scheduled override behavior.

### HISTORICAL-02b83d51

- Full revision: `02b83d51e693604458c4e49f7f2468117d43380e`. First open-source commit is a historical reference; **exact official 4.x source/binary equivalence remains unverified**. No precise official release provenance is asserted.
- Selectively inspected supplied `src/InstrumentClip.cpp/.h`, `src/NoteRow.cpp/.h`, `src/InstrumentClipView.cpp/.h`, `src/playbackhandler.cpp/.h` and `src/definitions.h`; manifest records individual hashes and original paths. Citations use historical file/function/line numbers, not current paths. Focus: pending onset grouping, probability/latch state, drone suppression/release, cross-screen capture/persistence, step/audition distinctions and playback context.
- Also inspected read-only `git show` of `src/functions.cpp` at this revision, lines 2083–2108 (`dissectIterationDependence`, `encodeIterationDependence`); SHA-256 `05eb52a512bb195707fb5727ddf3c38501f99d83cee7afcfd4365a3e9fb52dad`. The earlier `/tmp` artifact was absent in the independent-review environment. During repair at checkout `32a2314b0b384ea9332ac7838d0280fd4f533a00`, read-only `git show` re-extracted it to `/tmp/t002-revision-functions.cpp`; the same SHA-256 was confirmed and lines 2083–2108 were inspected again. The refreshed pack now includes `.agent-context/research/functions.cpp` with that same hash, historical revision and repository path in its manifest. Codec lines 2083–2108 were selectively re-read at refresh checkout `a5f554d997eae4e8f46e6c9e5da7703e07ccb501`; all 14 supplied file digests matched their manifest entries. Reviewers can inspect the supplied codec directly without Git extraction. No full historical code or manual was added to tracked documents.
- Static findings include raw-byte probability membership veto, duplicate-weight history overwrites, clip-relative history rejection and no located initialization/reset of the declared history arrays in supplied code. These are not executed regressions or proven official-device bugs. Chosen normative policies are separately labeled P004/P006–P009/P012–P014 in sequencing research. Repair inspection confirmed `src/NoteRow.cpp::generateRepeats` 2139–2160 returns after drone length extension before iteration transformation, so it is not evidence of conditional-drone exact preservation (P009-S rejects that multiplication). `src/InstrumentClip.cpp::getWrapEditLevel` 2739–2743 returns `MAX_SEQUENCE_LENGTH` when disabled, not clip length; its comment cites longer note rows.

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
