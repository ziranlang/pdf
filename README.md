# PDF

Use `ziran/pdf/pdf` to read pages and inspect PDF objects on Linux, Android and
web. The same module also exports books and previews sheets on Linux and Android.

## Read an existing PDF

`readPage(source, page, edge)` takes a PDF `Resource` up to 64 MiB, a zero-based
page number and an integer long edge from 1 to 4096 pixels. It returns the page
count (`count`), rotated crop size in points (`width`, `height`), extracted
`text` and a live `image` resource. A successful read replaces the previous
image. Invalid requests and encrypted documents return `undefined`.

The shared reader follows the requested branch of the PDF page tree. It inherits
resources, media and crop rectangles and rotation from the closest defining
ancestor. It checks parent links along that path and uses subtree counts to skip
siblings. It does not audit every leaf. Local destinations on the same page
reuse sibling offsets keyed by parent and child, with at most 8,192 slots.

`rotation` gives clockwise degrees. `userUnit` gives points per user-space unit
and affects physical size and zoom-dependent layers. It leaves the requested
pixel edge unchanged. `mediaBox` and `cropBox` are normalized unrotated
rectangles in user space, with the crop clipped to the media. `bleedBox`,
`trimBox` and `artBox` give the normalized production rectangles from the page
and default to the effective crop. They do not change the display crop.

```ts
import { readPage } from "ziran/pdf/pdf";
import type { Resource } from "ziran";

export function firstPage(source: Resource) {
  return readPage(source, 0, 1024);
}
```

An optional fourth argument supplies viewer attributes for layer selection.
For example, `readPage(source, 0, 1024, { language: "es-PY", title: "Editor" })`
applies the document's View rules to that read. Language tags match without
regard to case. A preferred partial match applies only when no group in the
rule matches the whole tag. User rules compare `name`, `title` or `organization`
exactly against decoded PDF text. Missing attributes make no recommendation.
The reader never queries the host for identity. Layer visibility controls
presentation only and cannot protect confidential content.

The TypeScript entry re-exports the `ziran/pdf/client` C99 bindings. Each ZX
provider builds the same `reader.c` with Cairo and zlib. It parses objects,
extracts text and paints from memory. Providers supply resource bytes and
publish the finished raster as PNG on native and Android or straight RGBA on
web. Apps can use the returned resource directly. The reader requires neither
Poppler nor qpdf. Android uses the Cairo build from `modules/paint/prepare-android.sh`
and web uses `tools/web/cairo.sh`.

The reader handles classic and stream cross-references, compressed objects,
incremental updates, ordered ASCIIHex, ASCII85, RunLength, Flate and LZW
filters, PNG and TIFF prediction, vector paths, basic Latin text, Type 3
characters, forms, selected images and annotation appearances. Indexed images
and vector colors share the reader's device gray, RGB and CMYK conversion
and string or stream lookup tables. CalGray and CalRGB use source gamma,
the PDF XYZ matrix and Bradford adaptation to D65 before sRGB encoding.
Lab images, indexed palettes and vectors use the same white adaptation after
CIE lightness and chroma conversion. Axial and radial gradients map their domain
through the same functions as spot colors, with independent endpoint
extension and local bounding boxes. Nonlinear curves use 64 intervals.
Graphics-state transfer functions apply to 8-bit RGB marks, text, images and
shadings before compositing. `TR2` takes precedence over `TR`. A single
function controls all channels. Four-function arrays must also have a valid
gray/black entry, which the RGB output device does not use. `Identity` and
`TR2` set to `Default` restore the default linear response.
Graphics-state soft masks render a transparency form at the transform in
effect when the mask is selected. Alpha masks use coverage. Luminosity
masks use device color spaces and a backdrop, then convert the rendered
RGB group to luminosity. Mask transfer is independent of color transfer.
Each selection uses a page-sized mask within the shared pixel budget.
Native CMYK blending and non-device luminosity spaces
are outside this implementation.
Transparency forms use an empty backdrop when isolated and the parent
backdrop otherwise. Form opacity and masks apply at the group boundary.
Knockout marks blend with the initial backdrop. Color keys and unextended
shading edges restrict the replacement area. Isolated DeviceGray forms
convert vector colors before blending. Knockout of nested groups and
non-isolated outer blend modes other than Normal remain limited.
Optional content uses the catalog default configuration, registered groups,
ON and OFF overrides, all four membership policies and nested visibility
expressions up to depth 32. Hidden text still advances but is excluded from
extracted page text. Interactive layer switching is outside this reader.

