package com.ruanjonesjr.nossoemulador;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    private static final int REQUEST_OPEN_NSO = 1001;
    private static final int MAX_NSO_BYTES = 512 * 1024 * 1024;

    static {
        System.loadLibrary("vulkan_probe");
    }

    private TextView status;
    private volatile boolean nativeReady;
    private final ExecutorService nativeExecutor = Executors.newSingleThreadExecutor(r ->
            new Thread(r, "NativeEmulator"));

    private static native String nativeStart(Surface surface);
    private static native String nativeRender();
    private static native String nativeLoadNso(byte[] data);
    private static native void nativeStop();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        status = new TextView(this);
        status.setTextSize(14);
        status.setPadding(20, 20, 20, 20);
        status.setText("NOSSO-EMULADOR\nVulkan Android e núcleo próprio");
        root.addView(status, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        Button openNso = new Button(this);
        openNso.setText("Abrir executável NSO");
        openNso.setOnClickListener(view -> openNsoPicker());
        root.addView(openNso, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        SurfaceView surfaceView = new SurfaceView(this);
        root.addView(surfaceView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1.0f));
        surfaceView.getHolder().addCallback(this);

        setContentView(root);
    }

    private void openNsoPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQUEST_OPEN_NSO);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_OPEN_NSO || resultCode != RESULT_OK ||
                data == null || data.getData() == null) return;

        Uri uri = data.getData();
        status.setText("Lendo executável selecionado...");
        nativeExecutor.execute(() -> {
            String message;
            try (InputStream input = getContentResolver().openInputStream(uri);
                 ByteArrayOutputStream output = new ByteArrayOutputStream()) {
                if (input == null) throw new IllegalStateException("Não foi possível abrir o arquivo.");
                byte[] buffer = new byte[64 * 1024];
                int count;
                while ((count = input.read(buffer)) != -1) {
                    if (output.size() > MAX_NSO_BYTES - count)
                        throw new IllegalArgumentException("Arquivo acima do limite de 512 MiB.");
                    output.write(buffer, 0, count);
                }
                message = nativeLoadNso(output.toByteArray());
            } catch (Exception error) {
                message = "Falha ao abrir NSO: " + error.getMessage();
            }
            final String result = message;
            runOnUiThread(() -> status.setText(result));
        });
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        nativeExecutor.execute(() -> {
            String result;
            try {
                result = nativeStart(holder.getSurface());
                nativeReady = result.startsWith("VULKAN_ANDROID_INICIALIZADO");
                if (nativeReady) result = result + "\n\n" + nativeRender();
            } catch (Throwable error) {
                result = "Falha ao iniciar Vulkan Surface: " + error;
                nativeReady = false;
            }
            final String message = result;
            runOnUiThread(() -> status.setText(message));
        });
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        if (nativeReady) {
            // Android may replace the Surface size after rotation, split-screen,
            // or window relayout. Recreate the Vulkan swapchain against the
            // current ANativeWindow dimensions instead of rendering to stale
            // swapchain images.
            nativeReady = false;
            nativeExecutor.execute(() -> {
                String result = nativeStart(holder.getSurface());
                final boolean ready = result.startsWith("VULKAN_ANDROID_INICIALIZADO");
                runOnUiThread(() -> {
                    nativeReady = ready;
                    status.setText(result);
                });
            });
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        nativeReady = false;
        nativeExecutor.execute(MainActivity::nativeStop);
    }

    @Override
    protected void onDestroy() {
        nativeReady = false;
        nativeExecutor.execute(MainActivity::nativeStop);
        nativeExecutor.shutdown();
        super.onDestroy();
    }
}
