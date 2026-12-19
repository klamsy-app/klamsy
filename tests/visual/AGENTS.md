# Agent notes: tests/visual

Offscreen screenshots of fixed scenes compared with the images in `golden/`. Run with
`scripts/visual-test.sh build-test-visual`; how it works is in [README.md](README.md).

- Never regenerate or update goldens without a human decision: no `--update` unless asked, and
  never for every case at once. A changed image is a finding to report, with the case name.
- Scenes are synthetic (390x844 and the other sizes in `cases.json`) and are not product
  screenshots; README and docs images live in `docs/images/`.
