package com.ruanjonesjr.nossoemulador;

import android.app.Activity;
import android.os.Bundle;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.widget.LinearLayout;
import android.widget.TextView;

public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    static {
        System.loadLibrary("vulkan_probe");
    }

    private TextView status;
    private boolean nativeReady;

    private static native String nativeStart(Surface surface);
    private static native String nativeRender();
    private static native void nativeStop();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        status = new TextView(this);
        status.setTextSize(14);
        status.setPadding(20, 20, 20, 20);
        status.setText("NOSSO-EMULADOR\\nAguardando Surface Android...");
        root.addView(status, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        SurfaceView surfaceView = new SurfaceView(this);
        root.addView(surfaceView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1.0f));
        surfaceView.getHolder().addCallback(this);

        setContentView(root);
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        new Thread(() -> {
            String result;
            try {
                result = nativeStart(holder.getSurface());
                nativeReady = result.startsWith("VULKAN_SURFACE_OK");
                if (nativeReady) {
                    result = result + "\\n\\n" + nativeRender();
                }
            } catch (Throwable error) {
                result = "Falha ao iniciar Vulkan Surface: " + error;
                nativeReady = false;
            }
            final String message = result;
            runOnUiThread(() -> status.setText(message));
        }, "VulkanInit").start();
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        if (nativeReady) {
            new Thread(() -> {
                String result = nativeRender();
                runOnUiThread(() -> status.setText(result));
            }, "VulkanFrame").start();
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        nativeReady = false;
        new Thread(MainActivity::nativeStop, "VulkanStop").start();
    }

    @Override
    protected void onDestroy() {
        nativeReady = false;
        nativeStop();
        super.onDestroy();
    }
}