Text extraction honors `ActualText` in inline or named marked-content
properties. For tagged content, the reader uses the page or form's
`StructParents` key and local marked-content ID to locate a direct structure
parent and verify its page and stream references. The reader checks reciprocal
parent and child links up to the structure root. The outermost matching
ancestor or element supplies its replacement once per page. An explicit
marked-content replacement wins over the structure lookup and covers nested forms and tags. Glyphs and
advances are unchanged. This preserves content order and does not reconstruct
logical reading order.

Pattern fills and strokes use the enclosing content stream's default transform
and the pattern matrix. Type 1 cells use their own resources and bounding box.
Colored cells and uncolored cells with DeviceGray, DeviceRGB or DeviceCMYK
base colors repeat at the specified steps. All three tiling modes use exact
spacing without device-specific pixel snapping. The reader limits each page
to 16,384 candidate cells and counts nested patterns toward the 12-level
form limit. Type 2 patterns use the supported shadings and graphics state.
Pattern backgrounds and non-device base colors remain unsupported.

The `sh` operator paints free-form and lattice triangle meshes (Types 4 and 5).
The reader samples pixel centers, interpolates vertex values and then evaluates
any color functions. It composites shared edges once under opacity and masks.
The reader limits a mesh to 1,048,576 vertices and a lattice row to 65,536.
Mesh surfaces share the page image budget. Triangle bounding boxes can cover
up to 134,217,728 device pixels in total per page.

Coons and tensor-product patches (Types 6 and 7) use the same painter. The
reader maps a bilinear color field through each bicubic surface. It reuses
shared boundary controls and colors, and subdivides all patches in a stream
on a common grid to prevent cracks. Curves and folds are approximated with
up to 256 subdivisions per axis. A page allows 16,384 patches and 2,097,152
grid cells across mesh builds. A broken or over-budget mesh contributes no
partial paint. Optional mesh edge antialiasing remains unsupported.

Each page retains its last gradient pattern for reuse with the same shading
and resource dictionary. A mesh raster also requires the same transform.
The clip and opacity apply on each draw.
Separation images and vector marks use device
or calibrated alternates, one-input Type 0 sampled functions with linear
interpolation, Type 2 interpolation, Type 3 stitching and a bounded affine subset
of Type 4 calculators (`dup`, `exch`, `pop`, `roll`, `add`, `sub`, `mul`).
Large images reuse each decoded tint within the image unless matte removal
depends on per-pixel opacity. `/None` leaves the background untouched. Gradient tables support up to
4,096 entries. Stitching functions select the right interval at an internal
boundary, apply its Encode pair and clip the result to the optional Range.
Stitched gradients keep separate stops on each side of a discontinuity.
Axial and radial shadings also accept one scalar function per color component.
Their sampling positions and hard joins are merged before color conversion.
Function trees allow 12 nested levels and 1,024 expanded nodes. Gradient
construction is limited to 65,536 stops per pattern. DeviceN,
cubic interpolation, general calculator programs and plate overprinting
are unsupported.
The shared stream decoder uses zlib for Flate and indexes previously decoded
phrases for PDF LZW with both EarlyChange settings. Decoding is limited to
16 filters and 32 MiB per stage. The C99 reader uses libm for these transforms. Little CMS is used
only to regenerate independent reference swatches. Nonzero BlackPoint,
ICC color transforms and rendering-intent mapping are unsupported. Cairo A8 surfaces handle one-bit explicit
image masks and separate DeviceGray soft masks (1, 2, 4 or 8 bits), preserving
independent mask dimensions and interpolation without a new dependency. Complex
PDFs can have missing marks or inaccurate text. Embedded TrueType and CID
fonts, ToUnicode maps, JPEG and JPX streams, complex patterns and damaged
cross-reference recovery are outside the verified subset. Latin outlines come
from Liberation Sans and Mono 2.1.5 under the SIL OFL (see `FONT-LICENSE.txt`).
Regenerate them with fontTools and `python3 modules/pdf/generate_glyphs.py
/usr/share/fonts/truetype/liberation` from the Ziran root.

