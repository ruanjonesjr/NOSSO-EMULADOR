package com.ruanjonesjr.nossoemulador;

import android.app.Activity;
import android.os.Bundle;
import android.widget.ScrollView;
import android.widget.TextView;

public final class MainActivity extends Activity {
    static {
        System.loadLibrary("vulkan_probe");
    }

    private static native String nativeProbe();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        TextView output = new TextView(this);
        output.setTextSize(15);
        output.setPadding(24, 24, 24, 24);
        output.setText("NOSSO-EMULADOR\\nInicializando Vulkan Android...");

        ScrollView scroll = new ScrollView(this);
        scroll.addView(output);
        setContentView(scroll);

        new Thread(() -> {
            String result;
            try {
                result = nativeProbe();
            } catch (Throwable error) {
                result = "Falha ao consultar Vulkan:\\n" + error;
            }
            final String text = result;
            runOnUiThread(() -> output.setText(text));
        }).start();
    }
}
