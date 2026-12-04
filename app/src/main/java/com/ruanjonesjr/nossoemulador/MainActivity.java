package com.ruanjonesjr.nossoemulador;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.system.Os;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicLong;

public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    private static final int REQUEST_OPEN_FILE = 1001;
    private static final int MAX_NSO_BYTES = 512 * 1024 * 1024;
    private static final int BG = Color.rgb(11, 15, 25);
    private static final int PANEL = Color.rgb(22, 29, 44);
    private static final int MUTED = Color.rgb(151, 164, 184);
    private static final int ACCENT = Color.rgb(91, 141, 255);

    static { System.loadLibrary("vulkan_probe"); }

    private TextView status;
    private TextView gpuStatus;
    private TextView cpuStatus;
    private Button pauseCpuButton;
    private Button resumeCpuButton;
    private TextView fileStatus;
    private TextView libraryEmpty;
    private TextView libraryHint;
    private TextView libraryCount;
    private LinearLayout libraryEntries;
    private ProgressBar progress;
    private volatile boolean nativeReady;
    private volatile Surface renderSurface;
    private volatile boolean nativeStartInProgress;
    // Invalida tarefas enfileiradas quando a Surface muda ou e destruida.
    private final AtomicLong surfaceGeneration = new AtomicLong(0);
    private int renderSurfaceWidth;
    private int renderSurfaceHeight;
    private final ExecutorService nativeExecutor = Executors.newSingleThreadExecutor(r ->
            new Thread(r, "NativeEmulator"));

    private static native String nativeStart(Surface surface);
    private static native String nativeRender();
    private static native String nativeGpuSelfTest();
    private static native String nativeCpuSelfTest();
    private static native boolean nativePauseGuestExecution();
    private static native boolean nativeResumeGuestExecution();
    private static native boolean nativeIsGuestExecutionRunning();
    private static native boolean nativeIsGuestExecutionPaused();
    private static native String nativeLoadNso(byte[] data);
    private static native String nativeInspectNspFd(int fd, long size);
    private static native String nativeInspectXciFd(int fd, long size);
    private static native void nativeStop();

    private String initializeVulkan(Surface target) {
        if (target == null || !target.isValid())
            return "Vulkan aguardando: Surface Android indisponivel.";
        String result = nativeStart(target);
        boolean retryable = result != null &&
                (result.contains("VULKAN_FRAME_ERRO") ||
                 result.contains("SWAPCHAIN_OUT_OF_DATE"));
        if (retryable && target.isValid()) {
            nativeStop();
            result = nativeStart(target);
        }
        if (result == null || !result.startsWith("VULKAN_ANDROID_INICIALIZADO"))
            nativeStop();
        return result;
    }

    private String renderFrameWithRecovery(Surface target) {
        String frame = nativeRender();
        if (frame != null && frame.startsWith("FRAME_OK:")) return frame;

        nativeReady = false;
        nativeStop();
        if (target == null || !target.isValid())
            return String.valueOf(frame) + "\nVulkan aguardando uma Surface valida para recuperacao.";

        String restart = initializeVulkan(target);
        if (restart == null || !restart.startsWith("VULKAN_ANDROID_INICIALIZADO"))
            return String.valueOf(frame) + "\nFalha ao recriar Vulkan: " + restart;

        String retryFrame = nativeRender();
        if (retryFrame == null || !retryFrame.startsWith("FRAME_OK:")) {
            nativeReady = false;
            nativeStop();
            return String.valueOf(frame) + "\nBackend recriado, mas o frame de recuperacao falhou: " + retryFrame;
        }
        nativeReady = true;
        return "VULKAN_RECUPERADO: backend e swapchain recriados.\n" + retryFrame;
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private GradientDrawable shape(int color, int radius) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(radius));
        return drawable;
    }

    private TextView text(String value, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        return view;
    }

    private LinearLayout column() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout panel() {
        LinearLayout layout = column();
        layout.setPadding(dp(18), dp(16), dp(18), dp(16));
        layout.setBackground(shape(PANEL, 18));
        return layout;
    }

    private Button actionButton(String label, boolean primary, Runnable action) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        button.setTextColor(Color.WHITE);
        button.setBackground(shape(primary ? ACCENT : Color.rgb(39, 49, 69), 14));
        button.setPadding(dp(12), dp(10), dp(12), dp(10));
        button.setOnClickListener(v -> action.run());
        return button;
    }

    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        getWindow().getDecorView().setSystemUiVisibility(0);

        LinearLayout page = column();
        page.setBackgroundColor(BG);
        page.setPadding(dp(18), dp(18), dp(18), dp(16));

        TextView brand = text("NOSSO", 13, ACCENT, true);
        brand.setLetterSpacing(0.18f);
        page.addView(brand);
        TextView heading = text("EMULADOR", 29, Color.WHITE, true);
        page.addView(heading);
        TextView subtitle = text("Projeto independente para Android", 14, MUTED, false);
        LinearLayout.LayoutParams subParams = new LinearLayout.LayoutParams(-1, -2);
        subParams.bottomMargin = dp(18);
        page.addView(subtitle, subParams);

        LinearLayout hero = panel();
        hero.setBackground(shape(Color.rgb(24, 38, 67), 22));
        TextView eyebrow = text("ANDROID  •  ARM64  •  VULKAN", 10, Color.rgb(151, 190, 255), true);
        eyebrow.setLetterSpacing(0.12f);
        hero.addView(eyebrow);
        TextView heroTitle = text("Sua biblioteca\nde jogos", 27, Color.WHITE, true);
        LinearLayout.LayoutParams heroTitleParams = new LinearLayout.LayoutParams(-1, -2);
        heroTitleParams.topMargin = dp(9);
        hero.addView(heroTitle, heroTitleParams);
        TextView heroInfo = text("Organize seus arquivos NSP, XCI e NSO em um só lugar.", 13, Color.rgb(190, 204, 226), false);
        LinearLayout.LayoutParams heroInfoParams = new LinearLayout.LayoutParams(-1, -2);
        heroInfoParams.topMargin = dp(7);
        hero.addView(heroInfo, heroInfoParams);
        LinearLayout.LayoutParams heroParams = new LinearLayout.LayoutParams(-1, -2);
        heroParams.bottomMargin = dp(14);
        page.addView(hero, heroParams);

        Button settingsButton = actionButton("⚙  Configurações de CPU e gráficos", false,
                () -> startActivity(new Intent(this, SettingsActivity.class)));
        LinearLayout.LayoutParams settingsParams = new LinearLayout.LayoutParams(-1, dp(48));
        settingsParams.bottomMargin = dp(14);
        page.addView(settingsButton, settingsParams);

        LinearLayout library = panel();
        LinearLayout libraryHeading = new LinearLayout(this);
        libraryHeading.setGravity(Gravity.CENTER_VERTICAL);
        libraryHeading.setOrientation(LinearLayout.HORIZONTAL);
        TextView libraryTitle = text("BIBLIOTECA", 12, MUTED, true);
        libraryTitle.setLetterSpacing(0.1f);
        libraryHeading.addView(libraryTitle, new LinearLayout.LayoutParams(0, -2, 1));
        libraryCount = text("0 ARQUIVOS", 10, ACCENT, true);
        libraryHeading.addView(libraryCount);
        library.addView(libraryHeading);
        libraryEmpty = text("Ainda está vazia", 19, Color.WHITE, true);
        LinearLayout.LayoutParams emptyParams = new LinearLayout.LayoutParams(-1, -2);
        emptyParams.topMargin = dp(10);
        library.addView(libraryEmpty, emptyParams);
        libraryHint = text("Adicione um arquivo para conferir sua estrutura e seus metadados. A execução de jogos ainda não está disponível.", 13, MUTED, false);
        LinearLayout.LayoutParams hintParams = new LinearLayout.LayoutParams(-1, -2);
        hintParams.topMargin = dp(6);
        library.addView(libraryHint, hintParams);
        libraryEntries = column();
        LinearLayout.LayoutParams entriesParams = new LinearLayout.LayoutParams(-1, -2);
        entriesParams.topMargin = dp(10);
        library.addView(libraryEntries, entriesParams);
        LinearLayout.LayoutParams cardParams = new LinearLayout.LayoutParams(-1, -2);
        cardParams.bottomMargin = dp(14);
        page.addView(library, cardParams);

        LinearLayout quickActions = new LinearLayout(this);
        quickActions.setOrientation(LinearLayout.HORIZONTAL);
        Button open = actionButton("＋  Adicionar arquivo", true, this::openFilePicker);
        quickActions.addView(open, new LinearLayout.LayoutParams(0, dp(54), 1));
        Button info = actionButton("Testar CPU + HLE", false, () -> {
            status.setText("Executando CPU, memória e serviços HLE…");
            nativeExecutor.execute(() -> {
                String result;
                try {
                    result = nativeCpuSelfTest();
                } catch (Throwable error) {
                    result = "Falha no diagnóstico CPU/HLE: " + error.getMessage();
                }
                final String diagnostic = result;
                runOnUiThread(() -> {
                    cpuStatus.setText(diagnostic);
                    status.setText("Diagnóstico CPU concluído");
                });
            });
        });
        LinearLayout.LayoutParams infoParams = new LinearLayout.LayoutParams(0, dp(54), 1);
        infoParams.leftMargin = dp(8);
        quickActions.addView(info, infoParams);
        page.addView(quickActions);

        LinearLayout gpuActions = new LinearLayout(this);
        gpuActions.setOrientation(LinearLayout.HORIZONTAL);
        Button gpuTest = actionButton("Iniciar / testar GPU Vulkan", false, () -> {
            if (nativeStartInProgress) {
                status.setText("Inicialização Vulkan já está em andamento…");
                return;
            }
            status.setText("Preparando diagnóstico Vulkan…");
            nativeExecutor.execute(() -> {
                String result;
                try {
                    Surface target = renderSurface;
                    if (target == null || !target.isValid()) {
                        result = "Vulkan aguardando: a superfície Android ainda não está disponível.";
                    } else if (nativeReady) {
                        String frameResult = renderFrameWithRecovery(target);
                        result = frameResult;
                        if (nativeReady) result += "\n" + nativeGpuSelfTest();
                    } else {
                        nativeStartInProgress = true;
                        result = initializeVulkan(target);
                        nativeReady = result != null &&
                                result.startsWith("VULKAN_ANDROID_INICIALIZADO");
                        if (nativeReady) {
                            String frameResult = renderFrameWithRecovery(target);
                            if (nativeReady) result = result + "\n" + frameResult +
                                    "\n" + nativeGpuSelfTest();
                            else result = result + "\n" + frameResult;
                        }
                    }
                } catch (Throwable error) {
                    nativeReady = false;
                    result = "Falha Java/JNI ao iniciar Vulkan: " + error;
                } finally {
                    nativeStartInProgress = false;
                }
                final String diagnostic = result;
                runOnUiThread(() -> {
                    gpuStatus.setText(diagnostic);
                    status.setText(nativeReady
                            ? "Vulkan inicializado; diagnóstico concluído"
                            : "Vulkan não inicializado; menu mantido aberto");
                });
            });
        });
        gpuActions.addView(gpuTest, new LinearLayout.LayoutParams(-1, dp(50)));
        LinearLayout.LayoutParams gpuActionsParams = new LinearLayout.LayoutParams(-1, -2);
        gpuActionsParams.topMargin = dp(8);
        page.addView(gpuActions, gpuActionsParams);

        LinearLayout selected = panel();
        LinearLayout.LayoutParams selectedParams = new LinearLayout.LayoutParams(-1, -2);
        selectedParams.topMargin = dp(14);
        selectedParams.bottomMargin = dp(14);
        page.addView(selected, selectedParams);
        selected.addView(text("ARQUIVO SELECIONADO", 11, MUTED, true));
        fileStatus = text("Aguardando arquivo", 14, Color.WHITE, true);
        LinearLayout.LayoutParams fileParams = new LinearLayout.LayoutParams(-1, -2);
        fileParams.topMargin = dp(8);
        selected.addView(fileStatus, fileParams);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setVisibility(View.GONE);
        LinearLayout.LayoutParams progressParams = new LinearLayout.LayoutParams(-1, dp(5));
        progressParams.topMargin = dp(12);
        selected.addView(progress, progressParams);

        LinearLayout display = panel();
        display.addView(text("TELA DE EXECUÇÃO", 11, MUTED, true));
        SurfaceView surface = new SurfaceView(this);
        LinearLayout.LayoutParams surfaceParams = new LinearLayout.LayoutParams(-1, dp(190));
        surfaceParams.topMargin = dp(12);
        display.addView(surface, surfaceParams);
        surface.getHolder().addCallback(this);
        LinearLayout.LayoutParams displayParams = new LinearLayout.LayoutParams(-1, -2);
        page.addView(display, displayParams);

        LinearLayout cpuControls = panel();
        LinearLayout.LayoutParams cpuControlsParams = new LinearLayout.LayoutParams(-1, -2);
        cpuControlsParams.topMargin = dp(12);
        page.addView(cpuControls, cpuControlsParams);
        cpuControls.addView(text("CONTROLE DA CPU CONVIDADA", 11, MUTED, true));
        LinearLayout cpuControlRow = new LinearLayout(this);
        cpuControlRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams cpuControlRowParams = new LinearLayout.LayoutParams(-1, -2);
        cpuControlRowParams.topMargin = dp(9);
        cpuControls.addView(cpuControlRow, cpuControlRowParams);
        pauseCpuButton = actionButton("Pausar", false, () -> {
            if (nativePauseGuestExecution()) {
                pauseCpuButton.setEnabled(false);
                resumeCpuButton.setEnabled(true);
                status.setText("CPU convidada pausada");
            } else {
                status.setText("Não há execução convidada ativa para pausar");
            }
        });
        resumeCpuButton = actionButton("Retomar", true, () -> {
            if (nativeResumeGuestExecution()) {
                pauseCpuButton.setEnabled(true);
                resumeCpuButton.setEnabled(false);
                status.setText("CPU convidada retomada");
            } else {
                status.setText("Não há execução convidada pausada para retomar");
            }
        });
        pauseCpuButton.setEnabled(false);
        resumeCpuButton.setEnabled(false);
        cpuControlRow.addView(pauseCpuButton, new LinearLayout.LayoutParams(0, dp(48), 1));
        LinearLayout.LayoutParams resumeParams = new LinearLayout.LayoutParams(0, dp(48), 1);
        resumeParams.leftMargin = dp(8);
        cpuControlRow.addView(resumeCpuButton, resumeParams);

        LinearLayout bottom = panel();
        LinearLayout.LayoutParams bottomParams = new LinearLayout.LayoutParams(-1, -2);
        bottomParams.topMargin = dp(14);
        page.addView(bottom, bottomParams);
        bottom.addView(text("SISTEMA", 11, MUTED, true));
        cpuStatus = text("CPU/HLE: aguardando diagnóstico", 13, Color.WHITE, false);
        LinearLayout.LayoutParams cpuParams = new LinearLayout.LayoutParams(-1, -2);
        cpuParams.topMargin = dp(7);
        bottom.addView(cpuStatus, cpuParams);
        gpuStatus = text("Vulkan: aguardando inicialização pelo botão de teste", 13, Color.WHITE, false);
        LinearLayout.LayoutParams gpuParams = new LinearLayout.LayoutParams(-1, -2);
        gpuParams.topMargin = dp(7);
        bottom.addView(gpuStatus, gpuParams);
        status = text("Núcleo: aguardando", 13, MUTED, false);
        LinearLayout.LayoutParams statusParams = new LinearLayout.LayoutParams(-1, -2);
        statusParams.topMargin = dp(5);
        bottom.addView(status, statusParams);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(page);
        setContentView(scroll);
        refreshLibrary();
    }

    private String displayName(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri,
                new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (index >= 0) return cursor.getString(index);
            }
        } catch (Exception ignored) { }
        String path = uri.getLastPathSegment();
        return path == null ? "arquivo" : path;
    }

    private void openFilePicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_OPEN_FILE);
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_OPEN_FILE || resultCode != RESULT_OK ||
                data == null || data.getData() == null) return;

        Uri uri = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) { }
        rememberLibraryUri(uri);
        refreshLibrary();
        inspectUri(uri);
    }

    private void rememberLibraryUri(Uri uri) {
        String value = uri.toString();
        String stored = getPreferences(MODE_PRIVATE).getString("library_uris", "");
        StringBuilder updated = new StringBuilder(value);
        if (!stored.isEmpty()) {
            for (String previous : stored.split("\\n")) {
                if (previous.isEmpty() || previous.equals(value) || updated.toString().split("\\n").length >= 8)
                    continue;
                updated.append('\n').append(previous);
            }
        }
        getPreferences(MODE_PRIVATE).edit()
                .putString("library_uris", updated.toString())
                .putString("library_uri", value)
                .putString("library_name", displayName(uri))
                .apply();
    }

    private void refreshLibrary() {
        String stored = getPreferences(MODE_PRIVATE).getString("library_uris", "");
        if (stored.isEmpty()) {
            stored = getPreferences(MODE_PRIVATE).getString("library_uri", "");
        }
        String[] entries = stored.isEmpty() ? new String[0] : stored.split("\\n");
        libraryEntries.removeAllViews();
        libraryCount.setText(entries.length + (entries.length == 1 ? " ARQUIVO" : " ARQUIVOS"));
        libraryEmpty.setText(entries.length == 0 ? "Ainda está vazia" : "Arquivos recentes");
        libraryHint.setText(entries.length == 0
                ? "Adicione NSP, XCI ou NSO para conferir sua estrutura e seus metadados."
                : "Toque em um item para reabrir e inspecionar o arquivo. A execução de jogos ainda não está disponível.");
        for (String value : entries) {
            if (value.isEmpty()) continue;
            Uri uri = Uri.parse(value);
            String name = displayName(uri);
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            LinearLayout.LayoutParams rowParams = new LinearLayout.LayoutParams(-1, dp(48));
            rowParams.topMargin = dp(5);
            Button entry = actionButton(name, false, () -> inspectUri(uri));
            row.addView(entry, new LinearLayout.LayoutParams(0, -1, 1));
            Button remove = actionButton("Remover", false, () -> removeLibraryUri(uri));
            LinearLayout.LayoutParams removeParams = new LinearLayout.LayoutParams(dp(94), -1);
            removeParams.leftMargin = dp(7);
            row.addView(remove, removeParams);
            libraryEntries.addView(row, rowParams);
        }
    }

    private void removeLibraryUri(Uri uri) {
        String target = uri.toString();
        String stored = getPreferences(MODE_PRIVATE).getString("library_uris", "");
        StringBuilder updated = new StringBuilder();
        if (!stored.isEmpty()) {
            for (String value : stored.split("\\n")) {
                if (value.isEmpty() || value.equals(target)) continue;
                if (updated.length() > 0) updated.append('\n');
                updated.append(value);
            }
        }
        getPreferences(MODE_PRIVATE).edit()
                .putString("library_uris", updated.toString())
                .remove("library_uri")
                .remove("library_name")
                .apply();
        try {
            getContentResolver().releasePersistableUriPermission(
                    uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) { }
        refreshLibrary();
        status.setText("Arquivo removido da biblioteca.");
    }

    private void inspectUri(Uri uri) {
        String name = displayName(uri);
        String lower = name.toLowerCase(Locale.ROOT);
        fileStatus.setText(name);
        final boolean isNsp = lower.endsWith(".nsp");
        final boolean isXci = lower.endsWith(".xci");
        if (!isNsp && !isXci && !lower.endsWith(".nso")) {
            status.setText("Formato não suportado. Selecione NSP, XCI ou NSO.");
            progress.setVisibility(View.GONE);
            return;
        }

        status.setText(isNsp
                ? "Inspecionando pacote NSP/PFS0…"
                : isXci ? "Inspecionando cabeçalho XCI e partições HFS0…"
                : "Lendo NSO… isso valida/carrega o executável; ainda não inicia um jogo.");
        progress.setIndeterminate(true);
        progress.setVisibility(View.VISIBLE);
        nativeExecutor.execute(() -> {
            String message;
            try {
                if (isNsp || isXci) {
                    try (ParcelFileDescriptor descriptor = getContentResolver().openFileDescriptor(uri, "r")) {
                        if (descriptor == null) throw new IllegalStateException("Não foi possível abrir o arquivo.");
                        long fileSize = Os.fstat(descriptor.getFileDescriptor()).st_size;
                        if (fileSize < 16) throw new IllegalArgumentException("Arquivo vazio ou pequeno demais.");
                        message = isNsp
                                ? nativeInspectNspFd(descriptor.getFd(), fileSize)
                                : nativeInspectXciFd(descriptor.getFd(), fileSize);
                    }
                } else {
                    try (InputStream input = getContentResolver().openInputStream(uri);
                         ByteArrayOutputStream output = new ByteArrayOutputStream()) {
                        if (input == null) throw new IllegalStateException("Não foi possível abrir o NSO.");
                        byte[] buffer = new byte[64 * 1024];
                        int count;
                        long total = 0;
                        while ((count = input.read(buffer)) != -1) {
                            total += count;
                            if (total > MAX_NSO_BYTES)
                                throw new IllegalArgumentException("NSO acima do limite de 512 MiB.");
                            output.write(buffer, 0, count);
                            final long bytes = total;
                            runOnUiThread(() -> status.setText(String.format(Locale.ROOT,
                                    "Lendo NSO… %.1f MiB", bytes / 1048576.0)));
                        }
                        message = nativeLoadNso(output.toByteArray());
                    }
                }
            } catch (Exception error) {
                message = "Falha ao abrir arquivo: " + error.getMessage();
            }
            final String result = message;
            runOnUiThread(() -> {
                progress.setVisibility(View.GONE);
                status.setText(result);
                boolean running = result.startsWith("NSO_CARREGADO") &&
                        nativeIsGuestExecutionRunning();
                pauseCpuButton.setEnabled(running && !nativeIsGuestExecutionPaused());
                resumeCpuButton.setEnabled(running && nativeIsGuestExecutionPaused());
            });
        });
    }

    @Override public void surfaceCreated(SurfaceHolder holder) {
        surfaceGeneration.incrementAndGet();
        renderSurface = holder.getSurface();
        renderSurfaceWidth = 0;
        renderSurfaceHeight = 0;
        nativeReady = false;
        runOnUiThread(() -> {
            gpuStatus.setText("Superfície Android pronta. Vulkan será iniciado somente quando solicitado.");
            status.setText("Núcleo: menu aberto; Vulkan aguardando comando");
        });
    }

    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        renderSurface = holder.getSurface();
        boolean resized = renderSurfaceWidth != 0 &&
                (renderSurfaceWidth != width || renderSurfaceHeight != height);
        renderSurfaceWidth = width;
        renderSurfaceHeight = height;
        if (!resized || !nativeReady || nativeStartInProgress) return;

        // Android invalida a compatibilidade da swapchain quando a Surface muda
        // de tamanho. Recriar todo o backend garante que nenhuma imagem,
        // framebuffer ou extent antigo continue associado à nova Surface.
        final Surface target = renderSurface;
        final long generation = surfaceGeneration.get();
        nativeReady = false;
        nativeStartInProgress = true;
        nativeExecutor.execute(() -> {
            String result;
            try {
                nativeStop();
                if (generation != surfaceGeneration.get() || target == null || !target.isValid()) {
                    result = "Surface mudou antes da recriacao; tarefa Vulkan cancelada.";
                } else {
                    result = initializeVulkan(target);
                }
                nativeReady = result != null &&
                        result.startsWith("VULKAN_ANDROID_INICIALIZADO");
                if (!nativeReady) nativeStop();
            } catch (Throwable error) {
                nativeReady = false;
                nativeStop();
                result = "Falha ao recriar Vulkan apos redimensionamento: " + error;
            } finally {
                nativeStartInProgress = false;
            }
            final String diagnostic = result;
            runOnUiThread(() -> {
                gpuStatus.setText(diagnostic);
                status.setText(nativeReady
                        ? "Vulkan recriado para a nova Surface"
                        : "Vulkan aguardando nova inicializacao");
            });
        });
    }

    @Override public void surfaceDestroyed(SurfaceHolder holder) {
        surfaceGeneration.incrementAndGet();
        renderSurface = null;
        nativeReady = false;
        nativeExecutor.execute(MainActivity::nativeStop);
    }

    @Override protected void onDestroy() {
        surfaceGeneration.incrementAndGet();
        renderSurface = null;
        nativeReady = false;
        nativeExecutor.execute(MainActivity::nativeStop);
        nativeExecutor.shutdown();
        super.onDestroy();
    }
}
