package com.artezweb.flipclock;

import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.Context;
import android.provider.Settings;
import java.util.Arrays;

/**
 * Системные настройки запуска заставки. Время простоя Android хранит в
 * SCREEN_OFF_TIMEOUT. Выбрать заставку приложение может само, только если
 * ему один раз выдали WRITE_SECURE_SETTINGS через adb.
 */
final class StartSettings {
    private static final String COMPONENTS = "screensaver_components";
    private static final int[] MINUTES = { 5, 10, 15, 30 };

    private StartSettings() { }

    /** 0, если экран настроен не гаснуть: тогда и заставка не включается. */
    static int idleMinutes(Context c) {
        long ms = Settings.System.getInt(c.getContentResolver(), Settings.System.SCREEN_OFF_TIMEOUT, 0);
        if (ms <= 0 || ms > 24 * 3600000L) return 0;
        return (int) Math.max(1, Math.round(ms / 60000.0));
    }

    /** Обычные варианты плюс текущее значение, если оно другое. */
    static int[] choices(int current) {
        if (Arrays.binarySearch(MINUTES, current) >= 0) return MINUTES;
        int[] all = Arrays.copyOf(MINUTES, MINUTES.length + 1);
        all[MINUTES.length] = current;
        Arrays.sort(all);
        return all;
    }

    static boolean setIdleMinutes(Context c, int minutes) {
        try {
            return Settings.System.putInt(c.getContentResolver(),
                    Settings.System.SCREEN_OFF_TIMEOUT, minutes * 60000);
        } catch (RuntimeException e) {
            return false;
        }
    }

    static boolean isDream(Context c) {
        try {
            String set = Settings.Secure.getString(c.getContentResolver(), COMPONENTS);
            return set != null && new ComponentName(c, FlipDream.class)
                    .equals(ComponentName.unflattenFromString(set.split(",")[0]));
        } catch (RuntimeException e) {
            return false; // система не даёт прочитать настройку
        }
    }

    /** false, если разрешения нет и заставку нужно выбрать в системном меню. */
    static boolean makeDream(Context c) {
        try {
            ContentResolver r = c.getContentResolver();
            Settings.Secure.putString(r, COMPONENTS, new ComponentName(c, FlipDream.class).flattenToString());
            Settings.Secure.putInt(r, "screensaver_enabled", 1);
            Settings.Secure.putInt(r, "screensaver_activate_on_sleep", 1);
            return isDream(c);
        } catch (RuntimeException e) {
            return false;
        }
    }
}
