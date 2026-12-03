package cn.xinyu.lock;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.ImageFormat;
import android.hardware.Camera;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.google.zxing.BinaryBitmap;
import com.google.zxing.PlanarYUVLuminanceSource;
import com.google.zxing.ReaderException;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;

import java.io.IOException;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Pattern;

@SuppressWarnings("deprecation")
public final class WifiSetupScanner extends Activity implements SurfaceHolder.Callback {
    static final String CODE = "cn.xinyu.lock.SETUP_CODE";
    private static final Pattern VALID_CODE = Pattern.compile("[0-9a-f]{64}\\.[0-9a-f]{64}");
    private static final int CAMERA_PERMISSION = 1;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService decoder = Executors.newSingleThreadExecutor();
    private final QRCodeReader reader = new QRCodeReader();
    private Camera camera;
    private SurfaceHolder surface;
    private TextView hint;
    private boolean resumed;

    static boolean valid(String code) {
        return code != null && VALID_CODE.matcher(code).matches();
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        getWindow().setDecorFitsSystemWindows(false);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setOnApplyWindowInsetsListener((view, insets) -> {
            android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        hint = new TextView(this);
        hint.setGravity(Gravity.CENTER);
        hint.setTextSize(17);
        hint.setPadding(12, 20, 12, 20);
        hint.setText("将门锁屏幕上的配网二维码放在取景框内");
        page.addView(hint);
        SurfaceView preview = new SurfaceView(this);
        preview.getHolder().addCallback(this);
        page.addView(preview, new LinearLayout.LayoutParams(-1, 0, 1));
        Button cancel = new Button(this);
        cancel.setText("返回配网");
        cancel.setOnClickListener(view -> finish());
        page.addView(cancel);
        setContentView(page);
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.CAMERA}, CAMERA_PERMISSION);
        }
    }

    @Override protected void onResume() { super.onResume(); resumed = true; openCamera(); }
    @Override protected void onPause() { resumed = false; closeCamera(); super.onPause(); }
    @Override protected void onDestroy() { decoder.shutdownNow(); super.onDestroy(); }
    @Override public void surfaceCreated(SurfaceHolder holder) { surface = holder; openCamera(); }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {}
    @Override public void surfaceDestroyed(SurfaceHolder holder) { surface = null; closeCamera(); }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request != CAMERA_PERMISSION) return;
        if (results.length > 0 && results[0] == PackageManager.PERMISSION_GRANTED) openCamera();
        else hint.setText("扫码需要相机权限。你也可以返回手动输入配网码。");
    }

    private void openCamera() {
        if (!resumed || surface == null || camera != null ||
                checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) return;
        try {
            Camera.CameraInfo info = new Camera.CameraInfo();
            int id;
            for (id = 0; id < Camera.getNumberOfCameras(); id++) {
                Camera.getCameraInfo(id, info);
                if (info.facing == Camera.CameraInfo.CAMERA_FACING_BACK) break;
            }
            if (id == Camera.getNumberOfCameras()) throw new IOException("No rear camera");
            camera = Camera.open(id);
            Camera.Parameters params = camera.getParameters();
            params.setPreviewFormat(ImageFormat.NV21);
            List<String> focusModes = params.getSupportedFocusModes();
            if (focusModes != null && focusModes.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE)) {
                params.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
            }
            camera.setParameters(params);
            Camera.Size size = camera.getParameters().getPreviewSize();
            int rotation = getDisplay().getRotation();
            int degrees = rotation == Surface.ROTATION_90 ? 90 : rotation == Surface.ROTATION_180 ? 180 :
                    rotation == Surface.ROTATION_270 ? 270 : 0;
            camera.setDisplayOrientation((info.orientation - degrees + 360) % 360);
            camera.setPreviewDisplay(surface);
            camera.startPreview();
            readFrame(camera, size.width, size.height);
        } catch (IOException | RuntimeException e) {
            closeCamera();
            hint.setText("无法打开后置相机。请返回后重试，或手动输入配网码。");
        }
    }

    private void readFrame(Camera source, int width, int height) {
        if (camera != source || isFinishing()) return;
        source.setOneShotPreviewCallback((pixels, active) -> {
            if (camera != active || isFinishing()) return;
            decoder.execute(() -> {
                String code = decode(pixels, width, height);
                main.post(() -> {
                    if (camera != active || isFinishing()) return;
                    if (valid(code)) {
                        setResult(RESULT_OK, new Intent().putExtra(CODE, code));
                        finish();
                    } else {
                        if (code != null) hint.setText("请扫描门锁 Wi-Fi setup 页面上的配网二维码");
                        main.postDelayed(() -> readFrame(active, width, height), 120);
                    }
                });
            });
        });
    }

    private String decode(byte[] pixels, int width, int height) {
        if (pixels == null || pixels.length < width * height) return null;
        try {
            return reader.decode(new BinaryBitmap(new HybridBinarizer(new PlanarYUVLuminanceSource(
                    pixels, width, height, 0, 0, width, height, false)))).getText();
        } catch (ReaderException e) {
            return null;
        }
    }

    private void closeCamera() {
        main.removeCallbacksAndMessages(null);
        Camera active = camera;
        camera = null;
        if (active != null) {
            try { active.setPreviewCallback(null); active.stopPreview(); }
            catch (RuntimeException ignored) { }
            finally { active.release(); }
        }
    }
}
