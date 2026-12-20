# Changes

## Unreleased

- Support per-section `svgPath`, `ink` and `headingGap` in split-day layouts.
  PNG previews and PDF exports share the same physical divider strokes, labels
  and writing geometry. Invalid styles fail rendering.

- Extract the shared book painter, PDF export and PNG sheet preview from
  `ziran/print` for independent use on Linux and Android.
