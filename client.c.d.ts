type Transport = (request: string) => string | undefined;

export function pdf_export_book(
  transport: Transport,
  pages: unknown,
  title: string,
  font: unknown,
  layout: unknown,
  preview: boolean
): unknown;

export function pdf_read(
  transport: Transport,
  source: unknown,
  page: number,
  edge: number
): unknown;

export function pdf_read_object_fields(
  transport: Transport,
  source: unknown,
  number: number,
  model: string,
  generation: number
): unknown;