`widgets` lists AcroForm widgets in page order. Each `annotation` indexes
`annotations` for its rectangle and flags. The shared C99 reader reuses the
annotation traversal, PDF text decoder and object resolver. It checks each
widget's ancestry against `Kids` and the form's `Fields`, including object
generations. It follows up to 32 levels and joins partial names with dots.
`alternate` and `mapping` come from the terminal field. The reader distinguishes
text, checkbox, radio, push button, list box, combo box and signature widgets.

`highlight` is the widget's own PDF highlight mode, defaulting to `I`.
`appearance` is null without an `MK` dictionary. Otherwise it holds rotation
in counterclockwise quarter turns expressed in degrees, border and background
colors, normal, rollover and pressed captions, and the PDF text position code.
Empty colors indicate transparency or absence. These settings belong to the
individual widget. Reading them leaves the normal appearance stream intact.

`appearance.icons` lists the supplied normal, rollover and down Form streams.
Each entry records the reference, decoded byte count and transformed bounds.
The reader reuses the most recently decoded icon geometry within a page.
`scaleWhen` selects always (`A`), oversized (`B`), undersized (`S`) or never
(`N`). `scaleType` selects proportional (`P`) or independent (`A`) scaling.
`iconAlignment` defaults to the center. `fitBounds` enables the full rectangle
instead of the area inside the border.

For icon-only and overlaid layouts, `fittedRect` gives the unclipped icon
rectangle in page user space after widget rotation. It is null for caption-only
and split layouts, which have no icon area or require caption metrics, and for
empty areas. The page renderer uses the authored normal appearance. These
fields do not generate missing appearances or simulate input events.

For split push buttons, `appearance.captionSize` gives the normal caption's
advance and font ascent minus descent in user units. Measurement requires
printable ASCII, a fixed positive font size in a simple `Tf` declaration
(optionally followed by `0 g`), and a WinAnsi Type 1 or TrueType font with
explicit widths and vertical metrics in the form resources. Other cases return
null. The metrics alone do not determine the gap or the split icon rectangle.

`pageActions` lists page open and close events (`O`, `C`) with `annotation`
set to -1, then Screen annotations in page order. Screen events identify
activation (`A`), pointer events (`E`, `X`, `D`, `U`) and page events (`PO`,
`PC`, `PV`, `PI`). Each trigger starts at the requested page and `parent`
indexes this list. The reader never executes actions or plays media.
Unsupported actions (including rendition and script actions), invalid targets
and cycles clear `pageActionsComplete`. Other triggers remain readable.
The list has independent limits of 1,024 actions, 32 levels and 1 MiB of strings.

`widgetActions` lists navigation actions declared on widget annotations.
`trigger` identifies activation (`A`) or an additional event (`E`, `X`, `D`,
`U`, `Fo`, `Bl`, `PO`, `PC`, `PV`, `PI`). Each event starts at the requested
page. Its `Next` chain uses parent indices in `widgetActions`. The reader
resolves local and remote destinations, named navigation and URI targets
without executing them. Malformed or unsupported widget actions clear
`widgetActionsComplete` independently of `linksComplete` and `widgetsComplete`.
The list has its own 1,024-action, 32-level and 1 MiB string limits. Field
validation, formatting and calculation events are outside this list.

`values` and `defaults` keep missing values distinct from empty strings.
`appearanceState` records the widget's own state even when it differs from the
stored field value. `exports` and `labels` pair choice options by position.
`indices` preserves explicit selection indices for repeated export values.
`flags`, `maxLength`, `alignment` and `defaultAppearance` include applicable
inherited settings. The appearance string is untrusted data. The reader paints
existing appearances without editing fields, synthesizing missing appearances,
executing actions or verifying signatures. Signature and push button values
are omitted. XFA forms are outside this interface.

`widgetsComplete` is false when a widget cannot be resolved or decoded within
the page limits. Valid siblings keep their annotation indices. The limits are
1,024 annotations, 1 MiB of widget strings, 16,384 value and option strings
and 1,048,576 field membership visits. Only widget paths on this page are
checked. This flag does not establish form validity.

`annotations` lists page annotations in file order. Each item includes its PDF
subtype, original rectangle in default user space, flags, contents, name, author,
subject, creation and modification strings, opacity, border width and color.
Strings default to empty and dates retain their PDF representation. Border width
is negative when absent. Colors use `#rrggbb` with approximate CMYK conversion.

