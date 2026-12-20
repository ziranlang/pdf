# PDF

Use `ziran/pdf/pdf` to lay out documents and preview a physical side without
loading a printer service. The same page descriptions, supplied font and C99
artwork and ruling geometry drive PNG preview and PDF export on Linux and
Android. Linux paints with Cairo and Android with Canvas. Web document rendering
is unavailable. This API takes page descriptions, not existing PDF files.

```ts
import type { Resource } from "ziran";
import { exportBookPdf, previewBookSide } from "ziran/pdf/pdf";

export function journal(font: Resource) {
  const layout = { paper: "A5", landscape: false, booklet: false, staples: false } as const;
  const pages = [{ caption: "", rules: [
    { x: 14, y: 12, width: 120, height: 180, heading: "Notes", lines: 20 }
  ] }];
  const preview = previewBookSide(pages, font, layout);
  const path = exportBookPdf(pages, "Journal", font, layout);
  return { preview, path };
}
```

`previewBookSide` accepts one leaf or two leaves for an A5 booklet. It returns
a PNG resource with a 1024-pixel long edge and creates no PDF. `previewPaperColor`
affects only the preview. `exportBookPdf` accepts up to 2048 leaves. Omit the
layout for bound A4 with alternating margins, or supply an explicit layout and
arrange the leaves in final sheet order. Both operations return `undefined` on
failure. See `pdf.ts` for illustration, poster, grid and ruled section fields.

### Split days and styling

Place up to 64 independent rectangles in a page's `rules` array. Use the same
array and layout for preview and export. For example, two days and a divider
fit on one portrait A5 leaf.

```ts
const rules = [
  { x: 12, y: 10, width: 124, height: 88, lines: 8, heading: "Monday",
    date: "2026-12-21", headingGap: 2, ink: "#315486" },
  { x: 12, y: 103, width: 124, height: 1, lines: 0,
    svgPath: "M0 10 L40 10", ink: "#315486" },
  { x: 12, y: 109, width: 124, height: 88, lines: 8, heading: "Tuesday",
    date: "2026-12-22", headingGap: 2, ink: "#315486" }
];
```

`headingGap` adds nonnegative millimetres between the heading and the date or
rows, within the section height. `ink` accepts exactly `#RRGGBB`. It colors
headings, dates, column labels, ruled lines and path strokes. Body and checklist
text retain their dark ink. Omitted fields preserve the default styling.

`svgPath` takes stroke-only path data up to 8192 ASCII characters. Start with
`M` and use absolute `M`, `L`, `Q`, `C` and `Z` commands. Decimal coordinates,
including control points, must lie within `0 0 40 20`. The painter stretches
both axes independently to the section and clips the result there. A path-only
section can be thinner than 4 mm on either axis. Use `M20 0 L20 20` for a
vertical divider. The stroke stays 0.25 mm wide. The shared painter converts
quadratics to cubics for the existing Cairo and Android curve command.
Malformed styles fail the entire preview or export.

Linux returns an absolute private file path under the XDG Documents directory,
`Ziran/Print/ziran-book-XXXXXX.pdf`, defaulting to `$HOME/Documents` as the
Documents directory. Android retains its app cache export location.

Run `python3 modules/pdf/test-art.py` from the SDK checkout for isolated native
PDF and preview checks. It needs DejaVu Sans, Pillow, Poppler utilities and the
native packages listed in `service.json`. `test-android.py` compiles the C99
and Java providers with the Android NDK and SDK.
