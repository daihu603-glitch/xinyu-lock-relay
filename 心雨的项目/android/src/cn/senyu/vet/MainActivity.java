package cn.senyu.vet;

import android.Manifest;
import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.Matrix;
import android.media.ExifInterface;
import android.media.MediaPlayer;
import android.media.MediaRecorder;
import android.net.Uri;
import android.os.Bundle;
import android.provider.MediaStore;
import android.util.AtomicFile;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.net.ssl.HttpsURLConnection;

public final class MainActivity extends Activity {
    private static final String ORIGIN = "https://appassets.androidplatform.net";
    private static final int GALLERY = 101, CAMERA = 102, AUDIO = 103;
    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private WebView web;
    private AtomicFile state;
    private File media, recording;
    private MediaRecorder recorder;
    private MediaPlayer player;
    private int photoLimit;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        state = new AtomicFile(new File(getFilesDir(), "senyu.json"));
        media = new File(getFilesDir(), "media");
        media.mkdirs();
        if (saved != null) photoLimit = saved.getInt("photoLimit");
        getWindow().setStatusBarColor(Color.rgb(23, 75, 55));
        getWindow().setNavigationBarColor(Color.rgb(23, 75, 55));
        web = new WebView(this);
        web.setBackgroundColor(Color.rgb(245, 247, 240));
        web.getSettings().setJavaScriptEnabled(true);
        web.getSettings().setAllowFileAccess(false);
        web.getSettings().setAllowContentAccess(false);
        web.addJavascriptInterface(new Bridge(), "Senyu");
        web.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                return true;
            }
            @Override public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                Uri uri = request.getUrl();
                if (!"https".equals(uri.getScheme()) || !"appassets.androidplatform.net".equals(uri.getAuthority())) {
                    return request.isForMainFrame() ? empty() : null;
                }
                String path = uri.getPath();
                try {
                    if ("/index.html".equals(path)) return asset("text/html", "index.html");
                    if ("/app.js".equals(path)) return asset("text/javascript", "app.js");
                    if ("/style.css".equals(path)) return asset("text/css", "style.css");
                    if (path != null && path.startsWith("/media/")) {
                        File file = mediaFile(path.substring(7), "jpg");
                        return new WebResourceResponse("image/jpeg", null, new FileInputStream(file));
                    }
                } catch (Exception ignored) { }
                return empty();
            }
        });
        setContentView(web);
        web.loadUrl(ORIGIN + "/index.html");
    }

    private WebResourceResponse asset(String mime, String name) throws IOException {
        return new WebResourceResponse(mime, "UTF-8", getAssets().open(name));
    }

    private static WebResourceResponse empty() {
        return new WebResourceResponse("text/plain", "UTF-8", 404, "Not found",
                java.util.Collections.emptyMap(), new ByteArrayInputStream(new byte[0]));
    }

    private File mediaFile(String name, String ext) {
        if (name == null || !name.matches("[0-9a-f-]{36}\\." + ext)) {
            throw new IllegalArgumentException("Invalid media filename");
        }
        return new File(media, name);
    }

    private void event(String type, Object data) {
        String value = data instanceof JSONObject || data instanceof JSONArray ? data.toString() : JSONObject.quote(String.valueOf(data));
        runOnUiThread(() -> web.evaluateJavascript("window.senyuEvent(" + JSONObject.quote(type) + "," + value + ")", null));
    }

    private final class Bridge {
        @JavascriptInterface public synchronized String load() {
            if (!state.getBaseFile().exists()) return "{}";
            try { return new String(state.readFully(), StandardCharsets.UTF_8); }
            catch (IOException e) { return ""; }
        }

        @JavascriptInterface public synchronized boolean store(String json) {
            FileOutputStream output = null;
            try {
                output = state.startWrite();
                output.write(json.getBytes(StandardCharsets.UTF_8));
                output.getFD().sync();
                state.finishWrite(output);
                return true;
            } catch (IOException e) {
                if (output != null) state.failWrite(output);
                return false;
            }
        }

        @JavascriptInterface public void photo(boolean camera, int limit) {
            runOnUiThread(() -> selectPhotos(camera, limit));
        }
        @JavascriptInterface public void record() { runOnUiThread(MainActivity.this::startRecording); }
        @JavascriptInterface public void stop() { runOnUiThread(MainActivity.this::stopRecording); }
        @JavascriptInterface public void play(String name) { runOnUiThread(() -> playRecording(name)); }
        @JavascriptInterface public void sync(String id, String address, String token, String op, String arg) {
            io.execute(() -> {
                JSONObject reply = new JSONObject();
                try {
                    reply.put("id", id);
                    reply.put("body", request(address, token, op, arg));
                } catch (Exception e) {
                    try { reply.put("error", networkError(e)); } catch (Exception ignored) { }
                }
                event("sync", reply);
            });
        }
    }

    private String networkError(Exception e) {
        if (e instanceof java.net.UnknownHostException) return "服务器域名无法解析";
        if (e instanceof java.net.SocketTimeoutException) return "连接超时，请稍后重试";
        if (e instanceof javax.net.ssl.SSLException) return "服务器 HTTPS 证书验证失败";
        if (e instanceof ProtocolError) return e.getMessage();
        return "网络请求失败，请检查连接或服务地址";
    }

    private static final class ProtocolError extends IOException {
        ProtocolError(String text) { super(text); }
    }

    private Object request(String address, String token, String op, String arg) throws Exception {
        boolean photo = "photo".equals(op);
        boolean get = "read".equals(op);
        if (!photo && !get && !"write".equals(op)) throw new IllegalArgumentException();
        URL url = new URL(address + (photo ? "/api/photos" : "/api/data"));
        String host = url.getHost();
        if (!"https".equals(url.getProtocol()) || host.isEmpty() || url.getUserInfo() != null ||
                "appassets.androidplatform.net".equalsIgnoreCase(host) || url.getQuery() != null || url.getRef() != null) {
            throw new ProtocolError("请输入有效的 HTTPS 服务地址");
        }
        HttpsURLConnection conn = (HttpsURLConnection) url.openConnection();
        conn.setInstanceFollowRedirects(false);
        conn.setConnectTimeout(10000);
        conn.setReadTimeout(15000);
        conn.setRequestProperty("Accept", "application/json");
        if (!token.isEmpty()) conn.setRequestProperty("Authorization", "Bearer " + token);
        try {
            if (!get) {
                conn.setRequestMethod("POST");
                conn.setDoOutput(true);
                if (photo) {
                    File file = mediaFile(arg, "jpg");
                    String boundary = "senyu-" + UUID.randomUUID();
                    byte[] start = ("--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"photo.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n").getBytes(StandardCharsets.UTF_8);
                    byte[] end = ("\r\n--" + boundary + "--\r\n").getBytes(StandardCharsets.UTF_8);
                    conn.setRequestProperty("Content-Type", "multipart/form-data; boundary=" + boundary);
                    conn.setFixedLengthStreamingMode(start.length + file.length() + end.length);
                    try (InputStream in = new FileInputStream(file); OutputStream out = conn.getOutputStream()) {
                        out.write(start);
                        copy(in, out, 40L * 1024 * 1024);
                        out.write(end);
                    }
                } else {
                    byte[] body = arg.getBytes(StandardCharsets.UTF_8);
                    conn.setRequestProperty("Content-Type", "application/json; charset=UTF-8");
                    conn.setFixedLengthStreamingMode(body.length);
                    try (OutputStream out = conn.getOutputStream()) { out.write(body); }
                }
            }
            int status = conn.getResponseCode();
            if (status < 200 || status >= 300) throw new ProtocolError("服务器返回 HTTP " + status);
            try (InputStream in = conn.getInputStream(); ByteArrayOutputStream data = new ByteArrayOutputStream()) {
                copy(in, data, 16L * 1024 * 1024);
                String body = new String(data.toByteArray(), StandardCharsets.UTF_8).trim();
                if (!get && !photo && body.isEmpty()) return new JSONObject();
                JSONObject json;
                try { json = new JSONObject(body); }
                catch (Exception e) { throw new ProtocolError("服务器响应与小程序数据接口不兼容"); }
                if (json.has("error") || (json.has("success") && !json.optBoolean("success"))) {
                    throw new ProtocolError("服务器未接受这次操作");
                }
                return json;
            }
        } finally { conn.disconnect(); }
    }

    private void selectPhotos(boolean camera, int limit) {
        if (limit < 1 || limit > 6) return;
        photoLimit = limit;
        try {
            if (camera) {
                try (OutputStream ignored = new FileOutputStream(new File(getCacheDir(), "capture.jpg"))) { }
                Intent intent = new Intent(MediaStore.ACTION_IMAGE_CAPTURE);
                intent.putExtra(MediaStore.EXTRA_OUTPUT, CameraFileProvider.URI);
                intent.setClipData(ClipData.newRawUri("capture", CameraFileProvider.URI));
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                startActivityForResult(intent, CAMERA);
            } else {
                Intent intent = new Intent(Intent.ACTION_GET_CONTENT).setType("image/*");
                intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, limit > 1);
                startActivityForResult(intent, GALLERY);
            }
        } catch (Exception e) {
            event("error", "此设备无法打开相机或相册");
            event("photos", new JSONArray());
        }
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        out.putInt("photoLimit", photoLimit);
        super.onSaveInstanceState(out);
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (result != RESULT_OK) {
            if (code == CAMERA) new File(getCacheDir(), "capture.jpg").delete();
            if (code == CAMERA || code == GALLERY) event("photos", new JSONArray());
            return;
        }
        if (code == CAMERA || code == GALLERY) {
            int limit = photoLimit;
            io.execute(() -> {
                JSONArray photos = new JSONArray();
                try {
                    if (code == CAMERA) photos.put(savePhoto(CameraFileProvider.URI));
                    else if (data != null && data.getClipData() != null) {
                        ClipData clips = data.getClipData();
                        for (int index = 0; index < Math.min(limit, clips.getItemCount()); index++) {
                            photos.put(savePhoto(clips.getItemAt(index).getUri()));
                        }
                    } else if (data != null && data.getData() != null) photos.put(savePhoto(data.getData()));
                } catch (Exception e) { event("error", photos.length() > 0 ? "部分照片无法读取" : "无法读取照片"); }
                if (code == CAMERA) new File(getCacheDir(), "capture.jpg").delete();
                event("photos", photos);
            });
        }
    }

    private interface PhotoInput { InputStream open() throws IOException; }

    private String savePhoto(Uri uri) throws IOException {
        PhotoInput source = CameraFileProvider.URI.equals(uri)
                ? () -> new FileInputStream(new File(getCacheDir(), "capture.jpg"))
                : () -> getContentResolver().openInputStream(uri);
        BitmapFactory.Options bounds = new BitmapFactory.Options();
        bounds.inJustDecodeBounds = true;
        try (InputStream in = source.open()) { BitmapFactory.decodeStream(in, null, bounds); }
        if (bounds.outWidth < 1 || bounds.outHeight < 1) throw new IOException("Invalid image");
        BitmapFactory.Options opts = new BitmapFactory.Options();
        opts.inSampleSize = 1;
        while (Math.max(bounds.outWidth, bounds.outHeight) / opts.inSampleSize > 2048) opts.inSampleSize *= 2;
        int orientation = 1;
        try (InputStream in = source.open()) {
            orientation = new ExifInterface(in).getAttributeInt(ExifInterface.TAG_ORIENTATION, 1);
        } catch (IOException ignored) { }
        Bitmap bitmap;
        try (InputStream in = source.open()) { bitmap = BitmapFactory.decodeStream(in, null, opts); }
        if (bitmap == null) throw new IOException("Invalid image");
        Matrix transform = new Matrix();
        switch (orientation) {
            case 2: transform.setScale(-1, 1); break;
            case 3: transform.setRotate(180); break;
            case 4: transform.setScale(1, -1); break;
            case 5: transform.setRotate(90); transform.postScale(-1, 1); break;
            case 6: transform.setRotate(90); break;
            case 7: transform.setRotate(-90); transform.postScale(-1, 1); break;
            case 8: transform.setRotate(-90); break;
            default: break;
        }
        Bitmap corrected = Bitmap.createBitmap(bitmap, 0, 0, bitmap.getWidth(), bitmap.getHeight(), transform, true);
        String name = UUID.randomUUID() + ".jpg";
        File output = mediaFile(name, "jpg");
        try (OutputStream out = new FileOutputStream(output)) {
            if (!corrected.compress(Bitmap.CompressFormat.JPEG, 88, out)) throw new IOException("Image encoding failed");
        } catch (IOException e) {
            output.delete();
            throw e;
        } finally {
            if (corrected != bitmap) corrected.recycle();
            bitmap.recycle();
        }
        return name;
    }

    private static void copy(InputStream in, OutputStream out, long limit) throws IOException {
        byte[] buffer = new byte[16384];
        int size;
        while ((size = in.read(buffer)) != -1) {
            limit -= size;
            if (limit < 0) throw new IOException("Transfer limit exceeded");
            out.write(buffer, 0, size);
        }
    }

    private void startRecording() {
        if (recorder != null) return;
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[] {Manifest.permission.RECORD_AUDIO}, AUDIO);
            return;
        }
        try {
            releasePlayer();
            recording = mediaFile(UUID.randomUUID() + ".m4a", "m4a");
            recorder = new MediaRecorder();
            recorder.setAudioSource(MediaRecorder.AudioSource.MIC);
            recorder.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4);
            recorder.setAudioEncoder(MediaRecorder.AudioEncoder.AAC);
            recorder.setOutputFile(recording.getAbsolutePath());
            recorder.setMaxDuration(120000);
            recorder.setOnInfoListener((source, what, extra) -> {
                if (what == MediaRecorder.MEDIA_RECORDER_INFO_MAX_DURATION_REACHED) stopRecording();
            });
            recorder.prepare();
            recorder.start();
            event("recording", "");
        } catch (Exception e) {
            if (recorder != null) recorder.release();
            recorder = null;
            if (recording != null) recording.delete();
            event("error", "麦克风无法开始录音");
        }
    }

    @Override public void onRequestPermissionsResult(int code, String[] names, int[] grants) {
        super.onRequestPermissionsResult(code, names, grants);
        if (code != AUDIO) return;
        if (grants.length > 0 && grants[0] == PackageManager.PERMISSION_GRANTED) startRecording();
        else event("error", "请允许麦克风权限，或使用输入法语音转文字");
    }

    private void stopRecording() {
        if (recorder == null) return;
        try {
            recorder.stop();
            event("audio", recording.getName());
        } catch (Exception e) {
            recording.delete();
            event("error", "录音过短，无法保存");
            event("audio", "");
        } finally {
            recorder.release();
            recorder = null;
        }
    }

    private void playRecording(String name) {
        try {
            releasePlayer();
            player = new MediaPlayer();
            player.setDataSource(mediaFile(name, "m4a").getAbsolutePath());
            player.setOnCompletionListener(source -> releasePlayer());
            player.prepare();
            player.start();
        } catch (Exception e) {
            releasePlayer();
            event("error", "录音无法播放");
        }
    }

    private void releasePlayer() {
        if (player != null) player.release();
        player = null;
    }

    @Override public void onBackPressed() {
        web.evaluateJavascript("window.senyuBack()", result -> {
            if (!"true".equals(result)) super.onBackPressed();
        });
    }

    @Override protected void onResume() {
        super.onResume();
        if (web != null) web.evaluateJavascript("window.senyuResume && window.senyuResume()", null);
    }

    @Override protected void onStop() {
        stopRecording();
        releasePlayer();
        super.onStop();
    }
}