`borderDetails` is null when no applicable border data is present. It exposes
horizontal and vertical corner radii, dash lengths, and the PDF style code
(`S`, `D`, `B`, `I` or `U`). A style dictionary supersedes the legacy border
array. Dashed styles default to `[3]` when the pattern is omitted. Dash values
share the page coordinate budget. Square, Circle, FreeText, Polygon and PolyLine
also expose `effect` (`S` or cloudy `C`) and `intensity` from 0 through 2.
Malformed data clears `annotationsComplete`. Rendering uses authored appearances.

`quadPoints`, `line`, `vertices` and `callout` preserve x,y pairs in file order
and default user space. `inkList` keeps each pen stroke separate. `insets` gives
left, bottom, right and top rectangle differences. Absent arrays are empty.
`interiorColor` uses the same conversion as `color` and is empty for transparent
or missing fills. The shared C99 reader uses its existing PDF array and color
helpers for these fields. Malformed arrays and geometry beyond 65,536 coordinate
values per page leave the affected field empty and clear `annotationsComplete`.
These fields describe stored geometry. They do not synthesize appearances or
apply redactions.

`startEnding` and `endEnding` carry the PDF styles for Line, PolyLine and
Polygon annotations, defaulting to `None`. FreeText uses only `startEnding`
for its callout. Inapplicable styles are empty. Lines expose signed
`leaderLength`, nonnegative `leaderExtension` and `leaderOffset`, and
`showCaption` for the annotation contents. `captionPosition` defaults to
`Inline` and `captionOffset` to `[0, 0]` in the line's coordinate system.
Malformed values clear `annotationsComplete` and preserve other geometry.
The reader keeps the authored appearance stream for rendering.

`popup`, `popupParent` and `inReplyTo` index the same page's `annotations`
array from zero. Missing or unresolved links use -1. A valid reply defaults
to `replyType` of `R`, while `Group` identifies a grouped annotation.
`richContents` preserves untrusted XML markup from a string or decoded stream.
The reader exposes the annotation language, icon, intent, state and state
model, initial open flag, explicit blend mode and nonstroking opacity.
`structureParent` and `fillOpacity` use -1 for absent entries. These fields
describe the annotation dictionary independently of its appearance stream.

No attachment or action is opened. `annotationsComplete` is false when reading
fails, the declared annotation type or page is inconsistent, a link cannot
be resolved on the page, or the page exceeds 1,024 entries or 1 MiB of annotation strings.

### Document requirements

`page.requirements` lists catalog requirements in document order. Each entry
identifies a requested capability, the penalty for missing support (0–100,
default 100), and any named version or developer extension levels. An invalid
penalty is `null` in the client and −1 in C. A single handler and an array of
handlers both produce an ordered list. Script text is untrusted and never runs.

For signature and encryption requirements, `filter` names the declared filter.
`targetNumber` and `targetGeneration` identify an indirect target and are zero
for a direct or absent dictionary. These fields do not establish signature
validity, encryption status or viewer support.

`requirementsComplete` is false for unknown or damaged entries and exceeded
limits. Valid neighboring entries remain available. Each page read allows 256
requirements, 1,024 handlers, 256 extension levels and 1 MiB of declaration text.

### Output intents

`page.outputIntents` preserves the order of the requested page’s output intents.
`pageOutputIntents` identifies an explicit page array, including an empty one.
When the page omits the array, the reader uses the catalog. A dangling page
reference leaves the result incomplete without substituting catalog entries.

Each entry identifies its output condition and any embedded ICC profile.
The reader checks the header signature, size and component count, and reports
class, version, device space, component ranges and stream identity. Encoded and
decoded byte counts are separate from the optional `declaredLength` hint.
Profile inspection does not validate every tag or change the page raster.

An external ICC `profileReference` exposes the declared name, color space,
version and checksum bytes as `versionHex` and `checksumHex`, ordered colorant
names and URLs. The reader treats `/F` strings in `/FS /URL` file specifications
as untrusted text. It opens no external files or URLs and cannot verify the
external profile against its declared checksum.

`outputIntentsComplete` is false for malformed entries, non-device alternates,
mixing hints, spectral data, or more than 64 intents, 1 MiB of intent text or
256 entries per colorant or URL list. The reader drops an invalid colorant
list to preserve channel positions and skips individual malformed URLs.
A bad profile leaves its condition available.

