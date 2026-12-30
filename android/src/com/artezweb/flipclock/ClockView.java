package com.artezweb.flipclock;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.view.View;
import java.util.Calendar;
import java.util.Locale;

/**
 * Перекидные часы. Одна и та же View работает в приложении, в системной
 * заставке и в превью настроек. Пропорции и анимация повторяют flipclock.c.
 */
final class ClockView extends View {
    private static final long ANIM_MS = 600;
    private static final float REF = 1000f;       // размер шрифта, в котором снимаются мерки
    private static final float GAP = 0.06f;       // промежуток, доля ширины плитки
    private static final float SMALL = 0.36f;     // плитка секунд
    private static final float BAR_GAP = 0.065f, BAR = 0.011f; // полоса, доли высоты плитки

    /** Одна сторона пластинки: контуры цифр и мелкой подписи. */
    private static final class Face {
        String text = "", corner = "";
        final Path path = new Path();
    }

    private static final class Card {
        final RectF box = new RectF();
        float em;
        Face cur = new Face(), prev = new Face();
        long animStart;
        boolean animating;
    }

    private final Card[] cards = { new Card(), new Card(), new Card() };
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG | Paint.LINEAR_TEXT_FLAG);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF bar = new RectF();
    private final RectF tmp = new RectF();
    private final Rect bounds = new Rect();
    private final Path glyphs = new Path();
    private final boolean preview;

    private Config cfg;
    private String fontKey;
    private float inkTop, inkBottom, inkWidth;    // габариты цифр при размере REF
    private int count = 2;
    private float smallEm;
    private boolean running;

    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            if (!running) return;
            tick(true);
            long wait = 1000 - System.currentTimeMillis() % 1000;
            if (cfg.secStyle == Config.SEC_BAR && bar.width() > 0) {
                invalidate();
                wait = Math.min(wait, Math.max(30, (long) (60000 / bar.width())));
            }
            postDelayed(this, wait);
        }
    };

    ClockView(Context context, boolean preview) {
        super(context);
        this.preview = preview;
        setConfig(Config.load(context));
    }

    void setConfig(Config c) {
        cfg = c;
        String key = c.font + "/" + c.customFile;
        if (!key.equals(fontKey)) {
            fontKey = key;
            text.setTypeface(c.typeface(getContext()));
            measureDigits();
        }
        relayout();
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        updateRunning();
    }

    @Override protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        updateRunning();
    }

    @Override protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        updateRunning();
    }

    private void updateRunning() {
        boolean run = isAttachedToWindow() && getWindowVisibility() == VISIBLE;
        if (run == running) return;
        running = run;
        removeCallbacks(ticker);
        if (run) {
            tick(false); // после паузы показываем время сразу, без перелистывания
            post(ticker);
        }
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        relayout();
    }

    /** Верх, низ и наибольшая ширина пары цифр по реальному контуру. */
    private void measureDigits() {
        text.setTextSize(REF);
        inkTop = 0;
        inkBottom = -REF;
        inkWidth = 0;
        for (int i = 0; i < 100; i++) {
            text.getTextBounds(String.format(Locale.ROOT, "%02d", i), 0, 2, bounds);
            inkTop = Math.min(inkTop, bounds.top);
            inkBottom = Math.max(inkBottom, bounds.bottom);
            inkWidth = Math.max(inkWidth, bounds.width());
        }
        if (inkBottom - inkTop < 50 || inkWidth < 50) { // в шрифте нет цифр
            inkTop = -700;
            inkBottom = 0;
            inkWidth = 1000;
        }
    }

    /** Плитка = габарит цифр выбранного шрифта + поля; затем всё масштабируется под экран. */
    private void relayout() {
        int w = getWidth(), h = getHeight();
        if (w == 0 || h == 0) return;
        boolean tile = cfg.secStyle == Config.SEC_TILE, barOn = cfg.secStyle == Config.SEC_BAR;
        boolean stacked = cfg.stack && h > w;
        count = tile ? 3 : 2;

        float dh = inkBottom - inkTop;
        float pad = dh * (0.06f + 0.54f * cfg.padPct / 100f);
        float tw = inkWidth + 2 * pad, th = dh + 2 * pad, gap = tw * GAP;
        float unitsW, unitsH;
        if (stacked) {
            unitsW = tw;
            unitsH = 2 * th + gap + (tile ? gap + SMALL * th : 0);
        } else {
            unitsW = 2 * tw + gap + (tile ? gap + SMALL * tw : 0);
            unitsH = th;
        }
        if (barOn) unitsH += th * (BAR_GAP + BAR);
        float k = Math.min(w * cfg.sizePct / 100f / unitsW, h * 0.9f / unitsH);

        float cw = tw * k, ch = th * k, g = gap * k;
        float x0 = (w - unitsW * k) / 2, y0 = (h - unitsH * k) / 2;
        cards[0].box.set(x0, y0, x0 + cw, y0 + ch);
        cards[1].box.set(cards[0].box);
        cards[1].box.offset(stacked ? 0 : cw + g, stacked ? ch + g : 0);
        RectF last = cards[1].box;
        float sw = cw * SMALL, sh = ch * SMALL;
        if (stacked) cards[2].box.set(last.right - sw, last.bottom + g, last.right, last.bottom + g + sh);
        else cards[2].box.set(last.right + g, last.bottom - sh, last.right + g + sw, last.bottom);
        cards[0].em = cards[1].em = REF * k;
        cards[2].em = REF * k * SMALL;
        smallEm = dh * k * 0.13f;

        bar.setEmpty();
        if (barOn) {
            float top = last.bottom + ch * BAR_GAP;
            bar.set(cards[0].box.left, top, last.right, top + Math.max(2, ch * BAR));
        }
        for (Card c : cards) {
            c.animating = false;
            c.cur.text = "";
            c.prev.text = "";
        }
        tick(false);
        invalidate();
    }

    /** Обновляет цифры; animate = перелистывать изменившиеся плитки. */
    private void tick(boolean animate) {
        if (getWidth() == 0) return;
        Calendar t = Calendar.getInstance();
        int hour = t.get(Calendar.HOUR_OF_DAY);
        String ss = two(t.get(Calendar.SECOND));
        String ampm = "";
        String hh = two(hour);
        if (!cfg.use24h) {
            hh = String.valueOf(hour % 12 == 0 ? 12 : hour % 12);
            ampm = hour < 12 ? "AM" : "PM";
        }
        update(cards[0], hh, ampm, false, animate);
        update(cards[1], two(t.get(Calendar.MINUTE)), cfg.secStyle == Config.SEC_CORNER ? ss : "", true, animate);
        if (count == 3) update(cards[2], ss, "", false, animate);
    }

    private static String two(int v) { return (v < 10 ? "0" : "") + v; }

    private void update(Card c, String txt, String corner, boolean cornerRight, boolean animate) {
        boolean flip = !txt.equals(c.cur.text);
        if (!flip && corner.equals(c.cur.corner)) return;
        if (flip) {
            Face old = c.prev;
            c.prev = c.cur;
            c.cur = old;
            c.animating = animate && !c.prev.text.isEmpty();
            c.animStart = SystemClock.uptimeMillis();
        }
        build(c, c.cur, txt, corner, cornerRight);
        invalidate();
    }

    /** Строит контуры в координатах плитки. Середина цифр попадает точно на линию сгиба. */
    private void build(Card c, Face f, String txt, String corner, boolean cornerRight) {
        float w = c.box.width(), h = c.box.height();
        f.text = txt;
        f.corner = corner;
        f.path.rewind();
        text.setTextSize(REF);
        text.getTextBounds(txt, 0, txt.length(), bounds);
        float k = c.em / REF;
        text.setTextSize(c.em);
        text.getTextPath(txt, 0, txt.length(), w / 2 - bounds.exactCenterX() * k,
                h / 2 - (inkTop + inkBottom) / 2 * k, glyphs);
        f.path.addPath(glyphs);
        if (!corner.isEmpty()) {
            text.setTextSize(smallEm);
            float x = cornerRight ? w * 0.93f - text.measureText(corner) : w * 0.07f;
            text.getTextPath(corner, 0, corner.length(), x, h * 0.92f, glyphs);
            f.path.addPath(glyphs);
        }
    }

    @Override protected void onDraw(Canvas canvas) {
        canvas.drawColor(cfg.bgColor());
        canvas.save();
        if (cfg.shift && !preview) {
            // медленный обход вокруг центра: цикл 12 минут, радиус около 1% экрана
            double a = 2 * Math.PI * (System.currentTimeMillis() / 60000 % 12) / 12;
            float r = Math.min(getWidth(), getHeight()) * 0.01f;
            canvas.translate(Math.round(r * Math.cos(a)), Math.round(r * Math.sin(a)));
        }
        long now = SystemClock.uptimeMillis();
        boolean more = false;
        for (int i = 0; i < count; i++) more |= drawCard(canvas, cards[i], now);
        if (!bar.isEmpty()) drawBar(canvas);
        canvas.restore();
        if (more) postInvalidateOnAnimation();
    }

    private boolean drawCard(Canvas canvas, Card c, long now) {
        float w = c.box.width(), h = c.box.height(), half = h / 2;
        canvas.save();
        canvas.translate(c.box.left, c.box.top);
        float t = c.animating ? (now - c.animStart) / (float) ANIM_MS : 1;
        if (t >= 1) {
            c.animating = false;
            drawFace(canvas, c.cur, w, h);
        } else {
            t = Math.max(0, t);
            // сверху уже новое значение, снизу ещё старое, между ними падает пластинка
            drawHalf(canvas, c.cur, w, h, true, 1);
            drawHalf(canvas, c.prev, w, h, false, 1);
            float cos = (float) Math.cos(Math.PI * t * t * (3 - 2 * t));
            if (cos > 0) drawHalf(canvas, c.prev, w, h, true, cos);
            else drawHalf(canvas, c.cur, w, h, false, -cos);
        }
        float line = Math.max(1, Math.round(h / 110));
        fill.setColor(cfg.bgColor());
        canvas.drawRect(0, half - line / 2, w, half + line / 2, fill);
        canvas.restore();
        return c.animating;
    }

    private void drawHalf(Canvas canvas, Face f, float w, float h, boolean top, float scale) {
        if (scale < 0.004f) return;
        canvas.save();
        canvas.scale(1, scale, 0, h / 2);
        if (top) canvas.clipRect(0, 0, w, h / 2);
        else canvas.clipRect(0, h / 2, w, h);
        drawFace(canvas, f, w, h);
        canvas.restore();
    }

    private void drawFace(Canvas canvas, Face f, float w, float h) {
        // подложка непрозрачна всегда, иначе при чёрных плитках просвечивала бы нижняя сторона
        fill.setColor(cfg.cardColor());
        tmp.set(0, 0, w, h);
        canvas.drawRoundRect(tmp, w / 16, w / 16, fill);
        fill.setColor(cfg.digitColor());
        canvas.drawPath(f.path, fill);
    }

    private void drawBar(Canvas canvas) {
        float r = bar.height() / 2;
        fill.setColor(cfg.barTrackColor());
        canvas.drawRoundRect(bar, r, r, fill);
        // смещения часовых поясов кратны минуте, поэтому хватает остатка от UTC
        float len = bar.width() * (System.currentTimeMillis() % 60000) / 60000f;
        if (len < bar.height()) return;
        tmp.set(bar.left, bar.top, bar.left + len, bar.bottom);
        fill.setColor(cfg.digitColor());
        canvas.drawRoundRect(tmp, r, r, fill);
    }
}
