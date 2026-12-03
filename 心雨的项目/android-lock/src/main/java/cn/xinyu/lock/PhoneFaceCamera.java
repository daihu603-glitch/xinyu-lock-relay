package cn.xinyu.lock;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageFormat;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.graphics.YuvImage;
import android.hardware.Camera;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

@SuppressWarnings("deprecation")
public final class PhoneFaceCamera extends Activity implements SurfaceHolder.Callback {
    static final String DEVICE = "lock_device";
    static final String ENROLL_PIN = "enroll_pin";
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private Camera camera;
    private SurfaceHolder surface;
    private TextView status;
    private Button start, toggle;
    private String device;
    private byte[] enrollPin;
    private boolean active, front, running;
    private int selected = -1, rotation, generation;
    private long retryAt;
    // Accessed only by the inference worker.
    private FaceModels models;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        device = getIntent().getStringExtra(DEVICE);
        enrollPin = getIntent().getByteArrayExtra(ENROLL_PIN);
        getIntent().removeExtra(ENROLL_PIN);
        if (device == null || !device.matches("[0-9a-f]{64}") ||
                enrollPin == null && !FaceCredential.exists(this, device)) {
            finish();
            return;
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        getWindow().setDecorFitsSystemWindows(false);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setOnApplyWindowInsetsListener((view, insets) -> {
            android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        status = new TextView(this);
        status.setTextSize(17);
        status.setPadding(20, 20, 20, 20);
        status.setText("把脸放到画面中央，光线充足时开始。");
        layout.addView(status);
        SurfaceView preview = new SurfaceView(this);
        preview.getHolder().addCallback(this);
        layout.addView(preview, new LinearLayout.LayoutParams(-1, 0, 1));
        toggle = new Button(this);
        toggle.setText("切换前后摄像头");
        toggle.setOnClickListener(view -> switchCamera());
        layout.addView(toggle);
        start = new Button(this);
        start.setText(enrollPin != null ? "开始录入" : "开始刷脸开锁");
        start.setEnabled(false);
        start.setOnClickListener(view -> begin());
        layout.addView(start);
        Button cancel = new Button(this);
        cancel.setText("取消");
        cancel.setOnClickListener(view -> finish());
        layout.addView(cancel);
        setContentView(layout);
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.CAMERA}, 1);
        }
    }

    @Override protected void onResume() {
        super.onResume();
        active = true;
        openCamera();
    }

    @Override protected void onPause() {
        active = false;
        closeCamera();
        super.onPause();
    }

    @Override protected void onDestroy() {
        if (enrollPin != null) Arrays.fill(enrollPin, (byte) 0);
        worker.execute(() -> { if (models != null) models.close(); });
        worker.shutdown();
        super.onDestroy();
    }

    @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(code, permissions, results);
        if (results.length > 0 && results[0] == PackageManager.PERMISSION_GRANTED) openCamera();
        else status.setText("请在手机设置中允许相机权限。");
    }

    @Override public void surfaceCreated(SurfaceHolder holder) { surface = holder; openCamera(); }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {}
    @Override public void surfaceDestroyed(SurfaceHolder holder) { surface = null; closeCamera(); }

    private int findCamera(int facing) {
        Camera.CameraInfo info = new Camera.CameraInfo();
        for (int i = 0; i < Camera.getNumberOfCameras(); i++) {
            Camera.getCameraInfo(i, info);
            if (info.facing == facing) return i;
        }
        return -1;
    }

    private void switchCamera() {
        int next = findCamera(front ? Camera.CameraInfo.CAMERA_FACING_BACK : Camera.CameraInfo.CAMERA_FACING_FRONT);
        if (next < 0) { status.setText("此手机没有另一侧摄像头。"); return; }
        closeCamera();
        selected = next;
        openCamera();
    }

    private void openCamera() {
        if (!active || surface == null || camera != null || isFinishing() ||
                checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) return;
        try {
            if (selected < 0) selected = findCamera(Camera.CameraInfo.CAMERA_FACING_FRONT);
            if (selected < 0) selected = findCamera(Camera.CameraInfo.CAMERA_FACING_BACK);
            if (selected < 0) throw new IllegalStateException("Camera unavailable");
            Camera.CameraInfo info = new Camera.CameraInfo();
            Camera.getCameraInfo(selected, info);
            front = info.facing == Camera.CameraInfo.CAMERA_FACING_FRONT;
            int angle = getDisplay().getRotation();
            int degrees = angle == Surface.ROTATION_90 ? 90 : angle == Surface.ROTATION_180
                    ? 180 : angle == Surface.ROTATION_270 ? 270 : 0;
            rotation = front ? (info.orientation + degrees) % 360 : (info.orientation - degrees + 360) % 360;
            camera = Camera.open(selected);
            camera.setDisplayOrientation(front ? (360 - rotation) % 360 : rotation);
            Camera.Parameters params = camera.getParameters();
            params.setPreviewFormat(ImageFormat.NV21);
            List<String> focus = params.getSupportedFocusModes();
            if (focus != null && focus.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_VIDEO)) {
                params.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_VIDEO);
            }
            Camera.Size nearest = null;
            for (Camera.Size size : params.getSupportedPreviewSizes()) {
                if (nearest == null || Math.abs(size.width - 640) < Math.abs(nearest.width - 640)) nearest = size;
            }
            if (nearest != null) params.setPreviewSize(nearest.width, nearest.height);
            camera.setParameters(params);
            camera.setPreviewDisplay(surface);
            camera.startPreview();
            start.setEnabled(true);
            toggle.setEnabled(true);
        } catch (Exception e) {
            closeCamera();
            status.setText("摄像头暂不可用，请退出后重试。");
        }
    }

    private static final class Attempt {
        final long deadline = SystemClock.elapsedRealtime() + 25000;
        final int direction = new SecureRandom().nextBoolean() ? 1 : -1;
        final boolean enrollment;
        float[] initial;
        float facingYaw;
        String instruction = "请正对摄像头。";
        int step;
        Attempt(boolean enrollment) { this.enrollment = enrollment; }
    }

    private void begin() {
        if (running || camera == null) return;
        if (SystemClock.elapsedRealtime() < retryAt) {
            status.setText("请等 5 秒再试。");
            return;
        }
        running = true;
        start.setEnabled(false);
        toggle.setEnabled(false);
        status.setText("请正对摄像头。");
        Attempt attempt = new Attempt(enrollPin != null);
        int current = ++generation;
        ui.postDelayed(() -> {
            if (valid(current)) timeout(attempt);
        }, 25000);
        capture(current, attempt);
    }

    private boolean valid(int current) {
        return running && generation == current && active && !isFinishing();
    }

    private void capture(int current, Attempt attempt) {
        if (!valid(current) || camera == null) return;
        if (SystemClock.elapsedRealtime() >= attempt.deadline) {
            timeout(attempt);
            return;
        }
        Camera.Size size = camera.getParameters().getPreviewSize();
        int frameRotation = rotation;
        try {
            camera.setOneShotPreviewCallback((data, source) -> {
                if (!valid(current) || source != camera) return;
                worker.execute(() -> analyze(data, size.width, size.height, frameRotation, current, attempt));
            });
        } catch (RuntimeException e) {
            stop("相机取景失败，请重试。");
        }
    }

    private void analyze(byte[] data, int width, int height, int frameRotation, int current, Attempt attempt) {
        if (models == null) {
            try {
                models = new FaceModels(getApplicationContext());
            } catch (Exception | LinkageError e) {
                ui.post(() -> {
                    if (valid(current)) stop("离线人脸模型启动失败。请确认已安装新版 APK，再重试。");
                });
                return;
            }
        }
        Bitmap image = null;
        try {
            image = frame(data, width, height, frameRotation);
            if (image == null) {
                ui.post(() -> { if (valid(current)) stop("无法读取相机画面。请切换前后摄像头后重试。"); });
                return;
            }
            FaceModels.Face face = models.detect(image);
            if (face == null) {
                advance(current, attempt, "请让一张清晰的人脸处于画面中央。");
                return;
            }
            float yaw = face.yaw();
            if ((attempt.step == 0 && Math.abs(yaw) > .17f) ||
                    (attempt.step == 2 && Math.abs(yaw - attempt.facingYaw) > .09f)) {
                advance(current, attempt, "请正对摄像头。");
                return;
            }
            if (attempt.step == 1 && (yaw - attempt.facingYaw) * attempt.direction < .15f) {
                advance(current, attempt, turnHint(attempt.direction));
                return;
            }
            if (!models.isLive(image, face)) {
                advance(current, attempt, "活体检测未通过，请调整光线和距离。");
                return;
            }
            float[] features = models.embedding(image, face);
            if (features == null) {
                advance(current, attempt, "无法识别人脸，请调整距离。");
                return;
            }
            try {
                if (attempt.step == 0) {
                    if (!attempt.enrollment && !matchesEnrollment(features)) {
                        ui.post(() -> { if (valid(current)) stop("人脸不匹配，未开锁。"); });
                        return;
                    }
                    attempt.initial = features.clone();
                    attempt.facingYaw = yaw;
                    attempt.step = 1;
                    advance(current, attempt, turnHint(attempt.direction));
                } else if (!matches(features, attempt.initial, FaceModels.MATCH)) {
                    ui.post(() -> { if (valid(current)) stop("验证中人脸发生变化，请重试。"); });
                } else if (attempt.step == 1) {
                    attempt.step = 2;
                    advance(current, attempt, "请转回，正对摄像头。");
                } else {
                    if (!attempt.enrollment && !matchesEnrollment(features)) {
                        ui.post(() -> { if (valid(current)) stop("人脸不匹配，未开锁。"); });
                        return;
                    }
                    float[] enrollment = attempt.enrollment ? features.clone() : null;
                    ui.post(() -> complete(current, enrollment));
                }
            } finally { Arrays.fill(features, 0); }
        } catch (Exception | LinkageError e) {
            ui.post(() -> { if (valid(current)) stop("手机人脸验证暂不可用，请退出后重试。"); });
        } finally {
            if (image != null) image.recycle();
        }
    }

    private static boolean matches(float[] a, float[] b, float threshold) {
        return FaceModels.similarity(a, b) >= threshold;
    }

    private boolean matchesEnrollment(float[] features) throws Exception {
        FaceCredential credential = FaceCredential.load(this, device);
        try { return matches(features, credential.embedding, FaceModels.MATCH); }
        finally { credential.clear(); }
    }

    private String turnHint(int direction) {
        // All inference coordinates use the unmirrored frame. Selfie preview is mirrored.
        return "请让鼻尖向画面" + (direction * (front ? -1 : 1) > 0 ? "右" : "左") + "侧缓慢转动。";
    }

    private void advance(int current, Attempt attempt, String hint) {
        ui.post(() -> {
            if (!valid(current)) return;
            attempt.instruction = hint;
            status.setText(hint);
            ui.postDelayed(() -> capture(current, attempt), 300);
        });
    }

    private void timeout(Attempt attempt) {
        stop("验证超时。最后提示：" + attempt.instruction);
    }

    private void complete(int current, float[] enrollment) {
        try {
            if (!valid(current)) return;
            if (enrollment != null) FaceCredential.save(this, device, enrollPin, enrollment);
            setResult(RESULT_OK, new Intent().putExtra(DEVICE, device));
            finish();
        } catch (Exception e) {
            stop("保存人脸凭据失败，请重新录入。");
        } finally { if (enrollment != null) Arrays.fill(enrollment, 0); }
    }

    private void stop(String message) {
        running = false;
        generation++;
        retryAt = SystemClock.elapsedRealtime() + 5000;
        status.setText(message);
        toggle.setEnabled(camera != null);
        start.setEnabled(camera != null);
    }

    private static Bitmap frame(byte[] data, int width, int height, int rotation) {
        ByteArrayOutputStream jpeg = new ByteArrayOutputStream();
        if (!new YuvImage(data, ImageFormat.NV21, width, height, null)
                .compressToJpeg(new Rect(0, 0, width, height), 95, jpeg)) return null;
        byte[] bytes = jpeg.toByteArray();
        Bitmap source = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
        if (source == null || rotation == 0) return source;
        Matrix matrix = new Matrix();
        matrix.postRotate(rotation);
        Bitmap upright = Bitmap.createBitmap(source, 0, 0, width, height, matrix, true);
        if (upright != source) source.recycle();
        return upright;
    }

    private void closeCamera() {
        ui.removeCallbacksAndMessages(null);
        running = false;
        generation++;
        if (start != null) start.setEnabled(false);
        Camera previous = camera;
        camera = null;
        if (previous != null) {
            try { previous.setPreviewCallback(null); previous.stopPreview(); }
            catch (RuntimeException ignored) {}
            finally { previous.release(); }
        }
    }
}