### Drawing measurements

`page.viewports` preserves page order and normalizes each box in default user
space. A viewport without a scale has `measure: null`. Rectilinear measurements
include the scale text, origin (defaulting to the lower left), and width and
height in the first declared units. Y uses X when omitted. Multiply height by
`yToX` when supplied to express it in X units. Each axis, distance, area, angle
and slope retains its ordered conversion factors and number formatting. Later
units convert from the preceding unit. These values do not alter page pixels.

For a map, `geospatial` contains source and optional display coordinate systems,
preferred units, and the declared boundary polygon in page space. Each pair in
`pagePoints` maps to the same position in `groundPoints`. Geographic values are
latitude then longitude. Projected values are easting then northing. A projected
matrix takes priority over declared ground coordinates and uses local points
at zero elevation. The reader preserves EPSG codes and ASCII WKT descriptions.
It does not reproject points into the display system or interpret WKT.

`viewportsComplete` is false for invalid entries, unsupported scales or limits
exceeded. Valid neighbors remain available. The reader accepts up to 256
viewports, 16 units per list, 1,024 formats, 65,536 geospatial numbers and
1 MiB of encoded viewport text per page. Point arrays allow 4,096 pairs each.

### Document properties

`page.metadata` decodes the document information dictionary and catalog
language. It keeps the PDF keyword string separate from the ordered Apple
keyword list. `created` and `modified` describe the document. `pageModified`
comes only from the requested page. ISO 8601 timestamps preserve the supplied
UTC offset and omit the zone when unspecified. Missing month and day default
to January and the first day. Missing time components default to zero.

Invalid dates are null. A broken field sets `metadata.complete` to false and
leaves other valid fields available. Text input is limited to 1 MiB in total
and the Apple keyword list to 1,024 items. This interface reads the declared
document properties without merging XMP or verifying PDF/X conformance.

### Opening a document

`presentation` reports the requested page’s layout and side. `facingPage`
is the zero-based neighbor in binding order, or −1 for an unpaired page.
The default layout is `SinglePage` with left-to-right binding. `windowMode`
uses `NonFullScreenPageMode` when the document opens in full screen.
`windowTitle` contains the decoded document information title when
`DisplayDocTitle` is enabled and a title exists. Otherwise it is null.
The view and print rectangles use the selected page boxes and default to
`CropBox`. Invalid preferences set `presentation.complete` to false.

`presentation.printPageRange` retains up to 2,048 inclusive one-based pairs.
`printSelected` is true or false for the requested page and null when selection
is unspecified or invalid. A malformed range invalidates the whole selection.
`numCopies` and `duplex` are null when unspecified. The reader reports scaling,
whether the document enforces no scaling, and tray selection by page size.
These preferences never start a print job.

`presentation.boxGuides` pairs each declared crop, bleed, trim or art guide
with its resolved rectangle, RGB color, line width and dash pattern. Solid
lines have an empty pattern. Dashed lines default to `[3]` and support up to
256 elements. Invalid guides mark the presentation incomplete and leave valid
neighbors available. The page raster does not include guide strokes.

`presentation.advanceAfter` gives the page dwell time in seconds. Zero
means immediate advance and null means manual navigation. `transition`
describes the effect on entry, or is null when absent. The effect duration
is independent of the dwell time. Only applicable style parameters are
interpreted. A stationary Fly effect has a null direction. The host controls
playback and navigation. Reading a page starts no timers.

`openActions` lists the opening destination or navigation sequence starting
from page zero. Unsupported or broken actions clear `openActionsComplete`.
The reader leaves the requested raster unchanged. It never executes actions,
changes host windows or sends pages to a printer.

### Article reading order

`articles` lists article threads in catalog order. Each article has a title,
author, object number and generation. `metadataNumber` and `metadataGeneration`
identify an optional XML metadata stream, with zeroes for an absent reference.
The reader does not interpret the XML. `beads` lists reading regions from the
first region through one complete circuit. Each region includes its object
identity, zero-based `page` and normalized `rect` in unrotated user space.
`pageOrder` indexes the requested page's `B` array or is -1 when unlisted.
This order can differ from the cross-page reading sequence. When the catalog
omits `Threads`, the reader discovers articles through the requested page's
beads in page order.

