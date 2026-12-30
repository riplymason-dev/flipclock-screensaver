package com.artezweb.flipclock;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;

/** Часы на весь экран. Касание показывает кнопку настроек, экран не гаснет. */
public final class ClockActivity extends Activity {
    private ClockView clock;
    private Button settings;

    private final Runnable hide = new Runnable() {
        @Override public void run() { settings.setVisibility(View.GONE); }
    };

    /** Рисовать и под вырезом камеры, чтобы часы стояли ровно по центру экрана. */
    static void useWholeScreen(Window window) {
        if (Build.VERSION.SDK_INT < 28) return;
        WindowManager.LayoutParams lp = window.getAttributes();
        lp.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30
                ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        window.setAttributes(lp);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        useWholeScreen(getWindow());

        FrameLayout root = new FrameLayout(this);
        clock = new ClockView(this, false);
        root.addView(clock);
        settings = new Button(this);
        settings.setText(R.string.settings);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        lp.bottomMargin = Math.round(24 * getResources().getDisplayMetrics().density);
        root.addView(settings, lp);
        setContentView(root);

        settings.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                startActivity(new Intent(ClockActivity.this, SettingsActivity.class)
                        .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
            }
        });
        clock.setFocusable(false); // с пульта работает onKeyDown
        clock.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (settings.getVisibility() == View.VISIBLE) hide.run();
                else showButton();
            }
        });
    }

    private void showButton() {
        settings.setVisibility(View.VISIBLE);
        settings.requestFocus();
        settings.removeCallbacks(hide);
        settings.postDelayed(hide, 4000);
    }

    /** Пульт: любая кнопка, кроме «Назад», сначала показывает кнопку настроек. */
    @Override public boolean onKeyDown(int code, KeyEvent event) {
        boolean remote = code == KeyEvent.KEYCODE_DPAD_CENTER || code == KeyEvent.KEYCODE_ENTER
                || code == KeyEvent.KEYCODE_MENU || code == KeyEvent.KEYCODE_DPAD_UP
                || code == KeyEvent.KEYCODE_DPAD_DOWN || code == KeyEvent.KEYCODE_DPAD_LEFT
                || code == KeyEvent.KEYCODE_DPAD_RIGHT;
        if (!remote) return super.onKeyDown(code, event);
        showButton();
        return true;
    }

    @Override protected void onResume() {
        super.onResume();
        clock.setConfig(Config.load(this));
        showButton();
    }

    @SuppressWarnings("deprecation") // работает на всех версиях, начиная с Android 6
    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }
}
