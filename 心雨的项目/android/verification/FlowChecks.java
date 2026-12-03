package cn.senyu.vet.verification;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.view.ViewGroup;
import android.webkit.WebView;
import java.io.File;
import java.io.FileOutputStream;
import java.lang.reflect.Method;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;

public final class FlowChecks extends Instrumentation {
    private WebView web;

    @Override public void onCreate(Bundle arguments) {
        super.onCreate(arguments);
        start();
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            Intent launch = new Intent(Intent.ACTION_MAIN).setClassName("cn.senyu.vet", "cn.senyu.vet.MainActivity");
            Activity activity = startActivitySync(launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            runOnMainSync(() -> web = (WebView) ((ViewGroup) activity.findViewById(android.R.id.content)).getChildAt(0));
            await("document.querySelector('#screen')?.textContent.includes('出诊工作台')", "home loads");
            check("state.visits.length === 0", "run on a clean emulator install");
            tap("go", "visit");
            js("document.querySelector('#visit-form').requestSubmit()");
            check("document.querySelector('#message').textContent.includes('必填')", "required fields");
            fill("TestFarm", "123-456", "Barn-7", "First-check", "75.50");
            tap("drug", "m1");
            set("[data-dose=m1]", "2.25");
            js("document.querySelector('[name=followDate]').value=date();document.querySelector('[name=followDate]').dispatchEvent(new Event('change',{bubbles:true}))");

            getUiAutomation().grantRuntimePermission("cn.senyu.vet", "android.permission.RECORD_AUDIO");
            tap("record", "");
            await("document.querySelector('[data-action=stop]') !== null", "microphone starts");
            Thread.sleep(1250);
            tap("stop", "");
            await("document.querySelector('[data-action=play]') !== null", "recording saved");
            tap("play", "");
            check("state.draft.audio.endsWith('.m4a')", "audio attached");

            File photo = new File(activity.getCacheDir(), "capture.jpg");
            Bitmap image = Bitmap.createBitmap(64, 64, Bitmap.Config.ARGB_8888);
            image.eraseColor(0xff398354);
            try (FileOutputStream output = new FileOutputStream(photo)) { image.compress(Bitmap.CompressFormat.JPEG, 85, output); }
            image.recycle();
            Method callback = activity.getClass().getDeclaredMethod("onActivityResult", int.class, int.class, Intent.class);
            callback.setAccessible(true);
            runOnMainSync(() -> {
                try { callback.invoke(activity, 102, Activity.RESULT_OK, null); }
                catch (Exception error) { throw new AssertionError(error); }
            });
            await("document.querySelector('.photos img')?.naturalWidth === 64", "camera result saved and displayed");
            js("document.querySelector('#visit-form').requestSubmit()");
            check("page === 'records' && state.visits.length === 1 && state.pending.length === 1", "offline create and queue");
            set("#search", "First-check");
            check("document.querySelectorAll('#results .entry').length === 1", "search diagnosis");
            set("#search", "no-matching-record");
            check("document.querySelector('#results').textContent.includes('没有符合条件')", "empty search");
            set("#search", "123456");
            js("document.querySelector('#results .entry').click()");
            check("dialog.textContent.includes('75.50') && dialog.textContent.includes('2.25') && dialog.querySelector('.photos img')", "record detail");
            tap("close", "");

            tap("go", "visit");
            fill("TestFarm", "123456", "Barn-7", "Second-check", "12");
            js("document.querySelector('#visit-form').requestSubmit()");
            tap("go", "clients");
            check("document.querySelectorAll('#results .entry').length === 1 && document.querySelector('#results').textContent.includes('2 次出诊')", "client records grouped");
            js("document.querySelector('#results .entry').click()");
            check("dialog.textContent.includes('First-check') && dialog.textContent.includes('Second-check')", "client history");
            tap("close", "");
            tap("go", "followups");
            check("screen.textContent.includes('待回访')", "follow-up due today");
            tap("follow", "");
            set("#follow-form textarea", "Recovered");
            js("document.querySelector('#follow-form').requestSubmit()");
            check("screen.textContent.includes('已完成') && screen.textContent.includes('Recovered')", "follow-up completion");
            tap("go", "home");
            check("screen.textContent.includes('87.50') && screen.textContent.includes('0 项')", "dashboard total and reminders");
            tap("go", "medicines");
            for (String period : new String[]{"今天", "本周", "本月"}) {
                tap("period", period);
                check("screen.textContent.includes('阿莫西林') && screen.textContent.includes('2.25 g')", "drug summary " + period);
            }
            tap("go", "home");
            tap("go", "stats");
            check("screen.textContent.includes('87.50') && screen.textContent.includes('牛') && screen.textContent.includes('阿莫西林')", "monthly statistics");

            js("state.address='https://example.test';"
                    + "globalThis.mockVisits=new Map();globalThis.mockUploads=0;"
                    + "request=async(op,arg)=>{"
                    + "if(op==='read')return {visits:[...mockVisits.values()]};"
                    + "if(op==='photo'){mockUploads++;return {url:'/api/photos/mock.jpg'}};"
                    + "if(arg.type==='visit')mockVisits.set(arg.data.id,arg.data);"
                    + "if(arg.type==='follow')Object.assign(mockVisits.get(arg.data.id),{followDone:true,followNote:arg.data.followNote});"
                    + "return {ok:true}};sync();");
            await("!syncing && state.pending.length === 0", "sync queue with controlled server responses");
            check("mockVisits.size===2 && mockUploads===1 && [...mockVisits.values()].some(v=>v.followNote==='Recovered') && [...mockVisits.values()].every(v=>!v.audio)", "sync payload and local-only recording");
            check("JSON.parse(Senyu.load()).visits.length === 2", "persisted visits");
            js("state.address='';state.lastSync='';commit();location.reload()");
            await("typeof state!=='undefined' && state.visits.length === 2 && document.querySelector('#screen').textContent.includes('87.50')", "reload preserves records and totals");

            result.putString("stream", "\nPASS: create, validation, photo import, audio, search, detail, clients, follow-up, summaries, sync queue, reload.\n");
            finish(Activity.RESULT_OK, result);
        } catch (Throwable error) {
            result.putString("stream", "\nFAIL: " + android.util.Log.getStackTraceString(error));
            finish(Activity.RESULT_CANCELED, result);
        }
    }

