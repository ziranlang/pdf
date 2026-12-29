import type { Resource } from "ziran";

export { readObject, readPage, previewBookSide, exportBookPdf } from "./client.c";

export interface BookLayer {
  picture: Resource;
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface BookItem {
  picture: Resource;
  caption: string;
}

/** A centred text box with a soft white background. All dimensions are in mm. */
export interface BookLabel {
  caption: string;
  x: number;
  y: number;
  width: number;
  height: number;
  size: number;
  /** Omit the soft white backing when false. */
  background?: boolean;
  /** Text color as #RRGGBB. */
  color?: string;
}

export interface BookPage {
  /** Fill the printable area with picture. Fit layers and labels in sheet mm. */
  poster?: { margin: number; labels: BookLabel[]; fit?: "cover" | "contain" };
  /** A two-column illustration grid with the page caption as its heading. */
  items?: BookItem[];
  picture?: Resource;
  caption: string;
  /** Fraction of the image height occupied by the illustration. */
  crop?: number;
  layers?: BookLayer[];
  /** Start a chapter on a right-hand page for duplex binding. */
  rightHand?: boolean;
  /** Optional logical page label for a prearranged print run. */
  folio?: number;
  /** Omit the printed number without changing page order or binding margins. */
  hideFolio?: boolean;
  /** Explicit cover typography; omitted preserves legacy first-page detection. */
  cover?: boolean;
  /** Ruled writing sections in millimetres from the unrotated page top-left. */
  rules?: BookRuleSection[];
  blank?: boolean;
}

/** One checklist row of a ruled section: a 3 mm checkbox with its text. */
export interface BookRuleTask {
  text: string;
  checked: boolean;
}

/**
 * A ruled writing section. Rows start under the heading and column labels.
 * It can also hold a filled panel, a picture, a path or free text, drawn in
 * that order below its heading and rows.
 */
export interface BookRuleSection {
  /** Millimetres from the top-left of the unrotated page. */
  x: number;
  y: number;
  width: number;
  height: number;
  /** Drawn centred at the section top; titles, covers and labels use 0 lines. */
  heading?: string;
  /** Extra millimetres after the heading, before the date and rows. */
  headingGap?: number;
  /** #RRGGBB for text, headings, dates, column labels, rules and path strokes. */
  ink?: string;
  /** Absolute M/L/Q/C/Z stroke in a 0 0 40 20 viewBox stretched to this box. */
  svgPath?: string;
  /** Stroke width of svgPath in millimetres, 0.05 to 5; defaults to 0.25. */
  strokeWidth?: number;
  /** #RRGGBB inside svgPath, or behind the whole box when there is no path.
   * A filled path is outlined only when `ink` is set too. */
  fill?: string;
  /** Corner radius of a filled box in millimetres; defaults to 0. */
  radius?: number;
  /** Picture centred in the box at its own proportions. */
  picture?: Resource;
  /** Text without writing rules. Newlines end a line, long lines wrap at
   * words, and text that does not fit the box fails the page. */
  text?: string;
  /** Type size of `text` and `date` in millimetres, 1 to 100. */
  textSize?: number;
  /** Baseline distance of `text` in millimetres; defaults to 1.4 × textSize. */
  leading?: number;
  /** Alignment of `text` (default left) and `date` (default center). */
  align?: "left" | "center" | "right";
  /** ISO date printed below the optional heading, without a divider. */
  date?: string;
  /** Moon phase fraction 0..1 (0 new, 0.5 full); icon only, never labelled. */
  moon?: number;
  /** Plain ruled rows. */
  lines: number;
  /** Row pitch in millimetres; defaults to the free height divided by the rows. */
  spacing?: number;
  body?: string;
  /** Checklist rows drawn with 3 mm checkboxes. */
  tasks?: BookRuleTask[];
  /** Split the section into ruled and checkbox columns with subheaders. */
  columns?: "notes_tasks" | "tasks" | "notes";
  /** Width fraction of the notes column in notes_tasks mode, 0.2–0.8, default 0.5. */
  notesShare?: number;
  /** Localized subheader above the notes column. */
  notesLabel?: string;
  /** Localized subheader above the tasks column. */
  tasksLabel?: string;
}

/** A booklet arranges two A5 leaves per A4 side. Pages are supplied in print order. */
export interface BookLayout {
  paper: "A3" | "A4" | "A5" | "A6";
  landscape: boolean;
  booklet: boolean;
  staples: boolean;
  /** The dashed line where a booklet sheet folds; default true. */
  foldLine?: boolean;
  /** Two short grey lines with a thin white edge on the fold where the staples
   * go, for a cover. A staple hides them. Ignored with `staples`; default false. */
  stapleLines?: boolean;
  /** Clockwise quarter turns of the complete imposed sheet. */
  turns?: number;
  /** Manual multi-pass printing: one copy, one side, normal order, no n-up. */
  simplex?: boolean;
  /** Mirror moon phase icons for a southern-hemisphere reader; default true. */
  moonSouthern?: boolean;
  /** Paper stock color for preview only. */
  previewPaperColor?: string;
  /** Clockwise quarter turns of the finished bitmap only; default 0.
   * Ignored by exportBookPdf. Does not change sheet layout or PDF turns. */
  previewTurns?: 0 | 1 | 2 | 3;
  /** Long edge of the preview bitmap, 64 to 2048 pixels. Small pictures stay
   * sharp when drawn near the size they are shown at. Ignored by exportBookPdf. */
  previewSize?: number;
}

export interface PdfBorderDetails {
  /** PDF style S, B, D, I or U. */
  style: string;
  horizontalRadius: number;
  verticalRadius: number;
  /** Effective dash and gap lengths in default user space. */
  dashes: number[];
  /** S for ordinary borders, C for cloudy borders. */
  effect: string;
  intensity: number;
}

export interface PdfAnnotation {
  subtype: string;
  /** Page coordinates in points, [x1, y1, x2, y2]. */
  rect: number[];
  flags: number;
  name: string;
  contents: string;
  modified: string;
  color: string;
  /** Negative when no border width is available. */
  borderWidth: number;
  /** Null when no border or applicable border effect was supplied. */
  borderDetails: PdfBorderDetails | null;
  /** PDF user-space coordinates in file order. Absent arrays are empty. */
  quadPoints: number[];
  line: number[];
  /** PDF ending styles. FreeText uses only the start. Empty when inapplicable. */
  startEnding: string;
  endEnding: string;
  /** Signed leader length and nonnegative extension and offset in user space. */
  leaderLength: number;
  leaderExtension: number;
  leaderOffset: number;
  showCaption: boolean;
  /** Inline or Top for Line annotations, otherwise empty. */
  captionPosition: string;
  /** Horizontal and vertical caption offsets for Line annotations. */
  captionOffset: number[];
  vertices: number[];
  callout: number[];
  /** Left, bottom, right and top differences from the annotation rectangle. */
  insets: number[];
  /** One sequence of x,y pairs per pen stroke. */
  inkList: number[][];
  interiorColor: string;
  author: string;
  subject: string;
  created: string;
  opacity: number;
  language: string;
  blendMode: string;
  /** Original markup for display as untrusted data. */
  richContents: string;
  intent: string;
  replyType: string;
  icon: string;
  state: string;
  stateModel: string;
  /** Parent tree key, or -1 when absent. */
  structureParent: number;
  /** Explicit nonstroking opacity, or -1 when absent. */
  fillOpacity: number;
  /** Indices in this page's annotations, or -1 when unlinked. */
  popup: number;
  popupParent: number;
  inReplyTo: number;
  open: boolean;
}

/** Explicit viewer attributes used for optional-content visibility only. */
export interface PdfView {
  /** Language tag such as es-PY. */
  language?: string;
  name?: string;
  title?: string;
  organization?: string;
}

/** Metadata for one file reference. Paths and declared sizes are untrusted. */
export interface PdfFile {
  source:
    | "nameTree"
    | "document"
    | "page"
    | "attachment"
    | "annotation"
    | "xobject"
    | "structureRoot"
    | "structureElement";
  key: string;
  filename: string;
  unicodeName: string;
  description: string;
  relationship: string;
  fileSystem: string;
  mime: string;
  created: string;
  modified: string;
  /** Declared bytes in hexadecimal. No integrity verification is implied. */
  checksum: string;
  /** Zero-based annotation index or -1 for document and page references. */
  annotation: number;
  objectNumber: number;
  generation: number;
  /** Zero when no embedded stream is linked. */
  streamNumber: number;
  streamGeneration: number;
  /** Invoked form, image or mask owning the association. Zero for other sources. */
  xobjectNumber: number;
  xobjectGeneration: number;
  /** Owning structure root or element. Zero for other sources and direct objects. */
  structureNumber: number;
  structureGeneration: number;
  /** Declared size, encoded stream length and decoded length hint use -1 when absent. */
  size: number;
  encodedLength: number;
  decodedLength: number;
  volatile: boolean;
}

/** One parent or child step in a GoToE route. Numeric selectors use -1 when absent. */
export interface PdfTargetStep {
  relation: "P" | "C";
  nameHex: string | null;
  page: number;
  pageKeyHex: string | null;
  annotation: number;
  annotationName: string | null;
}

export interface PdfNavigation {
  /** Annotation index, or -1 for page events and outline actions. */
  annotation: number;
  action: "Dest" | "GoTo" | "GoToR" | "GoToE" | "Named" | "URI";
  /** Index of the action containing this Next entry, or -1 for the primary target. */
  parent: number;
  command: "" | "FirstPage" | "LastPage" | "NextPage" | "PrevPage";
  /** Remote GoTo file and exact destination key bytes, never opened. */
  filename: string;
  keyType: "" | "name" | "string";
  keyHex: string;
  newWindow: boolean | null;
  /** Declared embedded-document route, never followed. */
  targetPath: PdfTargetStep[];
  /** Zero-based local or remote page, or -1 for a URI or remote named target. */
  page: number;
  fit: "" | "Fit" | "FitB" | "FitH" | "FitV" | "FitBH" | "FitBV" | "FitR" | "XYZ";
  /** Destination operands in PDF order. Null retains the current value. */
  args: (number | null)[];
  /** Untrusted ASCII URI reference and the catalog's declared base. */
  uri: string;
  base: string;
  isMap: boolean;
}

export interface PdfWidgetAction extends PdfNavigation {
  /** A for activation or the PDF additional action event name. */
  trigger: string;
}

export interface PdfPageAction extends PdfNavigation {
  /** Page open/close or Screen activation, pointer and visibility events. */
  trigger: "O" | "C" | "A" | "E" | "X" | "D" | "U" | "PO" | "PC" | "PV" | "PI";
}

export interface PdfLink extends PdfNavigation {
  highlight: "I" | "N" | "O" | "P";
}

export interface PdfWidgetIcon {
  state: string;
  objectNumber: number;
  generation: number;
  decodedLength: number;
  /** Form bounds after its own matrix. */
  bounds: number[];
  /** Unclipped page rectangle for icon-only or overlaid layouts, otherwise null. */
  fittedRect: number[] | null;
}

export interface PdfWidgetAppearance {
  icons: PdfWidgetIcon[];
  scaleWhen: string;
  scaleType: string;
  iconAlignment: number[];
  fitBounds: boolean;
  /** Split caption advance and font height in user units when explicitly measurable. */
  captionSize: number[] | null;
  /** Counterclockwise degrees relative to the page, normalized to 0..359. */
  rotation: number;
  borderColor: string;
  backgroundColor: string;
  caption: string;
  rolloverCaption: string;
  downCaption: string;
  /** PDF caption placement code, 0 through 6. */
  textPosition: number;
}

export interface PdfWidget {
  /** Widget highlight mode N, I, O, P or T. Defaults to I. */
  highlight: string;
  appearance: PdfWidgetAppearance | null;
  annotation: number;
  kind:
    "text" | "checkbox" | "radio" | "pushButton" | "listBox" | "comboBox" | "signature";
  name: string;
  alternate: string;
  mapping: string;
  flags: number;
  /** Stored field values. Button names omit the PDF slash. */
  values: string[];
  defaults: string[];
  appearanceState: string;
  defaultAppearance: string;
  /** Negative when the text length is unrestricted. */
  maxLength: number;
  alignment: number;
  /** Parallel choice export and display strings in option order. */
  exports: string[];
  labels: string[];
  indices: number[];
  topIndex: number;
}

export interface PdfOutline {
  title: string;
  /** Index in outlines, or -1 for a top-level bookmark. */
  parent: number;
  visible: boolean;
  expanded: boolean;
  color: string;
  italic: boolean;
  bold: boolean;
  structureNumber: number;
  structureGeneration: number;
  /** Passive destinations. Each action parent indexes this bookmark's list. */
  actions: PdfNavigation[];
}

/** A reading region in an article's circular sequence. */
export interface PdfBead {
  objectNumber: number;
  generation: number;
  page: number;
  /** Index in the requested page's B array, or -1 when absent. */
  pageOrder: number;
  rect: number[];
}

export interface PdfArticle {
  objectNumber: number;
  generation: number;
  title: string;
  author: string;
  metadataNumber: number;
  metadataGeneration: number;
  beads: PdfBead[];
}

export type PdfWindowMode =
  "UseNone" | "UseOutlines" | "UseThumbs" | "UseOC" | "UseAttachments";

export interface PdfTransition {
  style:
    | "R"
    | "Split"
    | "Blinds"
    | "Box"
    | "Wipe"
    | "Dissolve"
    | "Glitter"
    | "Fly"
    | "Push"
    | "Cover"
    | "Uncover"
    | "Fade";
  /** Transition time in seconds. */
  duration: number;
  vertical: boolean;
  outward: boolean;
  /** Degrees counterclockwise, or null for a stationary Fly effect. */
  direction: number | null;
  scale: number;
  opaque: boolean;
}

export interface PdfBoxGuide {
  box: "CropBox" | "BleedBox" | "TrimBox" | "ArtBox";
  rect: number[];
  color: string;
  width: number;
  /** An empty pattern denotes a solid line. */
  dashes: number[];
}

/** Passive document preferences resolved for the requested page. */
export interface PdfPresentation {
  boxGuides: PdfBoxGuide[];
  printScaling: "AppDefault" | "None";
  enforcePrintScaling: boolean;
  duplex: "Simplex" | "DuplexFlipLongEdge" | "DuplexFlipShortEdge" | null;
  pickTrayByPDFSize: boolean;
  numCopies: number | null;
  /** Inclusive one-based pairs. An empty list leaves selection to the viewer. */
  printPageRange: number[];
  printSelected: boolean | null;
  /** Seconds before advancing, or null for manual navigation. */
  advanceAfter: number | null;
  transition: PdfTransition | null;
  layout:
    | "SinglePage"
    | "OneColumn"
    | "TwoColumnLeft"
    | "TwoColumnRight"
    | "TwoPageLeft"
    | "TwoPageRight";
  mode: PdfWindowMode | "FullScreen";
  windowMode: PdfWindowMode;
  rightToLeft: boolean;
  side: "single" | "left" | "right";
  /** Zero-based opposite page or -1 for an unpaired page. */
  facingPage: number;
  hideToolbar: boolean;
  hideMenubar: boolean;
  hideWindowUI: boolean;
  fitWindow: boolean;
  centerWindow: boolean;
  displayDocTitle: boolean;
  windowTitle: string | null;
  viewArea: number[];
  viewClip: number[];
  printArea: number[];
  printClip: number[];
  complete: boolean;
}

/** Decoded document information and the requested page's modification date.
 * Dates use ISO 8601 and omit the offset when no time zone was supplied. */
export interface PdfMetadata {
  title: string | null;
  author: string | null;
  subject: string | null;
  keywords: string | null;
  creator: string | null;
  producer: string | null;
  pdfxVersion: string | null;
  language: string | null;
  created: string | null;
  modified: string | null;
  pageModified: string | null;
  trapped: "True" | "False" | "Unknown";
  appleKeywords: string[];
  complete: boolean;
}

export interface PdfCollectionField {
  key: string;
  label: string;
  subtype:
    | "S"
    | "N"
    | "D"
    | "F"
    | "Desc"
    | "Size"
    | "CompressedSize"
    | "ModDate"
    | "CreationDate";
  visible: boolean;
  editable: boolean;
  /** Zero-based sort priority or -1 when unused. */
  sortRank: number;
  ascending: boolean;
}

export interface PdfCollectionCell {
  value: string | number | null;
  prefix: string | null;
}

export interface PdfCollectionFolder {
  id: number;
  /** Index in folders, or -1 for the root. */
  parent: number;
  name: string;
  description: string | null;
  created: string | null;
  modified: string | null;
  cells: PdfCollectionCell[];
}

export interface PdfCollection {
  folders: PdfCollectionFolder[];
  /** Folder index for each row, or -1 when unassigned. */
  rowFolders: number[];
  splitDirection: "H" | "V" | "N" | null;
  /** Percentage, omitted for an unsplit view. */
  splitPosition: number | null;
  colors: {
    background: string | null;
    cardBackground: string | null;
    cardBorder: string | null;
    primaryText: string | null;
    secondaryText: string | null;
  };
  view: "D" | "T" | "H" | "C";
  /** Index into files or -1 when the cover page is displayed. */
  initialFile: number;
  fields: PdfCollectionField[];
  /** Rows follow the embedded name tree. Columns follow fields. */
  rows: PdfCollectionCell[][];
  complete: boolean;
}

export interface PdfNumberFormat {
  unit: string;
  factor: number;
  fraction: "D" | "F" | "R" | "T";
  denominator: number;
  fixed: boolean;
  thousands: string;
  decimal: string;
  prefix: string;
  suffix: string;
  unitFirst: boolean;
}

export interface PdfMeasure {
  ratio: string;
  origin: number[];
  /** Dimensions in the first X and Y units, before display rotation. */
  width: number;
  height: number;
  yToX: number | null;
  x: PdfNumberFormat[];
  y: PdfNumberFormat[];
  distance: PdfNumberFormat[];
  area: PdfNumberFormat[];
  angle: PdfNumberFormat[];
  slope: PdfNumberFormat[];
}

export interface PdfCoordinateSystem {
  type: "GEOGCS" | "PROJCS";
  epsg: number | null;
  wkt: string | null;
}

export interface PdfGeospatial {
  source: PdfCoordinateSystem;
  display: PdfCoordinateSystem | null;
  units: string[];
  /** Declared boundary polygon and control points in default page space. */
  bounds: number[];
  pagePoints: number[];
  /** Corresponding latitude/longitude or projected easting/northing pairs. */
  groundPoints: number[];
  /** Row-major projected transform, empty when inapplicable or absent. */
  matrix: number[];
}

export interface PdfViewport {
  geospatial: PdfGeospatial | null;
  name: string | null;
  box: number[];
  measure: PdfMeasure | null;
}

export interface PdfOutputProfile {
  objectNumber: number;
  generation: number;
  components: number;
  colorSpace: "GRAY" | "RGB" | "CMYK";
  deviceClass: string;
  version: string;
  alternate: string;
  range: number[];
  encodedLength: number;
  decodedLength: number;
  declaredLength: number | null;
}

/** Declared external profile metadata. URLs are passive, untrusted strings. */
export interface PdfProfileReference {
  name: string | null;
  colorSpace: string | null;
  versionHex: string | null;
  checksumHex: string | null;
  colorants: string[];
  urls: string[];
}

export interface PdfOutputIntent {
  profileReference: PdfProfileReference | null;
  subtype: "GTS_PDFX" | "GTS_PDFA1" | "ISO_PDFE1";
  identifier: string;
  condition: string | null;
  registry: string | null;
  info: string | null;
  profile: PdfOutputProfile | null;
}

export interface PdfRequirementHandler {
  kind: "JS" | "NoOp";
  /** Untrusted declaration. The reader never executes it. */
  script: string | null;
}

export interface PdfRequirementExtension {
  prefix: string;
  base: string;
  level: number;
}

/** A requested capability, independent of the viewer's actual support. */
export interface PdfRequirement {
  kind: string;
  penalty: number | null;
  version: string | null;
  extensions: PdfRequirementExtension[];
  handlers: PdfRequirementHandler[];
  filter: string | null;
  targetNumber: number;
  targetGeneration: number;
}

export interface PdfPage {
  requirements: PdfRequirement[];
  requirementsComplete: boolean;
  outputIntents: PdfOutputIntent[];
  outputIntentsComplete: boolean;
  /** True when the page supplies its own output intent array. */
  pageOutputIntents: boolean;
  viewports: PdfViewport[];
  viewportsComplete: boolean;
  collection: PdfCollection | null;
  metadata: PdfMetadata;
  presentation: PdfPresentation;
  openActions: PdfNavigation[];
  openActionsComplete: boolean;
  articles: PdfArticle[];
  articlesComplete: boolean;
  outlines: PdfOutline[];
  outlinesComplete: boolean;
  widgets: PdfWidget[];
  widgetsComplete: boolean;
  widgetActions: PdfWidgetAction[];
  widgetActionsComplete: boolean;
  pageActions: PdfPageAction[];
  pageActionsComplete: boolean;
  /** Points per default user-space unit. Width and height are rotated sizes in points. */
  userUnit: number;
  rotation: 0 | 90 | 180 | 270;
  /** Unrotated user-space rectangles. The effective crop is clipped to the media. */
  mediaBox: number[];
  cropBox: number[];
  bleedBox: number[];
  trimBox: number[];
  artBox: number[];
  links: PdfLink[];
  linksComplete: boolean;
  /** Logical page label. Without a label tree, the one-based page number. */
  label: string;
  /** False when the requested label is malformed or exceeds reader limits. */
  labelComplete: boolean;
  annotations: PdfAnnotation[];
  annotationsComplete: boolean;
  files: PdfFile[];
  filesComplete: boolean;
  count: number;
  width: number;
  height: number;
  text: string;
  image: Resource;
}

export interface PdfObjectField {
  key: string;
  declaration: string;
  type: string;
  status: string;
  value: string;
  objectNumber: number;
  generation: number;
}
