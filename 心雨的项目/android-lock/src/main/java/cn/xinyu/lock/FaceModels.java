package cn.xinyu.lock;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;

import ai.onnxruntime.OnnxTensor;
import ai.onnxruntime.OrtEnvironment;
import ai.onnxruntime.OrtSession;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.nio.FloatBuffer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Locale;

final class FaceModels implements AutoCloseable {
    static final int FEATURES = 128;
    static final float MATCH = 0.50f;
    private static final int DETECTION_SIZE = 640;
    private static final float[] LANDMARKS = {38.2946f, 51.6963f, 73.5318f, 51.5014f,
            56.0252f, 71.7366f, 41.5493f, 92.3655f, 70.7299f, 92.2041f};
    private final OrtEnvironment env = OrtEnvironment.getEnvironment();
    private OrtSession detector, recognizer, liveness;

    FaceModels(Context context) throws Exception {
        try (OrtSession.SessionOptions options = new OrtSession.SessionOptions()) {
            options.setIntraOpNumThreads(2);
            options.setSessionLogLevel(ai.onnxruntime.OrtLoggingLevel.ORT_LOGGING_LEVEL_ERROR);
            detector = load(context, options, "yunet.onnx");
            recognizer = load(context, options, "sface.onnx");
            liveness = load(context, options, "mini.onnx");
        } catch (Exception e) {
            close();
            throw e;
        }
    }

    private OrtSession load(Context context, OrtSession.SessionOptions options, String name) throws Exception {
        try (InputStream stream = context.getAssets().open("face/" + name)) {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            byte[] buffer = new byte[32768];
            for (int count; (count = stream.read(buffer)) != -1; ) bytes.write(buffer, 0, count);
            return env.createSession(bytes.toByteArray(), options);
        }
    }

    static final class Face {
        final RectF bounds;
        final float[] points;
        final float score;
        Face(RectF bounds, float[] points, float score) {
            this.bounds = bounds;
            this.points = points;
            this.score = score;
        }

        float yaw() {
            float middle = (points[0] + points[2]) / 2f;
            return (points[4] - middle) / Math.max(1f, Math.abs(points[2] - points[0]));
        }
    }

    Face detect(Bitmap frame) throws Exception {
        float scale = DETECTION_SIZE / (float) Math.max(frame.getWidth(), frame.getHeight());
        Bitmap image = crop(frame, new RectF(0, 0, frame.getWidth(), frame.getHeight()),
                DETECTION_SIZE, DETECTION_SIZE, scale * frame.getWidth(), scale * frame.getHeight());
        ArrayList<Face> candidates = new ArrayList<>();
        try (OnnxTensor input = tensor(image, false);
             OrtSession.Result result = detector.run(Collections.singletonMap("input", input))) {
            for (int stride : new int[]{8, 16, 32}) {
                String suffix = String.format(Locale.ROOT, "_%d", stride);
                float[][] cls = output(result, "cls" + suffix), obj = output(result, "obj" + suffix);
                float[][] box = output(result, "bbox" + suffix), points = output(result, "kps" + suffix);
                int columns = DETECTION_SIZE / stride;
                for (int i = 0; i < cls.length; i++) {
                    float score = (float) Math.sqrt(clamp(cls[i][0], 1) * clamp(obj[i][0], 1));
                    if (!(score >= 0.83f)) continue;
                    float col = i % columns, row = i / columns, unit = stride / scale;
                    float cx = (col + box[i][0]) * unit, cy = (row + box[i][1]) * unit;
                    float halfWidth = (float) Math.exp(box[i][2]) * unit / 2f;
                    float halfHeight = (float) Math.exp(box[i][3]) * unit / 2f;
                    RectF bounds = new RectF(cx - halfWidth, cy - halfHeight, cx + halfWidth, cy + halfHeight);
                    if (!Float.isFinite(halfWidth) || !Float.isFinite(halfHeight) ||
                            !bounds.intersects(0, 0, frame.getWidth(), frame.getHeight())) continue;
                    float[] facePoints = new float[10];
                    for (int j = 0; j < 10; j += 2) {
                        facePoints[j] = (col + points[i][j]) * unit;
                        facePoints[j + 1] = (row + points[i][j + 1]) * unit;
                    }
                    candidates.add(new Face(bounds, facePoints, score));
                }
            }
        } finally { image.recycle(); }
        candidates.sort((a, b) -> Float.compare(b.score, a.score));
        if (candidates.isEmpty()) return null;
        Face best = candidates.get(0);
        for (int i = 1; i < candidates.size(); i++) {
            if (overlap(best.bounds, candidates.get(i).bounds) < 0.30f) return null;
        }
        RectF b = best.bounds;
        int side = Math.min(frame.getWidth(), frame.getHeight());
        if (b.width() < side * .22f || b.width() > side * .66f || b.left < 0 || b.top < 0 ||
                b.right > frame.getWidth() || b.bottom > frame.getHeight()) return null;
        return best;
    }