The reader checks owners, forward and reverse references, page membership
and nonempty rectangles. It omits broken circuits and clears `articlesComplete`
for invalid references, duplicate page entries or exhausted budgets. A page
read allows 1,024 threads, 1,024 regions in total, 1,024 page entries and
1 MiB of article text. Reading articles never changes the page or its pixels.

### Bookmarks

`outlines` contains the document's bookmarks in depth-first order on every
page. `parent` indexes that list, with -1 for a top-level item. `expanded`
records a positive child count. `visible` means all ancestors are expanded.
Collapsed branches keep their children. Each item includes a decoded title,
RGB color, italic and bold flags, and the object number and generation of its
structure element (both zero when absent).

`actions` contains the item's passive destinations and action chain. Each
`parent` in that chain indexes the same item's actions. The annotation index
is -1. Named page commands start from the requested page for each item.
The reader never follows an action. Broken tree links, inconsistent counts,
invalid attributes and unsupported actions clear `outlinesComplete`. The
reader retains the verified prefix of a broken tree. It reads up to 32 levels,
1,024 items, 1,024 actions and 1 MiB of title and action strings per page.

### Link targets

`links` lists Link annotations in page order, with each primary target followed
by its `Next` actions in depth-first array order. `parent` is the index of the
containing action in `links`, or -1 for a primary target. Each
`annotation` indexes `annotations` for its rectangle, flags and appearance.
`highlight` is the declared highlighting mode, defaulting to `I`.

Direct destinations and local GoTo actions resolve to a zero-based `page`.
The reader follows name keys through the catalog destination dictionary and
byte strings through the destination name tree. `fit` identifies the view.
`args` preserves PDF operand order, including null coordinates and zero zoom.
XYZ uses left, top and zoom. FitR uses left, bottom, right and top. FitH and
FitBH use top, while FitV and FitBV use left. Fit and FitB take no operands.

URI actions have `page` set to -1 and an empty `fit`. `uri` and `base` keep
the untrusted ASCII reference and catalog base separate. `isMap` records
whether the action requests pointer coordinates. No target is opened.

`action` distinguishes Dest, GoTo, URI, Named, GoToR and GoToE. Named page commands
resolve from the last local page in that chain, staying at the first or last
page when navigation would go past it. Remote GoTo targets expose the
untrusted filename, nullable `newWindow` preference and either a zero-based
remote page or a `keyType` and exact `keyHex` bytes for a named destination.
Remote files are never opened and their page ranges cannot be checked.

GoToE records a destination in another document using the same remote
operands. `filename` identifies the initial file when supplied. `targetPath`
lists the declared steps in order. `P` moves to the parent document. `C`
selects a child by embedded file key (`nameHex`) or by a page and attachment
annotation. Numeric `page` and `annotation` selectors are zero-based, with
-1 for absent indices. `pageKeyHex` preserves named page bytes and
`annotationName` holds decoded text. Missing strings are null. A route can
contain up to 32 steps, with 1,024 total steps per action list. The reader
checks the route syntax without opening the attachment or following the path.
Malformed routes leave the list incomplete. `targetPath` is empty for other
actions and for GoToE with only an initial file.

`linksComplete` is false for unresolved targets, unsupported actions, cycles
or exhausted limits. The reader keeps the resolved prefix of each chain.
It allows 1,024 targets and 1 MiB of link strings per page. Name-tree and
action traversal each follow at most 32 levels.

### Page labels

`label` is the logical page label for the requested zero-based index. It uses
one-based decimal numbers when the catalog omits `PageLabels`. Number trees
can restart numbering, supply Unicode prefixes and select decimal, Roman or
repeated-letter numbering. A prefix without a numbering style stands alone.
`labelComplete` distinguishes a valid empty label from a failed lookup. The
reader follows up to 32 tree levels with up to 4,096 children per branch and
returns at most 4,096 UTF-8 bytes per label. An invalid or oversized label
returns an empty string with `labelComplete` false.

### PDF portfolios

`page.collection` is null when the catalog has no collection. For a portfolio,
`initialFile` identifies the entry in `files` whose name-tree key matches the
opening byte string exactly. A value of −1 leaves the cover page selected.
The reader reports the requested view and never opens an attachment or runs
a custom navigator.

