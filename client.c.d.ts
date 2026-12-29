import type { Resource } from "ziran";
import type { BookLayout, BookPage, PdfObjectField, PdfPage, PdfView } from "./pdf";

/** Read a zero-based page. The next successful read replaces the live image. */
export function readPage(
  source: Resource,
  page: number,
  edge: number,
  view?: PdfView
): PdfPage | undefined;
/** Inspect one indirect object with an Arlington model. Object zero is the trailer. */
export function readObject(
  source: Resource,
  objectNumber: number,
  model: string,
  generation?: number
): PdfObjectField[] | undefined;

export function exportBookPdf(
  pages: BookPage[],
  title: string,
  font: Resource,
  layout?: BookLayout
): string | undefined;

export function previewBookSide(
  pages: BookPage[],
  font: Resource,
  layout: BookLayout
): Resource | undefined;