    boolean isLive(Bitmap frame, Face face) throws Exception {
        RectF b = face.bounds;
        float scale = Math.min(2.7f, Math.min(frame.getWidth() / b.width(), frame.getHeight() / b.height()));
        float width = b.width() * scale, height = b.height() * scale;
        float x = clamp(b.centerX() - width / 2, frame.getWidth() - width);
        float y = clamp(b.centerY() - height / 2, frame.getHeight() - height);
        Bitmap image = crop(frame, new RectF(x, y, x + width, y + height), 80, 80, 80, 80);
        try (OnnxTensor input = tensor(image, false);
             OrtSession.Result result = liveness.run(Collections.singletonMap("input", input))) {
            float[] values = ((float[][]) result.get(0).getValue())[0];
            double live = 1.0 / (1.0 + Math.exp(values[0] - values[1]) + Math.exp(values[2] - values[1]));
            return live >= .90;
        } finally { image.recycle(); }
    }

    float[] embedding(Bitmap frame, Face face) throws Exception {
        Matrix alignment = align(face.points);
        if (alignment == null) return null;
        Bitmap image = Bitmap.createBitmap(112, 112, Bitmap.Config.ARGB_8888);
        try {
            new Canvas(image).drawBitmap(frame, alignment, new Paint(Paint.FILTER_BITMAP_FLAG));
            try (OnnxTensor input = tensor(image, true);
                 OrtSession.Result result = recognizer.run(Collections.singletonMap("data", input))) {
                float[] values = ((float[][]) result.get(0).getValue())[0];
                float energy = similarity(values, values);
                if (values.length != FEATURES || !(energy > 0) || !Float.isFinite(energy)) return null;
                float norm = (float) Math.sqrt(energy);
                for (int i = 0; i < values.length; i++) values[i] /= norm;
                return values;
            }
        } finally { image.recycle(); }
    }

    private static Matrix align(float[] points) {
        float x = 0, y = 0, u = 0, v = 0;
        for (int i = 0; i < 10; i += 2) {
            x += points[i] / 5f; y += points[i + 1] / 5f;
            u += LANDMARKS[i] / 5f; v += LANDMARKS[i + 1] / 5f;
        }
        float a = 0, b = 0, energy = 0;
        for (int i = 0; i < 10; i += 2) {
            float dx = points[i] - x, dy = points[i + 1] - y;
            float du = LANDMARKS[i] - u, dv = LANDMARKS[i + 1] - v;
            a += dx * du + dy * dv;
            b += dx * dv - dy * du;
            energy += dx * dx + dy * dy;
        }
        if (!(energy > 1) || !Float.isFinite(energy)) return null;
        a /= energy;
        b /= energy;
        Matrix matrix = new Matrix();
        matrix.setValues(new float[]{a, -b, u - a*x + b*y, b, a, v - b*x - a*y, 0, 0, 1});
        return matrix;
    }

    static float similarity(float[] a, float[] b) {
        if (a.length != b.length) return Float.NaN;
        float value = 0;
        for (int i = 0; i < a.length; i++) value += a[i] * b[i];
        return value;
    }

    private OnnxTensor tensor(Bitmap image, boolean rgb) throws Exception {
        int w = image.getWidth(), h = image.getHeight(), length = w*h;
        int[] pixels = new int[length];
        image.getPixels(pixels, 0, w, 0, 0, w, h);
        FloatBuffer channels = FloatBuffer.allocate(3*length);
        for (int i = 0; i < length; i++) {
            channels.put(i, (pixels[i] >> (rgb ? 16 : 0)) & 255);
            channels.put(i + length, (pixels[i] >> 8) & 255);
            channels.put(i + 2*length, (pixels[i] >> (rgb ? 0 : 16)) & 255);
        }
        return OnnxTensor.createTensor(env, channels, new long[]{1, 3, h, w});
    }

    private static float[][] output(OrtSession.Result result, String key) throws Exception {
        return ((float[][][]) result.get(key).get().getValue())[0];
    }

    private static Bitmap crop(Bitmap source, RectF rect, int width, int height, float drawnWidth, float drawnHeight) {
        Bitmap target = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(target);
        canvas.drawColor(Color.BLACK);
        Matrix matrix = new Matrix();
        matrix.setRectToRect(rect, new RectF(0, 0, drawnWidth, drawnHeight), Matrix.ScaleToFit.FILL);
        canvas.clipRect(0, 0, drawnWidth, drawnHeight);
        canvas.drawBitmap(source, matrix, new Paint(Paint.FILTER_BITMAP_FLAG));
        return target;
    }

    private static float overlap(RectF a, RectF b) {
        float area = Math.max(0, Math.min(a.right, b.right) - Math.max(a.left, b.left)) *
                Math.max(0, Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top));
        return area / (a.width()*a.height() + b.width()*b.height() - area);
    }

    private static float clamp(float value, float max) { return Math.max(0, Math.min(value, max)); }

    @Override public void close() {
        for (OrtSession session : new OrtSession[]{detector, recognizer, liveness}) {
            if (session != null) try { session.close(); } catch (Exception ignored) { }
        }
    }
}