`fields` follows column order, with unnumbered fields last. Hidden fields
remain available. `sortRank` and `ascending` describe the viewer’s requested
sort, with −1 for unused fields. Rows stay aligned with the `nameTree` entries
at the start of `files`. Each cell keeps its prefix separate from the string,
ISO date, number or null value. File-derived columns use the embedded file’s
properties. A malformed declaration or a limit violation sets
`collection.complete` to false. Limits are 64 columns, 16,384 file cells and
2 MiB of combined input and decoded text for labels, prefixes and values.

`folders` lists the root and its descendants in depth-first order. Each
`parent` indexes that list, with −1 for the root. `rowFolders` maps file
rows to folders using the numeric tag in the embedded file key. A value of
−1 means no folder was resolved. Folder cells follow the same columns as
files. The reader checks parent links, repeated objects and duplicate IDs,
and limits traversal to 256 folders and 32 levels.

`colors` holds the five optional portfolio colors as `#rrggbb` strings.
`splitDirection` and `splitPosition` describe the requested pane layout
and percentage. An unsplit view ignores the position. The host decides
how to present these settings. They leave the cover page pixels unchanged.

### File metadata

`files` contains one record per association, in embedded-file name tree,
document, page and structure-root order, followed by annotations and invoked
content. A file can have several associations.
`source` distinguishes `nameTree`, `document`, `page`, `attachment`,
`annotation`, `xobject`, `structureRoot` and `structureElement`. Each invoked
form, appearance, image or image mask contributes its associations once per page. `xobjectNumber` and
`xobjectGeneration` identify the owning stream and are zero for other sources.
`structureNumber` and `structureGeneration` identify the owning structure
object. Root associations apply to every page. Elements and their ancestors
contribute once when reached through marked content or a matching annotation
or graphics object reference. Unused resources and hidden invocations
contribute no associations. `annotation` is the zero-based annotation index
or -1. File specification and stream object numbers retain their generations.
The reader reports both filename entries, the description, relationship, file system,
volatility, MIME type, creation and modification dates, and the declared
checksum in hex. It reports the encoded byte count separately from the size
and decoded length declarations. Missing lengths use -1.

Treat filenames, URLs, sizes and checksums as untrusted metadata. Reading a
page never fetches a URL, opens an attachment or verifies a checksum.
`filesComplete` reports discovery errors, including cyclic trees, unresolved
file references and inconsistent stream links. Traversal is limited to 32
levels, 4,096 tree nodes, 1,024 associations and 1 MiB of returned strings.
Structure discovery follows at most 32 ancestors per content item. It does
not enumerate unreferenced elements.

### Inspect structured objects

`readObject(source, objectNumber, model, generation = 0)` reads one
container at a time. Start with `readObject(source, 0, "FileTrailer")`. Pass the
`Root` field's `objectNumber` and `generation` to `readObject` with model
`Catalog`, then follow `Pages` with `PageTreeNodeRoot`. An unknown model,
missing object, incompatible container or failed read returns `undefined`.

Each result has a concrete `key`, matching `declaration` (including wildcards),
primitive `type`, `status`, string `value` and reference coordinates (zero for
direct values). Status is `ok`, `absent`, `missing`, `type`, `choice` or
`reference`. Byte strings use lowercase hex. Rectangles and matrices use
space-separated numbers. Other arrays and dictionaries report element counts,
and streams report encoded length. Reads are limited to 64 MiB of input,
4,096 fields, 64 KiB per input string and 1 MiB of keys and values.

`python3 modules/pdf/generate_model.py archive.zip` rebuilds `object_model.inc`
from the SHA-256 pinned PDF Association Arlington archive (Apache-2.0, see
`ARLINGTON-LICENSE.txt`). The 613 models describe primitive types, unconditional
presence and reference constraints, and simple name lists. The caller selects
the model. Reading fields does not evaluate conditional or inherited rules,
validate dates, interpret embedded content, or execute actions.

## Create and preview books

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
a PNG resource with a 2048-pixel long edge for A3 and 1024 pixels for smaller sheets and creates no PDF. `previewSize`
sets another long edge from 64 to 2048 pixels, for thumbnails. It and `previewPaperColor`
affect only the preview. `exportBookPdf` accepts up to 2048 leaves. Omit the
layout for bound A4 with alternating margins, or supply an explicit layout and
arrange the leaves in final sheet order. Both operations return `undefined` on
failure. See `pdf.ts` for illustration, poster, grid and ruled section fields.

