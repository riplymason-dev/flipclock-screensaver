package com.artezweb.flipclock;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import java.io.File;

/** Настройки часов. Значения и пределы те же, что в версии для Windows. */
final class Config {
    static final int SEC_NONE = 0, SEC_TILE = 1, SEC_CORNER = 2, SEC_BAR = 3;
    static final int FONT_ROBOTO = 0, FONT_BARLOW = 1, FONT_SYSTEM = 2, FONT_CUSTOM = 3;

    boolean use24h = true;
    int secStyle = SEC_NONE;
    int bgLevel = 0;       // 0..100, 0 = чисто чёрный
    int cardLevel = 30;    // 0..100
    int digitLevel = 94;   // 20..100
    int padPct = 30;       // 0..100, поля вокруг цифр
    int sizePct = 80;      // 30..100, доля ширины экрана
    int font = FONT_ROBOTO;
    String customFile = ""; // имя файла в getFilesDir()
    String customName = ""; // как показывать в настройках
    boolean stack = true;   // вертикальный экран: минуты под часами
    boolean shift = true;   // защита от выгорания

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("clock", Context.MODE_PRIVATE);
    }

    static Config load(Context ctx) {
        SharedPreferences p = prefs(ctx);
        Config c = new Config();
        c.use24h = p.getBoolean("use24h", c.use24h);
        c.secStyle = clamp(p.getInt("secStyle", c.secStyle), SEC_NONE, SEC_BAR);
        c.bgLevel = clamp(p.getInt("bgLevel", c.bgLevel), 0, 100);
        c.cardLevel = clamp(p.getInt("cardLevel", c.cardLevel), 0, 100);
        c.digitLevel = clamp(p.getInt("digitLevel", c.digitLevel), 20, 100);
        c.padPct = clamp(p.getInt("padPct", c.padPct), 0, 100);
        c.sizePct = clamp(p.getInt("sizePct", c.sizePct), 30, 100);
        c.font = clamp(p.getInt("font", c.font), FONT_ROBOTO, FONT_CUSTOM);
        c.customFile = p.getString("customFile", "");
        c.customName = p.getString("customName", "");
        c.stack = p.getBoolean("stack", c.stack);
        c.shift = p.getBoolean("shift", c.shift);
        if (c.customFile.isEmpty() || !new File(ctx.getFilesDir(), c.customFile).exists()) {
            c.customFile = "";
            c.customName = "";
            if (c.font == FONT_CUSTOM) c.font = FONT_ROBOTO;
        }
        return c;
    }

    void save(Context ctx) {
        prefs(ctx).edit()
                .putBoolean("use24h", use24h)
                .putInt("secStyle", secStyle)
                .putInt("bgLevel", bgLevel)
                .putInt("cardLevel", cardLevel)
                .putInt("digitLevel", digitLevel)
                .putInt("padPct", padPct)
                .putInt("sizePct", sizePct)
                .putInt("font", font)
                .putString("customFile", customFile)
                .putString("customName", customName)
                .putBoolean("stack", stack)
                .putBoolean("shift", shift)
                .apply();
    }

    Typeface typeface(Context ctx) {
        try {
            switch (font) {
                case FONT_BARLOW: return Typeface.createFromAsset(ctx.getAssets(), "barlow.ttf");
                case FONT_SYSTEM: return Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
                case FONT_CUSTOM: return Typeface.createFromFile(new File(ctx.getFilesDir(), customFile));
                default: break;
            }
        } catch (RuntimeException e) {
            // повреждённый файл шрифта: показываем встроенный
        }
        return Typeface.createFromAsset(ctx.getAssets(), "roboto.ttf");
    }

    int bgColor() { return gray(bgLevel * 64 / 100); }
    int cardColor() { return gray(cardLevel * 80 / 100); }
    int digitColor() { return gray(digitLevel * 255 / 100); }
    int barTrackColor() { return gray(bgLevel * 64 / 100 + 34); }

    private static int gray(int g) { return Color.rgb(g, g, g); }

    private static int clamp(int v, int lo, int hi) { return Math.max(lo, Math.min(hi, v)); }
}
