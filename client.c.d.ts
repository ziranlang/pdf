type Transport = (request: string) => string | undefined;

export function pdf_export_book(
  transport: Transport,
  pages: unknown,
  title: string,
  font: unknown,
  layout: unknown,
  preview: boolean
): unknown;