### Split days and styling

Place up to 256 independent rectangles in a page's `rules` array. Use the same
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
vertical divider. The stroke is 0.25 mm wide unless `strokeWidth` sets another
width. The shared painter converts
quadratics to cubics for the existing Cairo and Android curve command.
Malformed styles fail the entire preview or export.

### Panels, pictures and free text

A section can also carry a filled panel, a picture and typeset text, so a book
page or cover needs no writing rules:

```ts
const page = { caption: "", hideFolio: true, rules: [
  { x: 14, y: 14, width: 120, height: 12, lines: 0, fill: "#FCECF2", radius: 1.8 },
  { x: 18, y: 16, width: 80, height: 8, lines: 0, ink: "#A63964",
    text: "Friday, 1 January 2027", textSize: 4.2 },
  { x: 44, y: 60, width: 60, height: 60, lines: 0, picture },
  { x: 14, y: 130, width: 120, height: 40, lines: 0,
    text: "First line\nSecond line", textSize: 3.6, leading: 5.4 }
] };
```

`fill` colors the box, with `radius` rounding its corners, or the inside of
`svgPath` when the section has one. A filled path is outlined only if it also
names an `ink`. `picture` is centred in its box at its own proportions. `text`
starts its first baseline one `textSize` below the top of the box. Newlines end
a line and long lines wrap at words. Text that needs more height than the box
has fails the page, so nothing is cut off. `align` is `"left"`, `"center"` or
`"right"`. `textSize` and `align` also apply to the section's `date`.

Linux returns an absolute private file path under the XDG Documents directory,
`Ziran/Print/ziran-book-XXXXXX.pdf`, defaulting to `$HOME/Documents` as the
Documents directory. Android retains its app cache export location.

Run `python3 modules/pdf/test-art.py` from the SDK checkout for isolated native
PDF and preview checks. It needs DejaVu Sans, Pillow, Poppler utilities and the
native packages listed in `service.json`. `test-android.py` compiles the C99
and Java providers with the Android NDK and SDK.

### Paper sizes and preview rotation

`BookLayout.paper` accepts `"A3" | "A4" | "A5" | "A6"`. Portrait dimensions
are A3 297×420 mm, A4 210×297 mm, A5 **148.5×210 mm** (preserved), and
A6 105×148 mm. `landscape` swaps the leaf dimensions. A5 `booklet: true`
continues to impose two 148.5×210 mm leaves on an A4 landscape side;
`booklet` and `staples` only apply to A5. An omitted layout retains bound A4.
Unknown explicit paper names fail rendering.

`previewTurns?: 0 | 1 | 2 | 3` defaults to 0 and rotates the **finished PNG**
clockwise by 0°, 90°, 180° or 270°. Odd turns swap bitmap width and height.
It does not reflow text, change crops, move guides or alter physical layout.
It is applied after the existing `turns` sheet transform. `exportBookPdf`
ignores this field entirely, even invalid values. Invalid preview turn values
fail preview rendering. Example:

```ts
const layout = { paper: "A3", landscape: false, booklet: false,
  staples: false, previewTurns: 1 } as const;
const image = previewBookSide(pages, font, layout);
const pdf = exportBookPdf(pages, "A3 document", font, layout);
```

Both rendering hosts, Linux and Android, use the same C99 physical geometry.
Android PDF page sizes retain the provider's integer-point rounding (within
half a point). Book export and sheet preview are unavailable on web.
The native regression checks actual PDF MediaBoxes, exact rotated bitmap
pixels and PDF rendering invariance for all sizes, orientations and quarter turns.

Run `bash modules/pdf/test-android-render.sh` from the SDK checkout for
40 Android native-graphics bitmap cases with exact quarter-turn pixel checks.
It uses cached Robolectric 4.16, JUnit 4.13.2, JDK 21 and Android SDK 36.
Android PdfDocument export is compiled by `test-android.py`; Robolectric does
not implement PdfDocument native creation, so the headless Android runner
exercises bitmap rendering only. Native PDF MediaBoxes and export rendering
are checked by `test-art.py`.

Reuse: this change extends this module's BSD-3-Clause C99 layout and Cairo
1.18.4 painter and Android Canvas/Bitmap provider. No new rendering library
or bitmap rotation algorithm is introduced; host transforms rotate only the
completed raster, and the existing painter owns content geometry.
