# Changes

## Unreleased

- Render tiled fills, patterned strokes and shading patterns alongside triangle, Coons and tensor-product gradients.
- Read document capability requirements, penalties and handler declarations without executing scripts.
- Read page and document output conditions, embedded ICC headers and external profile references.
- Read map boundaries, geographic control points and projected coordinates in PDF viewports.
- Read print settings and page guides, and resolve links across more destination lists.
- Read calibrated drawing viewports and units, and speed up links in very large destination lists.
- Read PDF portfolio folders, colors, layout, columns and sort preferences. Speed up wide tables and large destination trees.
- Read document properties and page modification dates, and speed up links across large destination lists.
- Read slideshow timing and transition settings, and speed up links in legacy destination dictionaries.
- Read opening destinations, facing pages and viewer preferences, and speed up links in large destination trees.
- Read article regions in page and thread order, and speed up repeated links.
- Read bookmark trees, styles and embedded PDF targets without opening files, and speed up named links.

- Read page, Screen and widget navigation actions and measure split button captions with explicit font metrics.

- Read annotation border styles, cloud effects, line endings, leader dimensions and caption placement.

- Speed up dense PDF forms and read field names, values, flags, choices, widget colors, rotation, button captions and fitted icon bounds.
- Read nested PDF page layouts, print boxes and physical units, and speed up pages with many internal links.

- Read PDF link chains, named navigation commands, local and remote destinations and URI targets.
- Extract replacement text from PDF marked content and its linked structure elements.
- Read logical PDF page labels with Unicode prefixes and decimal, Roman or alphabetic numbering.
- List PDF attachment and associated file metadata for documents, pages, annotations, graphics and tagged content.
- Read PDF comment threads, popup links, rich text, review states, annotation geometry, ink strokes and styling. Fit transformed appearances to their rectangles.
- Respect PDF layer intents, zoom, viewer language and identity, and hidden annotation appearance layers.
- Read chained ASCIIHex, ASCII85, RunLength, Flate and LZW streams with packed and 16-bit TIFF prediction.
- Render stitched spot colors and sampled PDF gradients and respect bounds, domain direction and independent endpoint extensions.
- Open linearized PDFs whose first cross-reference section points forward to the main table.
- Read PDF objects, annotations, text, page dimensions, indexed, calibrated, Lab and Separation spot colors, stencils, masked and interpolated images on Linux, Android and web.
- Ruled sections can hold filled and rounded panels, pictures, filled paths and
  free text at any size and alignment, with up to 256 sections on a page.
- `BookLayout.previewSize` draws a preview at the size a thumbnail needs.
- `BookLayout.foldLine: false` prints booklet sheets without the dashed fold line.
- `BookLayout.stapleLines` marks the staples on a cover with two short grey lines.

- Read and write service JSON with the raw `ziran/json` host codec instead of
  the runner's JavaScript `JSON`. Malformed requests fail as before; a reply
  value with no JSON form is now a named error rather than silently omitted.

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
