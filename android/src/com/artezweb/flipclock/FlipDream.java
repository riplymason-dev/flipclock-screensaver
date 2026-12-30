package com.artezweb.flipclock;

import android.service.dreams.DreamService;

/** Системная заставка Android. Закрывается касанием, как обычная заставка. */
public final class FlipDream extends DreamService {
    @Override public void onAttachedToWindow() {
        super.onAttachedToWindow();
        setInteractive(false);
        setFullscreen(true);
        ClockActivity.useWholeScreen(getWindow());
        setContentView(new ClockView(this, false));
    }
}
