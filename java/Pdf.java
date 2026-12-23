package com.ziran.modules;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.pdf.PdfDocument;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicReference;
import org.json.JSONArray;
import org.json.JSONObject;

/** Android device painter. Geometry follows pdf/book.c, in sheet millimetres. */
public final class Pdf {
    private final Context context;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private byte[] fontBytes, preview;
    private ByteBuffer sfnt;
    private int cmap;
    private final ArrayList<byte[]> images = new ArrayList<>();
    private final ArrayList<String> imageFormats = new ArrayList<>();
    private long imageBytes;
    private File fontFile;

    public Pdf(Context context, AtomicReference<Activity> window) {
        this.context = context;
    }
    public synchronized void clearImages() {
        images.clear();
        imageFormats.clear();
        imageBytes = 0;
    }
    private static int graySize(byte[] bytes, int offset) {
        if (bytes.length < 8)
            throw new IllegalArgumentException("image-gray");
        return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getInt(offset);
    }
    public synchronized long setImage(byte[] bytes, String mime) {
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        boolean gray = "image/x-ziran-gray".equals(mime);
        if (gray) {
            options.outWidth = graySize(bytes, 0);
            options.outHeight = graySize(bytes, 4);
        } else {
            BitmapFactory.decodeByteArray(bytes, 0, bytes.length, options);
        }
        long pixels = (long) options.outWidth * options.outHeight;
        if (options.outWidth <= 0 || options.outHeight <= 0
            || pixels > 16L * 1024 * 1024
            || bytes.length > 128L * 1024 * 1024 - imageBytes)
            throw new IllegalArgumentException("image-dimensions");
        if (gray && pixels + 8 != bytes.length)
            throw new IllegalArgumentException("image-gray");
        // Retain encoded bytes, decoding one illustration at a time while painting.
        images.add(bytes);
        imageFormats.add(mime);
        imageBytes += bytes.length;
        return ((long) options.outWidth << 32) | (options.outHeight & 0xffffffffL);
    }
    private int u16(int at) {
        return sfnt.getShort(at) & 65535;
    }
    private long u32(int at) {
        return sfnt.getInt(at) & 0xffffffffL;
    }
    private int offset(long at) {
        if (at < 0 || at >= sfnt.capacity())
            throw new IllegalArgumentException("font-offset");
        return (int) at;
    }
    public synchronized void setFont(byte[] bytes) throws Exception {
        // Read the supplied font's own cmap: Paint.hasGlyph also searches Android
        // system fonts and therefore cannot enforce the no-substitution contract.
        cmap = 0;
        sfnt = ByteBuffer.wrap(bytes).order(ByteOrder.BIG_ENDIAN);
        int tables = u16(4);
        for (int i = 0; i < tables; i++) {
            int record = 12 + i * 16;
            if (sfnt.getInt(record) != 0x636d6170)
                continue;
            int base = offset(u32(record + 8));
            int entries = u16(base + 2);
            for (int j = 0; j < entries; j++) {
                int entry = base + 4 + j * 8;
                int platform = u16(entry), encoding = u16(entry + 2);
                if (platform != 0
                    && !(platform == 3 && (encoding == 1 || encoding == 10)))
                    continue;
                int sub = offset(base + u32(entry + 4));
                int format = u16(sub);
                if (format == 12 || (format == 4 && cmap == 0))
                    cmap = sub;
            }
        }
        if (cmap == 0)
            throw new IllegalArgumentException("font-cmap");
        File next = File.createTempFile("ziran-font-", ".ttf", context.getCacheDir());
        try (FileOutputStream out = new FileOutputStream(next)) {
            out.write(bytes);
        }
        try {
            ink.setTypeface(Typeface.createFromFile(next));
        } catch (RuntimeException error) {
            next.delete();
            throw error;
        }
        if (fontFile != null)
            fontFile.delete();
        fontFile = next;
        fontBytes = bytes;
    }
    private boolean glyph(int code) {
        if (u16(cmap) == 12) {
            long groups = u32(cmap + 12);
            if (groups > fontBytes.length / 12)
                throw new IllegalArgumentException("font-cmap");
            for (int i = 0; i < groups; i++) {
                int at = cmap + 16 + i * 12;
                if (code >= u32(at) && code <= u32(at + 4))
                    return u32(at + 8) + code - u32(at) != 0;
            }
        } else if (code <= 65535) {
            int count = u16(cmap + 6) / 2;
            int ends = cmap + 14, starts = ends + count * 2 + 2;
            int deltas = starts + count * 2, offsets = deltas + count * 2;
            for (int i = 0; i < count; i++) {
                if (code < u16(starts + i * 2) || code > u16(ends + i * 2))
                    continue;
                int offset = u16(offsets + i * 2);
                int value = offset == 0
                    ? code
                    : u16(offsets + i * 2 + offset + 2 * (code - u16(starts + i * 2)));
                return value != 0 && ((value + u16(deltas + i * 2)) & 65535) != 0;
            }
        }
        return false;
    }
    private void text(Canvas c, String text, float x, float baseline, float width,
        float size, boolean centered) {
        if (text.isEmpty())
            return;
        for (int at = 0; at < text.length();) {
            int code = text.codePointAt(at);
            if (!glyph(code))
                throw new IllegalArgumentException("font-glyph");
            at += Character.charCount(code);
        }
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(Color.rgb(51, 51, 51));
        ink.setTextSize(size);
        int end = text.length();
        while (end > 0 && ink.measureText(text, 0, end) > width)
            end = text.offsetByCodePoints(end, -1);
        if (centered && end != text.length())
            throw new IllegalArgumentException("heading-width");
        c.drawText(text, 0, end,
            centered ? x + (width - ink.measureText(text, 0, end)) / 2 : x, baseline,
            ink);
    }
    private static float number(JSONObject o, String key, double initial) {
        double value = o.optDouble(key, initial);
        if (Double.isNaN(value) || Double.isInfinite(value))
            throw new IllegalArgumentException(key);
        return (float) value;
    }
    public synchronized double measure(String text, double size) {
        ink.setTextSize((float) size);
        return ink.measureText(text);
    }
    private void ruleOps(Canvas c, JSONArray ops) throws Exception {
        Path path = new Path();
        Matrix matrix = new Matrix();
        ArrayDeque<Matrix> matrices = new ArrayDeque<>();
        ArrayDeque<Paint> paints = new ArrayDeque<>();
        boolean newSubPath = false;
        for (int i = 0; i < ops.length(); i++) {
            JSONArray cmd = ops.getJSONArray(i);
            int op = cmd.getInt(0);
            float a = (float) cmd.getDouble(1), b = (float) cmd.getDouble(2),
                  d = (float) cmd.getDouble(3), e = (float) cmd.getDouble(4),
                  f = (float) cmd.getDouble(5);
            switch (op) {
                case 0:
                    c.save();
                    matrices.push(new Matrix(matrix));
                    paints.push(new Paint(ink));
                    break;
                case 1:
                    c.restore();
                    matrix = matrices.pop();
                    ink.set(paints.pop());
                    break;
                case 2: {
                    Path clip = new Path();
                    clip.addRect(a, b, a + d, b + e, Path.Direction.CW);
                    clip.transform(matrix);
                    c.clipPath(clip);
                    break;
                }
                case 3:
                    ink.setColor(Color.rgb(
                        Math.round(a * 255), Math.round(b * 255), Math.round(d * 255)));
                    break;
                case 4:
                    ink.setStrokeWidth(a);
                    break;
                case 5:
                case 6: {
                    float[] point = {a, b};
                    matrix.mapPoints(point);
                    if (op == 5)
                        path.moveTo(point[0], point[1]);
                    else
                        path.lineTo(point[0], point[1]);
                    break;
                }
                case 7: {
                    if (cmd.length() == 8) {
                        Matrix inverse = new Matrix();
                        if (!matrix.invert(inverse))
                            throw new IllegalArgumentException("art-matrix");
                        path.transform(inverse);
                        path.arcTo(new RectF(a - d, b - d, a + d, b + d),
                            (float) Math.toDegrees(e), (float) Math.toDegrees(f - e),
                            newSubPath);
                        path.transform(matrix);
                        newSubPath = false;
                        break;
                    }
                    Path arc = new Path();
                    arc.addArc(new RectF(a - d, b - d, a + d, b + d),
                        (float) Math.toDegrees(e), (float) Math.toDegrees(f - e));
                    arc.transform(matrix);
                    path.addPath(arc);
                    break;
                }
                case 8:
                    path.close();
                    break;
                case 9:
                case 10:
                    ink.setStyle(op == 9 ? Paint.Style.FILL : Paint.Style.STROKE);
                    c.drawPath(path, ink);
                    path.reset();
                    break;
                case 11:
                    matrix.preTranslate(a, b);
                    break;
                case 12:
                    matrix.preScale(a, b);
                    break;
                case 13: {
                    String value = cmd.getString(6);
                    for (int at = 0; at < value.length();) {
                        int code = value.codePointAt(at);
                        if (!glyph(code))
                            throw new IllegalArgumentException("font-glyph");
                        at += Character.charCount(code);
                    }
                    c.save();
                    c.concat(matrix);
                    ink.setStyle(Paint.Style.FILL);
                    ink.setTextSize(d);
                    c.drawText(value, a, b, ink);
                    c.restore();
                    break;
                }
                case 14: {
                    int id = Math.round(f);
                    byte[] bytes = images.get(id);
                    Bitmap image;
                    if ("image/x-ziran-gray".equals(imageFormats.get(id))) {
                        int w = graySize(bytes, 0), h = graySize(bytes, 4);
                        int[] pixels = new int[w * h];
                        for (int n = 0; n < pixels.length; n++) {
                            int v = bytes[8 + n] & 255;
                            pixels[n] = Color.rgb(v, v, v);
                        }
                        image =
                            Bitmap.createBitmap(pixels, w, h, Bitmap.Config.ARGB_8888);
                    } else {
                        image = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
                    }
                    if (image == null)
                        throw new IllegalArgumentException("image-decode");
                    c.save();
                    try {
                        c.concat(matrix);
                        c.clipRect(a, b, a + d, b + e);
                        // Crop the uniformly scaled source, preserving its aspect.
                        float scale = d / image.getWidth();
                        Paint bitmapInk = new Paint(Paint.FILTER_BITMAP_FLAG);
                        c.drawBitmap(image, null,
                            new RectF(a, b, a + d, b + image.getHeight() * scale),
                            bitmapInk);
                    } finally {
                        c.restore();
                        image.recycle();
                    }
                    break;
                }
                case 15: {
                    float[] points = {a, b, d, e, f, (float) cmd.getDouble(7)};
                    matrix.mapPoints(points);
                    path.cubicTo(points[0], points[1], points[2], points[3], points[4],
                        points[5]);
                    break;
                }
                case 16:
                    ink.setColor(Color.argb(Math.round(e * 255), Math.round(a * 255),
                        Math.round(b * 255), Math.round(d * 255)));
                    break;
                case 17:
                    matrix.preRotate((float) Math.toDegrees(a));
                    break;
                case 18:
                    newSubPath = true;
                    break;
                default:
                    throw new IllegalArgumentException("rule-op");
            }
        }
        if (!matrices.isEmpty())
            throw new IllegalArgumentException("rule-stack");
    }
    private void leaf(Canvas c, JSONObject page, float width, float height, int folio)
        throws Exception {
        if (page.optBoolean("blank"))
            return;
        JSONArray rules = page.optJSONArray("rules");
        if (rules != null) {
            ruleOps(c, page.getJSONArray("__ruleOps"));
            if (!page.optBoolean("hideFolio") && !page.optBoolean("cover"))
                text(c, Integer.toString(page.optInt("folio", folio)), 0, height - 8,
                    width, 3, true);
        } else {
            c.save();
            c.scale(25.4f / 72, 25.4f / 72);
            ruleOps(c, page.getJSONArray("__artOps"));
            c.restore();
        }
    }
    private File exportRoot() throws Exception {
        File root = new File(context.getCacheDir(), "ziran-print");
        if (!root.isDirectory() && !root.mkdirs())
            throw new IOException("export-directory");
        return root;
    }
    private JSONObject book(JSONObject q) throws Exception {
        if (fontBytes == null || !q.has("font"))
            throw new IllegalArgumentException("font");
        JSONArray pages = q.getJSONArray("pages");
        if (pages.length() == 0 || pages.length() > 2048)
            throw new IllegalArgumentException("pages");
        JSONObject layout = q.optJSONObject("layout");
        if (layout == null)
            layout = new JSONObject();
        JSONObject sheet = q.getJSONObject("__sheet");
        boolean booklet = sheet.getBoolean("booklet");
        boolean snap = q.optBoolean("preview");
        int slots = booklet ? 2 : 1;
        if (pages.length() % slots != 0 || (snap && pages.length() != slots))
            throw new IllegalArgumentException("pages");
        float sw = (float) sheet.getDouble("width"),
              sh = (float) sheet.getDouble("height");
        int turns = sheet.getInt("turns");
        float outW = turns % 2 == 0 ? sw : sh, outH = turns % 2 == 0 ? sh : sw;
        PdfDocument doc = snap ? null : new PdfDocument();
        File output = null;
        Bitmap bitmap = null;
        try {
            if (!snap)
                output = File.createTempFile("ziran-book-", ".pdf", exportRoot());
            int folio = 1;
            for (int at = 0; at < pages.length(); at += slots) {
                PdfDocument.Page pdfPage = null;
                Canvas c;
                if (snap) {
                    float edge = Math.max(outW, outH);
                    int size = sheet.getInt("previewSize");
                    float scale = (size > 0 ? size : edge > 300 ? 2048 : 1024) / edge;
                    bitmap = Bitmap.createBitmap((int) Math.ceil(outW * scale),
                        (int) Math.ceil(outH * scale), Bitmap.Config.ARGB_8888);
                    c = new Canvas(bitmap);
                    c.scale(scale, scale);
                } else {
                    pdfPage = doc.startPage(new PdfDocument.PageInfo
                            .Builder(Math.round(outW * 72 / 25.4f),
                                Math.round(outH * 72 / 25.4f), at / slots + 1)
                            .create());
                    c = pdfPage.getCanvas();
                    c.scale(72 / 25.4f, 72 / 25.4f);
                }
                try {
                    String paper = layout.optString("previewPaperColor", "#FFFFFF");
                    if (snap && !paper.matches("#[0-9a-fA-F]{6}"))
                        throw new IllegalArgumentException("preview-paper-color");
                    c.drawColor(snap ? Color.parseColor(paper) : Color.WHITE);
                    c.save();
                    for (int n = 0; n < turns; n++) {
                        c.translate((turns - n) % 2 != 0 ? sh : sw, 0);
                        c.rotate(90);
                    }
                    for (int j = 0; j < slots; j++) {
                        c.save();
                        c.translate(j * sw / slots, 0);
                        c.clipRect(0, 0, sw / slots, sh);
                        leaf(c, pages.getJSONObject(at + j), sw / slots, sh, folio++);
                        c.restore();
                    }
                    if (booklet) {
                        ink.setColor(Color.GRAY);
                        ink.setStrokeWidth(.2f);
                        if (layout.optBoolean("foldLine", true))
                            c.drawLine(sw / 2, 0, sw / 2, sh, ink);
                        if (layout.optBoolean("staples"))
                            for (int n = 1; n <= 3; n += 2) {
                                c.drawLine(sw / 2 - 1.8f, sh * n / 4, sw / 2 + 1.8f,
                                    sh * n / 4, ink);
                                c.drawLine(sw / 2, sh * n / 4 - 2.1f, sw / 2,
                                    sh * n / 4 + 2.1f, ink);
                            }
                        else if (layout.optBoolean("stapleLines"))
                            for (int i = 0; i < 2; i++) {
                                float reach = i == 0 ? 5.15f : 5;
                                ink.setColor(i == 0 ? Color.WHITE : 0xFF4D4D4D);
                                ink.setStrokeWidth(i == 0 ? .7f : .4f);
                                for (int n = 1; n <= 3; n += 2)
                                    c.drawLine(sw / 2, sh * n / 4 - reach, sw / 2,
                                        sh * n / 4 + reach, ink);
                            }
                    }
                    c.restore();
                } finally {
                    if (pdfPage != null)
                        doc.finishPage(pdfPage);
                }
            }
            if (snap) {
                int previewTurns = sheet.getInt("previewTurns");
                if (previewTurns != 0) {
                    Matrix rotation = new Matrix();
                    rotation.setRotate(previewTurns * 90);
                    Bitmap rotated = Bitmap.createBitmap(bitmap, 0, 0,
                        bitmap.getWidth(), bitmap.getHeight(), rotation, false);
                    if (rotated != bitmap) {
                        bitmap.recycle();
                        bitmap = rotated;
                    }
                }
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, out))
                    throw new IllegalStateException("preview");
                preview = out.toByteArray();
                return new JSONObject().put("previewReady", true);
            }
            try (FileOutputStream out = new FileOutputStream(output)) {
                doc.writeTo(out);
            }
            return new JSONObject().put("path", output.getAbsolutePath());
        } catch (Exception error) {
            if (output != null)
                output.delete();
            throw error;
        } finally {
            clearImages();
            if (doc != null)
                doc.close();
            if (bitmap != null)
                bitmap.recycle();
        }
    }
    public synchronized byte[] takePreview() {
        byte[] result = preview;
        preview = null;
        return result;
    }
    public synchronized String call(String input) {
        try {
            JSONObject q = new JSONObject(input);
            if ("book".equals(q.optString("op")))
                return book(q).toString();
            return "{\"error\":\"request\"}";
        } catch (Exception error) {
            return new JSONObjectError(error.getMessage()).text;
        }
    }
    private static final class JSONObjectError {
        final String text;
        JSONObjectError(String error) {
            String result = "{\"error\":\"render\"}";
            try {
                result = new JSONObject()
                             .put("error", error == null ? "render" : error)
                             .toString();
            } catch (Exception ignored) {
            }
            text = result;
        }
    }
    public synchronized void close() {
        clearImages();
        if (fontFile != null)
            fontFile.delete();
        fontFile = null;
        fontBytes = null;
        sfnt = null;
        preview = null;
    }
}