    private void fill(String owner, String phone, String address, String diagnosis, String fee) throws Exception {
        set("[name=owner]", owner);
        set("[name=phone]", phone);
        set("[name=address]", address);
        set("[name=symptoms]", "Synthetic symptoms");
        set("[name=diagnosis]", diagnosis);
        set("[name=fee]", fee);
    }

    private void set(String selector, String value) throws Exception {
        js("(()=>{const input=document.querySelector(" + org.json.JSONObject.quote(selector) + ");input.value="
                + org.json.JSONObject.quote(value) + ";input.dispatchEvent(new Event('input',{bubbles:true}))})()");
    }

    private void tap(String action, String id) throws Exception {
        String selector = "[data-action=" + action + "]" + (id.isEmpty() ? "" : "[data-id=" + id + "]");
        js("document.querySelector(" + org.json.JSONObject.quote(selector) + ").click()");
    }

    private String js(String code) throws Exception {
        ArrayBlockingQueue<String> value = new ArrayBlockingQueue<>(1);
        runOnMainSync(() -> web.evaluateJavascript(code, output -> value.offer(output == null ? "null" : output)));
        String output = value.poll(8, TimeUnit.SECONDS);
        if (output == null) throw new AssertionError("JavaScript request timed out");
        return output;
    }

    private void check(String expression, String step) throws Exception {
        if (!"true".equals(js("Boolean(" + expression + ")"))) throw new AssertionError(step);
    }

    private void await(String expression, String step) throws Exception {
        for (int i = 0; i < 40; i++) {
            if ("true".equals(js("Boolean(" + expression + ")"))) return;
            Thread.sleep(150);
        }
        throw new AssertionError(step);
    }
}
