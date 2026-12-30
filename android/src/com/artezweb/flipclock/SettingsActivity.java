package com.artezweb.flipclock;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** Настройки с живым превью. Каждое изменение сохраняется сразу. */
public final class SettingsActivity extends Activity {
    private static final int PICK_FONT = 1;
    private static final long MAX_FONT_BYTES = 30L * 1024 * 1024;

    private Config cfg;
    private ClockView preview;
    private Spinner fonts, idle;
    private Button dream;
    private int[] idleMinutes;

    /** Ползунок: чтение и запись одного поля настроек. */
    private interface Level {
        int get();
        void set(int v);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        cfg = Config.load(this);

        LinearLayout root = column();
        root.setFitsSystemWindows(true);
        boolean wide = getResources().getConfiguration().screenWidthDp >= 600;
        root.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);

        preview = new ClockView(this, true);
        root.addView(preview, wide
                ? new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1)
                : new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(180)));
        if (wide) { // рядом со списком превью остаётся горизонтальным, как экран
            root.setGravity(android.view.Gravity.CENTER_VERTICAL);
            preview.getLayoutParams().height = dp(getResources().getConfiguration().screenWidthDp * 9 / 32);
        }

        LinearLayout list = column();
        list.setPadding(dp(20), dp(8), dp(20), dp(24));
        ScrollView scroll = new ScrollView(this);
        scroll.addView(list);
        root.addView(scroll, wide
                ? new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1)
                : new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(root);

        addStart(list);
        addFormat(list);
        addSeconds(list);
        addSlider(list, R.string.background, 0, new Level() {
            @Override public int get() { return cfg.bgLevel; }
            @Override public void set(int v) { cfg.bgLevel = v; }
        });
        addSlider(list, R.string.tiles, 0, new Level() {
            @Override public int get() { return cfg.cardLevel; }
            @Override public void set(int v) { cfg.cardLevel = v; }
        });
        addSlider(list, R.string.digits, 20, new Level() {
            @Override public int get() { return cfg.digitLevel; }
            @Override public void set(int v) { cfg.digitLevel = v; }
        });
        addSlider(list, R.string.padding, 0, new Level() {
            @Override public int get() { return cfg.padPct; }
            @Override public void set(int v) { cfg.padPct = v; }
        });
        addSlider(list, R.string.size, 30, new Level() {
            @Override public int get() { return cfg.sizePct; }
            @Override public void set(int v) { cfg.sizePct = v; }
        });
        addFonts(list);
        addChecks(list);
        list.addView(note(getString(R.string.dream_hint)));
        list.addView(note(getString(R.string.about, version())));
        outlineFocused(list);
    }

    @Override protected void onResume() {
        super.onResume();
        showStart(); // разрешение или заставку могли поменять в системных настройках
    }

    private void changed() {
        cfg.save(this);
        preview.setConfig(cfg);
    }

    private void addFormat(LinearLayout list) {
        list.addView(label(R.string.format));
        RadioGroup group = new RadioGroup(this);
        final RadioButton h24 = new RadioButton(this), h12 = new RadioButton(this);
        h24.setId(View.generateViewId());
        h12.setId(View.generateViewId());
        h24.setText(R.string.format_24);
        h12.setText(R.string.format_12);
        group.addView(h24);
        group.addView(h12);
        group.check(cfg.use24h ? h24.getId() : h12.getId());
        group.setOnCheckedChangeListener(new RadioGroup.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(RadioGroup g, int id) {
                cfg.use24h = id == h24.getId();
                changed();
            }
        });
        list.addView(group);
    }

    private void addSeconds(LinearLayout list) {
        list.addView(label(R.string.seconds));
        Spinner s = new Spinner(this);
        s.setAdapter(adapter(getResources().getStringArray(R.array.seconds_styles)));
        s.setSelection(cfg.secStyle);
        s.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (cfg.secStyle == pos) return;
                cfg.secStyle = pos;
                changed();
            }
            @Override public void onNothingSelected(AdapterView<?> p) { }
        });
        list.addView(s);
    }

    private void addSlider(LinearLayout list, final int title, final int min, final Level level) {
        final TextView caption = label(title);
        final SeekBar bar = new SeekBar(this);
        bar.setMax(100 - min);
        bar.setProgress(level.get() - min);
        bar.setContentDescription(getString(title));
        caption.setText(getString(title) + ": " + level.get() + "%");
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int progress, boolean fromUser) {
                if (!fromUser) return;
                level.set(progress + min);
                caption.setText(getString(title) + ": " + level.get() + "%");
                changed();
            }
            @Override public void onStartTrackingTouch(SeekBar b) { }
            @Override public void onStopTrackingTouch(SeekBar b) { }
        });
        list.addView(caption);
        list.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(40)));
    }

    private void addFonts(LinearLayout list) {
        list.addView(label(R.string.font));
        fonts = new Spinner(this);
        fillFonts();
        fonts.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (cfg.font == pos) return;
                if (pos == Config.FONT_CUSTOM && cfg.customFile.isEmpty()) {
                    fonts.setSelection(cfg.font);
                    pickFont();
                    return;
                }
                cfg.font = pos;
                changed();
            }
            @Override public void onNothingSelected(AdapterView<?> p) { }
        });
        list.addView(fonts);
        list.addView(button(R.string.font_pick, new View.OnClickListener() {
            @Override public void onClick(View v) { pickFont(); }
        }));
    }

    private void fillFonts() {
        fonts.setAdapter(adapter(new String[] {
                "Roboto Condensed Bold", "Barlow Condensed Bold", getString(R.string.font_system),
                cfg.customFile.isEmpty() ? getString(R.string.font_custom_none)
                        : getString(R.string.font_custom, cfg.customName) }));
        fonts.setSelection(cfg.font);
    }

    private void addChecks(LinearLayout list) {
        CheckBox stack = new CheckBox(this);
        stack.setText(R.string.stack);
        stack.setChecked(cfg.stack);
        stack.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean on) {
                cfg.stack = on;
                changed();
            }
        });
        CheckBox shift = new CheckBox(this);
        shift.setText(R.string.shift);
        shift.setChecked(cfg.shift);
        shift.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean on) {
                cfg.shift = on;
                changed();
            }
        });
        list.addView(stack);
        list.addView(shift);
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return ""; // собственный пакет всегда установлен
        }
    }

    // ---- запуск: заставка и время простоя

    private void addStart(LinearLayout list) {
        list.addView(button(R.string.show_clock, new View.OnClickListener() {
            @Override public void onClick(View v) {
                startActivity(new Intent(SettingsActivity.this, ClockActivity.class)
                        .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
            }
        }));
        dream = button(R.string.dream_set, new View.OnClickListener() {
            @Override public void onClick(View v) { chooseDream(); }
        });
        list.addView(dream);
        list.addView(label(R.string.idle));
        idle = new Spinner(this);
        idle.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (idleMinutes[pos] != StartSettings.idleMinutes(SettingsActivity.this)) setIdle(idleMinutes[pos]);
            }
            @Override public void onNothingSelected(AdapterView<?> p) { }
        });
        list.addView(idle);
    }

    private void showStart() {
        dream.setText(StartSettings.isDream(this) ? R.string.dream_on : R.string.dream_set);
        int now = StartSettings.idleMinutes(this);
        idleMinutes = StartSettings.choices(now);
        String[] names = new String[idleMinutes.length];
        int selected = 0;
        for (int i = 0; i < names.length; i++) {
            names[i] = idleMinutes[i] == 0 ? getString(R.string.idle_never)
                    : getString(R.string.idle_minutes, idleMinutes[i]);
            if (idleMinutes[i] == now) selected = i;
        }
        idle.setAdapter(adapter(names));
        idle.setSelection(selected);
    }

    private void setIdle(int minutes) {
        if (Settings.System.canWrite(this)) {
            if (!StartSettings.setIdleMinutes(this, minutes)) toast(R.string.idle_denied);
        } else {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_WRITE_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
                toast(R.string.idle_allow);
            } catch (ActivityNotFoundException e) {
                toast(R.string.idle_denied);
            }
        }
        showStart();
    }

    private void chooseDream() {
        if (StartSettings.makeDream(this)) {
            showStart();
            return;
        }
        try {
            startActivity(new Intent(Settings.ACTION_DREAM_SETTINGS));
            toast(R.string.dream_choose);
        } catch (ActivityNotFoundException e) {
            // у Android TV раздел «Заставка» есть не везде и отдельно не открывается
            startActivity(new Intent(Settings.ACTION_SETTINGS));
            toast(R.string.dream_missing);
        }
    }

    private void pickFont() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("*/*"), PICK_FONT); // у файлов .ttf на разных устройствах разный тип
        } catch (ActivityNotFoundException e) {
            toast(R.string.font_bad);
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_FONT || result != RESULT_OK || data == null || data.getData() == null) return;
        if (!importFont(data.getData())) toast(R.string.font_bad);
    }

    /** Копирует шрифт внутрь приложения, чтобы он работал и после удаления исходного файла. */
    private boolean importFont(Uri uri) {
        File file = new File(getFilesDir(), "font-" + System.currentTimeMillis());
        boolean ok = false;
        try {
            copy(uri, file);
            Typeface face = Typeface.createFromFile(file);
            Paint p = new Paint();
            p.setTypeface(face);
            // для негодного файла Android молча возвращает шрифт по умолчанию
            ok = !Typeface.DEFAULT.equals(face) && p.hasGlyph("0");
        } catch (IOException | RuntimeException e) {
            // ok остаётся false
        }
        if (!ok) {
            file.delete();
            return false;
        }
        if (!cfg.customFile.isEmpty()) new File(getFilesDir(), cfg.customFile).delete();
        cfg.customFile = file.getName();
        cfg.customName = displayName(uri);
        cfg.font = Config.FONT_CUSTOM;
        fillFonts();
        changed();
        return true;
    }

    private void copy(Uri uri, File to) throws IOException {
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(to)) {
            if (in == null) throw new IOException("no data");
            byte[] buf = new byte[65536];
            long total = 0;
            for (int n; (n = in.read(buf)) > 0; ) {
                total += n;
                if (total > MAX_FONT_BYTES) throw new IOException("too big");
                out.write(buf, 0, n);
            }
        }
    }

    private String displayName(Uri uri) {
        String name = null;
        try (Cursor c = getContentResolver().query(uri,
                new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) name = c.getString(0);
        } catch (RuntimeException e) {
            // источник не сообщает имя
        }
        if (name == null || name.isEmpty()) return "шрифт";
        return name.replaceFirst("\\.[A-Za-z0-9]{3,4}$", "");
    }

    // ---- мелкие помощники для разметки

    /** Белая рамка вокруг выбранного элемента: с дивана должно быть видно, где курсор пульта. */
    private void outlineFocused(ViewGroup group) {
        for (int i = 0; i < group.getChildCount(); i++) {
            View v = group.getChildAt(i);
            if (v instanceof RadioGroup) {
                outlineFocused((ViewGroup) v);
            } else if (v.isFocusable()) {
                GradientDrawable frame = new GradientDrawable();
                frame.setStroke(dp(2), 0xFFFFFFFF);
                frame.setCornerRadius(dp(6));
                StateListDrawable states = new StateListDrawable();
                states.addState(new int[] { android.R.attr.state_focused }, frame);
                v.setForeground(states);
            }
        }
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private void toast(int text) { Toast.makeText(this, text, Toast.LENGTH_LONG).show(); }

    private LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    private TextView label(int text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(15);
        t.setPadding(0, dp(14), 0, dp(2));
        return t;
    }

    private TextView note(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(13);
        t.setAlpha(0.65f);
        t.setPadding(0, dp(8), 0, dp(8));
        return t;
    }

    private Button button(int text, View.OnClickListener click) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setOnClickListener(click);
        return b;
    }

    private ArrayAdapter<String> adapter(String[] items) {
        ArrayAdapter<String> a = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, items);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        return a;
    }
}
