package com.ruanjonesjr.nossoemulador;

import android.app.Activity;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.ArrayAdapter;
import android.widget.Switch;
import android.widget.TextView;

/**
 * Persisted per-device emulator preferences.
 *
 * Values are deliberately kept separate from runtime capability detection:
 * a saved Vulkan preference does not claim that a driver or renderer feature
 * is supported. Native runtime wiring consumes these settings incrementally.
 */
public final class SettingsActivity extends Activity {
    private static final int BG = Color.rgb(11, 15, 25);
    private static final int PANEL = Color.rgb(22, 29, 44);
    private static final int MUTED = Color.rgb(151, 164, 184);
    private static final int ACCENT = Color.rgb(91, 141, 255);
    private SharedPreferences preferences;
    private TextView savedState;

    static { System.loadLibrary("vulkan_probe"); }
    private static native String nativeApplyRuntimeSettings(int memoryMiB, int cpuBudget);

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        preferences = getSharedPreferences("emulator_settings", MODE_PRIVATE);
        syncRuntimeSettings();
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(18), dp(20), dp(18), dp(20));
        root.setBackgroundColor(BG);

        TextView title = label("CONFIGURAÇÕES", 25, Color.WHITE, true);
        root.addView(title);
        TextView subtitle = label("Preferências salvas neste dispositivo", 13, MUTED, false);
        LinearLayout.LayoutParams sub = params();
        sub.bottomMargin = dp(16);
        root.addView(subtitle, sub);

        LinearLayout graphics = panel();
        graphics.addView(label("GRÁFICOS", 12, ACCENT, true));
        graphics.addView(label("Perfil gráfico", 14, Color.WHITE, true), top());
        Spinner quality = spinner(new String[]{"Compatibilidade", "Equilibrado", "Desempenho"});
        quality.setSelection(preferences.getInt("graphics_profile", 0));
        graphics.addView(quality, top());
        quality.setOnItemSelectedListener(new SimpleSelection(position ->
                preferences.edit().putInt("graphics_profile", position).apply()));

        graphics.addView(label("Escala de resolução", 14, Color.WHITE, true), top());
        SeekBar resolution = seek(graphics, "resolution_scale", 50, 100, 75, "%");
        graphics.addView(label("Limite de quadros desejado", 14, Color.WHITE, true), top());
        SeekBar frameLimit = seek(graphics, "frame_limit", 30, 60, 60, " FPS");
        root.addView(graphics, bottom());

        LinearLayout cpu = panel();
        cpu.addView(label("CPU E MEMÓRIA", 12, ACCENT, true));
        cpu.addView(label("Orçamento de trabalho da CPU", 14, Color.WHITE, true), top());
        SeekBar cpuBudget = seek(cpu, "cpu_budget", 1, 8, 4, " unidades");
        cpu.addView(label("Limite de memória convidada (MiB)", 14, Color.WHITE, true), top());
        SeekBar memory = seek(cpu, "memory_limit", 512, 4096, 2048, " MiB");
        root.addView(cpu, bottom());

        LinearLayout features = panel();
        features.addView(label("RECURSOS", 12, ACCENT, true));
        addSwitch(features, "Preferir Vulkan quando disponível", "prefer_vulkan", true);
        addSwitch(features, "Cache de shaders", "shader_cache", true);
        addSwitch(features, "Processamento assíncrono da GPU", "async_gpu", false);
        addSwitch(features, "Áudio do sistema convidado", "guest_audio", true);
        addSwitch(features, "Controles na tela", "touch_controls", true);
        addSwitch(features, "VSync", "vsync", true);
        root.addView(features, bottom());

        LinearLayout diagnostics = panel();
        diagnostics.addView(label("DIAGNÓSTICO", 12, ACCENT, true));
        savedState = label("Preferências gravadas automaticamente.", 13, MUTED, false);
        diagnostics.addView(savedState, top());
        Button reset = button("Restaurar padrões");
        reset.setOnClickListener(v -> {
            preferences.edit().clear().apply();
            recreate();
        });
        diagnostics.addView(reset, top());
        root.addView(diagnostics, bottom());

        Button back = button("Voltar");
        back.setOnClickListener(v -> finish());
        root.addView(back, top());

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(root);
        setContentView(scroll);
    }

    private void syncRuntimeSettings() {
        int memoryMiB = preferences.getInt("memory_limit", 2048);
        int cpuBudget = preferences.getInt("cpu_budget", 4);
        String result;
        try {
            result = nativeApplyRuntimeSettings(memoryMiB, cpuBudget);
        } catch (Throwable error) {
            result = "Configuração salva; integração nativa indisponível: " + error.getMessage();
        }
        if (savedState != null) savedState.setText(result);
    }

    private void addSwitch(LinearLayout parent, String title, String key, boolean fallback) {
        Switch control = new Switch(this);
        control.setText(title);
        control.setTextColor(Color.WHITE);
        control.setTextSize(14);
        control.setPadding(0, dp(7), 0, dp(7));
        control.setChecked(preferences.getBoolean(key, fallback));
        control.setOnCheckedChangeListener((button, checked) -> {
            preferences.edit().putBoolean(key, checked).apply();
            savedState.setText("Salvo: " + title);
        });
        parent.addView(control, params());
    }

    private SeekBar seek(LinearLayout parent, String key, int min, int max,
                         int fallback, String suffix) {
        int value = preferences.getInt(key, fallback);
        value = Math.max(min, Math.min(max, value));
        TextView valueLabel = label(value + suffix, 13, MUTED, false);
        parent.addView(valueLabel);
        SeekBar bar = new SeekBar(this);
        bar.setMax(max - min);
        bar.setProgress(value - min);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar seek, int progress, boolean user) {
                int current = min + progress;
                valueLabel.setText(current + suffix);
                if (user) {
                    preferences.edit().putInt(key, current).apply();
                    savedState.setText("Preferências gravadas automaticamente.");
                    if (key.equals("memory_limit") || key.equals("cpu_budget")) syncRuntimeSettings();
                }
            }
            @Override public void onStartTrackingTouch(SeekBar seek) { }
            @Override public void onStopTrackingTouch(SeekBar seek) { }
        });
        return bar;
    }

    private Spinner spinner(String[] values) {
        Spinner spinner = new Spinner(this);
        ArrayAdapter<String> adapter = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_item, values);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        spinner.setAdapter(adapter);
        return spinner;
    }

    private LinearLayout panel() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(16), dp(15), dp(16), dp(15));
        GradientDrawable background = new GradientDrawable();
        background.setColor(PANEL);
        background.setCornerRadius(dp(16));
        panel.setBackground(background);
        return panel;
    }

    private TextView label(String value, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        return view;
    }

    private Button button(String value) {
        Button button = new Button(this);
        button.setText(value);
        button.setAllCaps(false);
        button.setTextColor(Color.WHITE);
        button.setBackgroundColor(ACCENT);
        return button;
    }

    private LinearLayout.LayoutParams params() {
        return new LinearLayout.LayoutParams(-1, -2);
    }

    private LinearLayout.LayoutParams top() {
        LinearLayout.LayoutParams p = params();
        p.topMargin = dp(8);
        return p;
    }

    private LinearLayout.LayoutParams bottom() {
        LinearLayout.LayoutParams p = params();
        p.bottomMargin = dp(12);
        return p;
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private interface Selection { void selected(int position); }

    private static final class SimpleSelection
            implements android.widget.AdapterView.OnItemSelectedListener {
        private final Selection callback;
        SimpleSelection(Selection callback) { this.callback = callback; }
        @Override public void onItemSelected(android.widget.AdapterView<?> parent,
                android.view.View view, int position, long id) { callback.selected(position); }
        @Override public void onNothingSelected(android.widget.AdapterView<?> parent) { }
    }
}
