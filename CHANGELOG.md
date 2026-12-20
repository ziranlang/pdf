# Changes

## Unreleased

- Scale chapter-opener art down uniformly when its heading and translations
  cannot fit below it at the smallest book type, instead of refusing the page.
  Openers that already fit render unchanged.
- Render A3 previews at the same pixel density as A5 to preserve fine strokes.
- Add A3 (297×420 mm) and A6 (105×148 mm) to shared Linux/Android preview
  and export geometry, preserving A5 (148.5×210 mm) and A5 booklet imposition.
- Add optional `BookLayout.previewTurns` (0–3 clockwise quarter turns) applied
  only to the finished preview bitmap. PDF output ignores the preference.

- Support per-section `svgPath`, `ink` and `headingGap` in split-day layouts.
  PNG previews and PDF exports share the same physical divider strokes, labels
  and writing geometry. Invalid styles fail rendering.

- Extract the shared book painter, PDF export and PNG sheet preview from
  `ziran/print` for independent use on Linux and Android.
