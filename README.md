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

Linux returns an absolute private file path under the XDG Documents directory,
`Ziran/Print/ziran-book-XXXXXX.pdf`, defaulting to `$HOME/Documents` as the
Documents directory. Android retains its app cache export location.

Run `python3 modules/pdf/test-art.py` from the SDK checkout for isolated native
PDF and preview checks. It needs DejaVu Sans, Pillow, Poppler utilities and the
native packages listed in `service.json`. `test-android.py` compiles the C99
and Java providers with the Android NDK and SDK.
