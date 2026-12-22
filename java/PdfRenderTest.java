package com.ziran.modules;

import static org.junit.Assert.*;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.atomic.AtomicReference;
import org.json.JSONArray;
import org.json.JSONObject;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, manifest = Config.NONE)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class PdfRenderTest {
    private static JSONObject request(double w, double h, boolean booklet, int turns,
        int view, boolean snap) throws Exception {
        JSONArray ops =
            new JSONArray("[[3,1,0,0,0,0,0],[4,2,0,0,0,0,0],[5,7,11,0,0,0,0],[6,38,24,"
                + "0,0,0,0],[10,0,0,0,0,0,0],[3,0,0,1,0,0,0],[5,53,70,0,0,0,"
                + "0],[6,76,89,0,0,0,0],[10,0,0,0,0,0,0]]");
        JSONArray pages = new JSONArray().put(new JSONObject()
                .put("rules", new JSONArray())
                .put("__ruleOps", ops)
                .put("hideFolio", true));
        if (booklet)
            pages.put(new JSONObject().put("blank", true));
        return new JSONObject()
            .put("op", "book")
            .put("font", new JSONObject())
            .put("pages", pages)
            .put("preview", snap)
            .put("layout",
                new JSONObject()
                    .put("previewPaperColor", "#EFE4CD")
                    .put("staples", true))
            .put("__sheet",
                new JSONObject()
                    .put("width", w)
                    .put("height", h)
                    .put("booklet", booklet)
                    .put("turns", turns)
                    .put("previewTurns", view)
                    .put("previewSize", 0));
    }
    private static Bitmap preview(Pdf pdf, JSONObject q) throws Exception {
        JSONObject reply = new JSONObject(pdf.call(q.toString()));
        assertTrue(reply.toString(), reply.optBoolean("previewReady"));
        byte[] bytes = pdf.takePreview();
        return BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
    }
    @Test
    public void dimensionsAndFinishedPixels() throws Exception {
        Pdf pdf = new Pdf(RuntimeEnvironment.getApplication(), new AtomicReference<>());
        pdf.setFont(Files.readAllBytes(
            Path.of("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")));
        int count = 0;
        try {
            for (double[] edges : new double[][] {
                     {297, 420}, {210, 297}, {148.5, 210}, {105, 148}, {297, 210}}) {
                boolean booklet = edges[0] == 297 && edges[1] == 210;
                for (boolean landscape : new boolean[] {false, true}) {
                    double w = landscape && !booklet ? edges[1] : edges[0];
                    double h = landscape && !booklet ? edges[0] : edges[1];
                    for (int turns = 0; turns < 4; turns++) {
                        Bitmap base =
                            preview(pdf, request(w, h, booklet, turns, 0, true));
                        float scale = (Math.max(w, h) == 420 ? 2048 : 1024) / (float) Math.max(w, h);
                        int bw =
                            (int) Math.ceil((float) (turns % 2 == 0 ? w : h) * scale);
                        int bh =
                            (int) Math.ceil((float) (turns % 2 == 0 ? h : w) * scale);
                        assertEquals(bw, base.getWidth());
                        assertEquals(bh, base.getHeight());
                        for (int view = 0; view < 4; view++) {
                            Bitmap actual =
                                preview(pdf, request(w, h, booklet, turns, view, true));
                            assertEquals(view % 2 == 0 ? bw : bh, actual.getWidth());
                            assertEquals(view % 2 == 0 ? bh : bw, actual.getHeight());
                            int[] src = new int[bw * bh], dst = new int[bw * bh];
                            base.getPixels(src, 0, bw, 0, 0, bw, bh);
                            actual.getPixels(dst, 0, actual.getWidth(), 0, 0,
                                actual.getWidth(), actual.getHeight());
                            for (int y = 0; y < bh; y++)
                                for (int x = 0; x < bw; x++) {
                                    int dx = view == 1 ? bh - 1 - y
                                        : view == 2    ? bw - 1 - x
                                        : view == 3    ? y
                                                       : x;
                                    int dy = view == 1 ? x
                                        : view == 2    ? bh - 1 - y
                                        : view == 3    ? bw - 1 - x
                                                       : y;
                                    assertEquals(src[y * bw + x],
                                        dst[dy * actual.getWidth() + dx]);
                                }
                            actual.recycle();
                        }
                        base.recycle();
                        count++;
                    }
                }
            }
            System.out.println(
                count + " Android bitmap dimension/rotation cases passed");
        } finally {
            pdf.close();
        }
    }
}
