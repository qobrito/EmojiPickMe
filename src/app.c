/* What is written on the scroll, and how it reacts to keys and the mouse.
 *
 * The paper is a CPU canvas (PAPER_W x PAPER_H) redrawn every frame and
 * uploaded as a texture:
 *
 *   ┌──────────────────────────────┐
 *   │ ЭМОДЗИ                    RU │  title, red ink, double size
 *   │ > огонь▌                     │  search line
 *   │══════════════════════════════│  double red rule
 *   │🔥│ огонь                      │  list: picture, name,
 *   │  │ fire                       │  English name in faded ink
 *   │──┼───────────────────────────│  ruled lines, red margin line
 *   │   ...                        │
 *   │──────────────────────────────│
 *   │ ↵ копия  esc выход   12/1923 │  footer
 *   └──────────────────────────────┘
 *
 * Only the list moves when scrolling; the rolls turn with it.
 */
#include "app.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "canvas.h"
#include "config.h"
#include "data.h"
#include "font.h"
#include "scene.h"
#include "search.h"
#include "utf8.h"

/* layout of the paper, in pixels */
#define MARGIN_X 27   /* red margin line */
#define TEXT_X 31
#define TITLE_Y 4
#define SEARCH_Y 27
#define RULE_Y 41
#define LIST_Y 45
#define FOOT_RULE_Y 259
#define FOOT_Y 262
#define LIST_H (FOOT_RULE_Y - LIST_Y)
#define ROW_H 22
#define PAGE (LIST_H / ROW_H - 1)
#define BG_H 512      /* the paper pattern repeats after this many rows */

/* inks */
#define INK RGBA(40, 34, 56, 255)
#define FADED RGBA(146, 132, 112, 255)
#define RED RGBA(178, 38, 34, 255)
#define RED_SOFT RGBA(214, 140, 128, 255)
#define RULE RGBA(186, 198, 208, 255)
#define MARKER RGBA(250, 222, 80, 170)
#define HOVER RGBA(150, 120, 60, 40)

#define T_OPEN 0.38
#define T_CLOSE 0.20
#define T_PAGE 0.42

enum mode { MODE_LIST, MODE_SETTINGS };
enum { SET_LANG, SET_RECENT, SET_RECENT_MAX, SET_CLEAR, SET_COUNT };

struct strings {
    const char *title, *settings, *placeholder, *nothing, *hint_list, *hint_settings;
    const char *lang, *lang_auto, *recent, *recent_max, *clear, *clear_hint, *yes, *no;
};

static const struct strings EN = {
    .title = "EMOJI",
    .settings = "SETTINGS",
    .placeholder = "type to search…",
    .nothing = "nothing found",
    .hint_list = "↵ copy  esc quit",
    .hint_settings = "←→ change  esc back",
    .lang = "Language of names",
    .lang_auto = "auto",
    .recent = "Show recent emoji",
    .recent_max = "Remember at most",
    .clear = "Forget recent emoji",
    .clear_hint = "↵ to forget",
    .yes = "yes",
    .no = "no",
};

static const struct strings RU = {
    .title = "ЭМОДЗИ",
    .settings = "НАСТРОЙКИ",
    .placeholder = "пиши для поиска…",
    .nothing = "ничего не найдено",
    .hint_list = "↵ копия  esc выход",
    .hint_settings = "←→ менять  esc назад",
    .lang = "Язык названий",
    .lang_auto = "авто",
    .recent = "Показывать недавние",
    .recent_max = "Сколько помнить",
    .clear = "Забыть недавние",
    .clear_hint = "↵ забыть",
    .yes = "да",
    .no = "нет",
};

static struct {
    bool dry_run;
    const struct strings *str;
    struct config cfg;
    struct canvas paper;
    uint32_t bg[PAPER_W * BG_H];

    int recent[RECENT_LIMIT], n_recent;
    char query[256];
    size_t qlen;
    int *results, n_results;
    int sel;
    float scroll, scroll_target;

    enum mode mode;
    int set_sel;
    double page_start; /* switching between list and settings */
    bool paging;
    enum mode page_from;

    double start, close_start, now, last_frame, last_type, last_mouse;
    bool started, closing, picked, done;

    bool mouse_in, pressed, dragging;
    float mx, my, press_y, press_scroll;
    int hover;                /* row (list index or settings item) under the mouse */
    enum { ON_NOTHING, ON_PAPER, ON_TOP_ROLL, ON_BOTTOM_ROLL } where;
    float tilt_x, tilt_y;

    struct scene_state scene;
} A;

/* ───────────── helpers ───────────── */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float ease_out(float t) { t = 1 - t; return 1 - t * t * t; }

static uint32_t hash2(uint32_t x, uint32_t y)
{
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static int recent_shown(void)
{
    if (!A.cfg.recent_enabled)
        return 0;
    return A.n_recent < A.cfg.recent_max ? A.n_recent : A.cfg.recent_max;
}

static float max_scroll(void)
{
    int rows = A.mode == MODE_LIST ? A.n_results : SET_COUNT;
    float m = (float)(rows * ROW_H - LIST_H);
    return m > 0 ? m : 0;
}

static void run_search(void)
{
    A.n_results = search_run(A.query, A.recent, recent_shown(), A.results, data_count());
    A.sel = 0;
    A.scroll_target = 0;
}

static void ensure_visible(int row)
{
    float top = (float)(row * ROW_H);
    if (top < A.scroll_target)
        A.scroll_target = top;
    if (top + ROW_H > A.scroll_target + LIST_H)
        A.scroll_target = top + ROW_H - LIST_H;
    A.scroll_target = clampf(A.scroll_target, 0, max_scroll());
}

static void select_row(int row)
{
    if (A.n_results == 0)
        return;
    A.sel = row < 0 ? 0 : row >= A.n_results ? A.n_results - 1 : row;
    ensure_visible(A.sel);
}

/* The interface speaks Russian when the names are Russian, otherwise
 * English: these are the only two translations of the few UI words. */
static void pick_strings(void) { A.str = !strcmp(data_lang(), "ru") ? &RU : &EN; }

static void apply_language(void)
{
    const char *code = strcmp(A.cfg.language, "auto") ? A.cfg.language : data_lang_from_env();
    if (!data_set_lang(code))
        data_set_lang(data_lang_from_env());
    pick_strings();
    run_search();
}

static void save_config(void)
{
    if (!A.dry_run)
        config_save(&A.cfg);
}

/* ───────────── actions ───────────── */

static void close_window(void)
{
    if (A.closing)
        return;
    A.closing = true;
    A.close_start = A.now;
}

static void pick(int idx)
{
    const struct emoji *e = data_get(idx);
    if (!e || A.closing)
        return;
    if (!A.dry_run) {
        plat_set_clipboard(e->str);
        /* most recent first, no duplicates */
        int n = 0, list[RECENT_LIMIT];
        list[n++] = idx;
        for (int i = 0; i < A.n_recent && n < A.cfg.recent_max; i++)
            if (A.recent[i] != idx)
                list[n++] = A.recent[i];
        memcpy(A.recent, list, sizeof(int) * (size_t)n);
        A.n_recent = n;
        recent_save(A.recent, A.n_recent);
    }
    A.picked = true;
    close_window();
}

static void switch_mode(enum mode m)
{
    if (A.mode == m)
        return;
    A.page_from = A.mode;
    A.mode = m;
    A.paging = true;
    A.page_start = A.now;
    A.hover = -1;
    if (m == MODE_SETTINGS) {
        A.set_sel = 0;
        A.scroll = A.scroll_target = 0;
    } else {
        select_row(A.sel);
        A.scroll = A.scroll_target;
    }
}

static int lang_index(void)
{
    if (!strcmp(A.cfg.language, "auto"))
        return -1;
    for (int i = 0; i < data_lang_count(); i++) {
        const char *code, *name;
        data_lang_at(i, &code, &name);
        if (!strcmp(code, A.cfg.language))
            return i;
    }
    return -1;
}

/* dir: -1 / +1 to change a value, 0 to "press" the item */
static void change_setting(int item, int dir)
{
    switch (item) {
    case SET_LANG: {
        int n = data_lang_count(), i = lang_index() + (dir ? dir : 1);
        if (i < -1)
            i = n - 1;
        if (i >= n)
            i = -1;
        if (i < 0) {
            snprintf(A.cfg.language, sizeof A.cfg.language, "auto");
        } else {
            const char *code, *name;
            data_lang_at(i, &code, &name);
            snprintf(A.cfg.language, sizeof A.cfg.language, "%s", code);
        }
        apply_language();
        break;
    }
    case SET_RECENT:
        A.cfg.recent_enabled = !A.cfg.recent_enabled;
        run_search();
        break;
    case SET_RECENT_MAX: {
        int step = dir ? dir : 1;
        A.cfg.recent_max = (int)clampf((float)(A.cfg.recent_max + step), 1, RECENT_LIMIT);
        if (A.n_recent > A.cfg.recent_max) {
            A.n_recent = A.cfg.recent_max;
            if (!A.dry_run)
                recent_save(A.recent, A.n_recent);
        }
        run_search();
        break;
    }
    case SET_CLEAR:
        if (dir == 0) {
            A.n_recent = 0;
            if (!A.dry_run)
                recent_save(A.recent, 0);
            run_search();
        }
        return;
    }
    save_config();
}

/* ───────────── input ───────────── */

static void type_text(const char *t)
{
    size_t n = strlen(t);
    if (A.qlen + n >= sizeof A.query - 1)
        return;
    memcpy(A.query + A.qlen, t, n + 1);
    A.qlen += n;
    run_search();
}

static void erase_word(void)
{
    while (A.qlen && A.query[A.qlen - 1] == ' ')
        utf8_pop(A.query, &A.qlen);
    while (A.qlen && A.query[A.qlen - 1] != ' ')
        utf8_pop(A.query, &A.qlen);
    run_search();
}

static void key_list(const struct event *ev)
{
    bool ctrl = ev->mods & MOD_CTRL;
    uint32_t k = ctrl ? ev->base_keysym : ev->keysym;
    switch (k) {
    case XKB_KEY_Escape:
        close_window();
        return;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        if (A.n_results)
            pick(A.results[A.sel]);
        return;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
        select_row(A.sel - 1);
        return;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
        select_row(A.sel + 1);
        return;
    case XKB_KEY_Page_Up:
        select_row(A.sel - PAGE);
        return;
    case XKB_KEY_Page_Down:
        select_row(A.sel + PAGE);
        return;
    case XKB_KEY_Home:
        select_row(0);
        return;
    case XKB_KEY_End:
        select_row(A.n_results - 1);
        return;
    case XKB_KEY_BackSpace:
        if (ctrl)
            erase_word();
        else if (A.qlen) {
            utf8_pop(A.query, &A.qlen);
            run_search();
        }
        return;
    }
    if (ctrl) {
        switch (k) {
        case XKB_KEY_p:
        case XKB_KEY_k:
            select_row(A.sel - 1);
            break;
        case XKB_KEY_n:
        case XKB_KEY_j:
            select_row(A.sel + 1);
            break;
        case XKB_KEY_w:
            erase_word();
            break;
        case XKB_KEY_u:
            A.qlen = 0;
            A.query[0] = 0;
            run_search();
            break;
        case XKB_KEY_comma:
            switch_mode(MODE_SETTINGS);
            break;
        }
        return;
    }
    if (ev->text[0])
        type_text(ev->text);
}

static void key_settings(const struct event *ev)
{
    bool ctrl = ev->mods & MOD_CTRL;
    uint32_t k = ctrl ? ev->base_keysym : ev->keysym;
    if (k == XKB_KEY_Escape || (ctrl && k == XKB_KEY_comma)) {
        switch_mode(MODE_LIST);
        return;
    }
    switch (k) {
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
        A.set_sel = (A.set_sel + SET_COUNT - 1) % SET_COUNT;
        break;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
    case XKB_KEY_Tab:
        A.set_sel = (A.set_sel + 1) % SET_COUNT;
        break;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left:
        change_setting(A.set_sel, (ev->mods & MOD_SHIFT) && A.set_sel == SET_RECENT_MAX ? -10 : -1);
        break;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right:
        change_setting(A.set_sel, (ev->mods & MOD_SHIFT) && A.set_sel == SET_RECENT_MAX ? 10 : 1);
        break;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
    case XKB_KEY_space:
        change_setting(A.set_sel, 0);
        break;
    }
}

/* figures out what is under the mouse */
static void locate_mouse(void)
{
    A.hover = -1;
    A.where = ON_NOTHING;
    if (!A.mouse_in)
        return;
    float px, py;
    if (!scene_locate(&A.scene, A.mx / SCENE_PIX, A.my / SCENE_PIX, &px, &py))
        return;
    float len = PAPER_H * clampf(A.scene.open, 0, 1);
    bool across = px >= -26 && px < PAPER_W + 26; /* handles included */
    /* the rolls are in front of the paper edges, so they go first */
    if (across && py >= ROLL_OVERLAP - 2 * ROLL_R && py < ROLL_OVERLAP) {
        A.where = ON_TOP_ROLL;
    } else if (across && py >= len - ROLL_OVERLAP && py < len - ROLL_OVERLAP + 2 * ROLL_R) {
        A.where = ON_BOTTOM_ROLL;
    } else if (px >= 0 && px < PAPER_W && py >= 0 && py < len) {
        A.where = ON_PAPER;
        int y = (int)py;
        if (y >= LIST_Y && y < LIST_Y + LIST_H) {
            int row = (int)((float)(y - LIST_Y) + roundf(A.scroll)) / ROW_H;
            int rows = A.mode == MODE_LIST ? A.n_results : SET_COUNT;
            if (row >= 0 && row < rows)
                A.hover = row;
        }
    }
}

static void click(void)
{
    switch (A.where) {
    case ON_NOTHING:
        close_window(); /* a click next to the scroll dismisses it */
        return;
    case ON_TOP_ROLL:
        if (A.mode == MODE_LIST)
            select_row(A.sel - PAGE);
        return;
    case ON_BOTTOM_ROLL:
        if (A.mode == MODE_LIST)
            select_row(A.sel + PAGE);
        return;
    case ON_PAPER:
        break;
    }
    if (A.hover < 0)
        return;
    if (A.mode == MODE_LIST) {
        A.sel = A.hover;
        pick(A.results[A.hover]);
    } else {
        A.set_sel = A.hover;
        /* value items: the left half of the paper decreases, the right increases */
        int dir = A.hover == SET_CLEAR ? 0 : (A.mx / SCENE_PIX < FB_W / 2.0f ? -1 : 1);
        if (A.hover == SET_RECENT)
            dir = 0;
        change_setting(A.hover, dir);
    }
}

void app_event(const struct event *ev, double now)
{
    A.now = now;
    if (A.closing)
        return;
    switch (ev->type) {
    case EVENT_CLOSE:
        A.done = true;
        break;
    case EVENT_KEY:
        A.last_type = now;
        if (A.mode == MODE_LIST)
            key_list(ev);
        else
            key_settings(ev);
        break;
    case EVENT_MOTION:
        A.mouse_in = true;
        A.mx = (float)ev->x;
        A.my = (float)ev->y;
        A.last_mouse = now;
        if (A.pressed && fabsf(A.my - A.press_y) > 6)
            A.dragging = true;
        if (A.dragging) { /* the paper follows the mouse */
            A.scroll_target = clampf(A.press_scroll + (A.press_y - A.my) / SCENE_PIX, 0,
                                     max_scroll());
            A.scroll = A.scroll_target;
        }
        locate_mouse();
        break;
    case EVENT_LEAVE:
        A.mouse_in = false;
        A.pressed = A.dragging = false;
        locate_mouse();
        break;
    case EVENT_BUTTON:
        if (ev->button != BTN_LEFT)
            break;
        if (ev->pressed) {
            A.pressed = true;
            A.dragging = false;
            A.press_y = A.my;
            A.press_scroll = A.scroll;
        } else if (A.pressed) {
            A.pressed = false;
            if (!A.dragging)
                click();
            A.dragging = false;
        }
        break;
    case EVENT_SCROLL:
        A.scroll_target = clampf(A.scroll_target + (float)ev->dy * 1.5f, 0, max_scroll());
        break;
    }
}

/* ───────────── drawing the paper ───────────── */

/* aged paper: noise, fibres, a few stains, darker edges; tiles vertically */
static void make_background(void)
{
    uint32_t seed = 12345;
#define RND(n) ((int)((seed = seed * 1664525u + 1013904223u) >> 8) % (n))
    for (int y = 0; y < BG_H; y++) {
        float wave = 3.0f * sinf((float)y * 2 * 3.14159f / BG_H * 3); /* uneven tone */
        for (int x = 0; x < PAPER_W; x++) {
            int n = (int)(hash2((uint32_t)x, (uint32_t)y) & 7) - 3;
            float edge = 0;
            int d = x < PAPER_W - 1 - x ? x : PAPER_W - 1 - x;
            if (d < 5)
                edge = (5 - d) * 3.5f;
            int r = (int)(245 + n + wave - edge), g = (int)(237 + n + wave - edge * 1.2f),
                b = (int)(214 + n + wave * 1.5f - edge * 2.2f);
            A.bg[y * PAPER_W + x] = RGBA(r, g, b, 255);
        }
    }
    for (int i = 0; i < 160; i++) { /* fibres */
        int x = RND(PAPER_W), y = RND(BG_H), len = 3 + RND(9);
        for (int k = 0; k < len && x + k < PAPER_W; k++) {
            uint32_t *p = &A.bg[y * PAPER_W + x + k];
            *p = RGBA(CH_R(*p) - 9, CH_G(*p) - 10, CH_B(*p) - 12, 255);
        }
    }
    for (int i = 0; i < 7; i++) { /* age spots */
        int cx = RND(PAPER_W), cy = RND(BG_H), rad = 2 + RND(6);
        for (int y = -rad; y <= rad; y++)
            for (int x = -rad; x <= rad; x++) {
                if (x * x + y * y > rad * rad || cx + x < 0 || cx + x >= PAPER_W)
                    continue;
                uint32_t *p = &A.bg[((cy + y + BG_H) % BG_H) * PAPER_W + cx + x];
                *p = RGBA(CH_R(*p) - 6, CH_G(*p) - 9, CH_B(*p) - 18, 255);
            }
    }
    /* a faint coffee ring */
    {
        int cx = 150, cy = 300, rad = 26;
        for (int a = 0; a < 720; a++) {
            float t = (float)a / 720 * 2 * 3.14159f;
            float rr = rad + 1.5f * sinf(t * 5) + 0.8f * sinf(t * 11);
            int x = cx + (int)(rr * cosf(t)), y = cy + (int)(rr * sinf(t));
            if (x >= 0 && x < PAPER_W) {
                uint32_t *p = &A.bg[(y % BG_H) * PAPER_W + x];
                *p = RGBA(CH_R(*p) - 10, CH_G(*p) - 16, CH_B(*p) - 26, 255);
            }
        }
    }
#undef RND
}

/* paper rows y0..y1, `shift` = how far the paper pattern has moved */
static void draw_background(int y0, int y1, int shift)
{
    for (int y = y0; y < y1; y++) {
        int by = ((y + shift) % BG_H + BG_H) % BG_H;
        memcpy(&A.paper.px[y * PAPER_W], &A.bg[by * PAPER_W], PAPER_W * 4);
    }
}

static void hline(int x0, int x1, int y, uint32_t c)
{
    for (int x = x0; x < x1; x++)
        canvas_put(&A.paper, x, y, c);
}

/* yellow highlighter, a little uneven like a real marker */
static void marker(int y, int h, int seed)
{
    for (int x = TEXT_X - 3; x < PAPER_W - 3; x++) {
        int jt = (int)(hash2((uint32_t)(x / 3), (uint32_t)seed) % 3) - 1;
        int jb = (int)(hash2((uint32_t)(x / 3), (uint32_t)seed + 77) % 3) - 1;
        for (int yy = y + 1 + jt; yy < y + h - 1 + jb; yy++)
            canvas_put(&A.paper, x, yy, MARKER);
    }
}

static void blit_emoji(int idx, int x, int y)
{
    const struct atlas *at = data_atlas();
    int cx = (idx % at->cols) * at->cell, cy = (idx / at->cols) * at->cell;
    for (int j = 0; j < at->cell; j++)
        for (int i = 0; i < at->cell; i++)
            canvas_put(&A.paper, x + i, y + j, at->px[(cy + j) * at->w + cx + i]);
}

static void draw_list_rows(int y_off)
{
    int scroll = (int)lroundf(A.scroll);
    if (A.n_results == 0) {
        const char *s = A.str->nothing;
        font_draw(&A.paper, (PAPER_W - font_width(s)) / 2, LIST_Y + y_off + 40, s, FADED, 0);
        return;
    }
    int first = scroll / ROW_H;
    int recent_n = A.qlen ? 0 : recent_shown();
    for (int r = first; r < A.n_results; r++) {
        int y = LIST_Y + y_off + r * ROW_H - scroll;
        if (y >= LIST_Y + LIST_H)
            break;
        const struct emoji *e = data_get(A.results[r]);
        if (r == A.sel)
            marker(y, ROW_H, A.results[r]);
        else if (r == A.hover)
            canvas_fill(&A.paper, TEXT_X - 3, y + 1, PAPER_W - TEXT_X, ROW_H - 2, HOVER);
        hline(0, PAPER_W, y + ROW_H - 1, RULE);
        if (r < recent_n) /* a red dot on the margin: recently used */
            canvas_fill(&A.paper, MARGIN_X - 1, y + 9, 3, 3, RED);
        blit_emoji(A.results[r], 5, y + 2);
        int w = PAPER_W - TEXT_X - 4;
        if (*e->name) {
            font_draw(&A.paper, TEXT_X, y, e->name, INK, w);
            font_draw(&A.paper, TEXT_X, y + 10, e->name_en, FADED, w);
        } else {
            font_draw(&A.paper, TEXT_X, y, e->name_en, INK, w);
            if (*e->codes) {
                char code[64];
                size_t n = strcspn(e->codes, "|");
                if (n > sizeof code - 3)
                    n = sizeof code - 3;
                code[0] = ':';
                memcpy(code + 1, e->codes, n);
                code[n + 1] = ':';
                code[n + 2] = 0;
                font_draw(&A.paper, TEXT_X, y + 10, code, FADED, w);
            }
        }
    }
}

static void setting_value(int item, char *out, size_t cap)
{
    switch (item) {
    case SET_LANG: {
        int i = lang_index();
        const char *code, *name;
        if (i < 0) {
            /* "auto: Русский" */
            const char *env = data_lang_from_env();
            const char *autoname = "English";
            for (int k = 0; k < data_lang_count(); k++) {
                data_lang_at(k, &code, &name);
                if (!strcmp(code, env))
                    autoname = name;
            }
            snprintf(out, cap, "< %s: %s >", A.str->lang_auto, autoname);
        } else {
            data_lang_at(i, &code, &name);
            snprintf(out, cap, "< %s >", name);
        }
        break;
    }
    case SET_RECENT:
        snprintf(out, cap, "< %s >", A.cfg.recent_enabled ? A.str->yes : A.str->no);
        break;
    case SET_RECENT_MAX:
        snprintf(out, cap, "< %d >", A.cfg.recent_max);
        break;
    case SET_CLEAR:
        snprintf(out, cap, "%s (%d)", A.str->clear_hint, A.n_recent);
        break;
    }
}

static void draw_settings_rows(int y_off)
{
    const char *labels[SET_COUNT] = {A.str->lang, A.str->recent, A.str->recent_max, A.str->clear};
    for (int r = 0; r < SET_COUNT; r++) {
        int y = LIST_Y + y_off + r * ROW_H;
        if (r == A.set_sel)
            marker(y, ROW_H, 900 + r);
        else if (r == A.hover)
            canvas_fill(&A.paper, TEXT_X - 3, y + 1, PAPER_W - TEXT_X, ROW_H - 2, HOVER);
        hline(0, PAPER_W, y + ROW_H - 1, RULE);
        char num[12];
        snprintf(num, sizeof num, "%d", r + 1);
        font_draw(&A.paper, 10, y + 5, num, RED, 0);
        char value[96];
        setting_value(r, value, sizeof value);
        font_draw(&A.paper, TEXT_X, y, labels[r], INK, PAPER_W - TEXT_X - 4);
        font_draw(&A.paper, TEXT_X, y + 10, value, RED, PAPER_W - TEXT_X - 4);
    }
}

static void draw_mode_rows(enum mode m, int y_off)
{
    if (m == MODE_LIST)
        draw_list_rows(y_off);
    else
        draw_settings_rows(y_off);
}

static void draw_paper(void)
{
    struct canvas *c = &A.paper;
    int scroll = (int)lroundf(A.scroll);
    canvas_noclip(c);

    /* while paging, the list area is wound by a whole page */
    float page_t = A.paging ? clampf((float)((A.now - A.page_start) / T_PAGE), 0, 1) : 1;
    float pe = ease_out(page_t);
    int page_shift = (int)lroundf(pe * LIST_H);
    enum mode title_mode = page_t < 0.5f ? A.page_from : A.mode;
    if (!A.paging)
        title_mode = A.mode;

    draw_background(0, LIST_Y, 0);
    draw_background(LIST_Y, LIST_Y + LIST_H, 1000 + scroll + (A.paging ? page_shift : 0));
    draw_background(LIST_Y + LIST_H, PAPER_H, 0);

    /* margin line through the whole sheet */
    for (int y = 0; y < PAPER_H; y++)
        canvas_put(c, MARGIN_X, y, RED_SOFT);

    /* title */
    const char *title = title_mode == MODE_LIST ? A.str->title : A.str->settings;
    font_draw_scaled(c, 6, TITLE_Y, title, RED, 0, 2);
    char lang[16];
    snprintf(lang, sizeof lang, "%s", data_lang());
    for (char *p = lang; *p; p++)
        if (*p >= 'a' && *p <= 'z')
            *p = (char)(*p - 32);
    font_draw(c, PAPER_W - 6 - font_width(lang), TITLE_Y + 6, lang, FADED, 0);

    /* search line */
    if (title_mode == MODE_LIST) {
        font_draw(c, 6, SEARCH_Y, ">", RED, 0);
        int max_w = PAPER_W - TEXT_X - 10;
        const char *shown = A.query;
        while (font_width(shown) > max_w) /* long query: show its end */
            utf8_next(&shown);
        int w = 0;
        if (A.qlen)
            w = font_draw(c, TEXT_X, SEARCH_Y, shown, INK, 0);
        else
            font_draw(c, TEXT_X + FONT_ADVANCE + 2, SEARCH_Y, A.str->placeholder, FADED, 0);
        bool blink = fmod(A.now - A.last_type, 1.0) < 0.6;
        if (blink)
            canvas_fill(c, TEXT_X + w, SEARCH_Y + FONT_TOP - 1, FONT_W, 9, INK);
    } else {
        font_draw(c, 6, SEARCH_Y, "~", RED, 0);
    }
    hline(2, PAPER_W - 2, RULE_Y, RED);
    hline(2, PAPER_W - 2, RULE_Y + 2, RED);

    /* the list (or settings), wound by a page while switching */
    canvas_clip(c, 0, LIST_Y, PAPER_W, LIST_H);
    if (A.paging && page_t < 1) {
        draw_mode_rows(A.page_from, -page_shift);
        draw_mode_rows(A.mode, LIST_H - page_shift);
    } else {
        draw_mode_rows(A.mode, 0);
    }
    canvas_noclip(c);

    /* the rolls cast a little shade on the paper next to them */
    for (int i = 0; i < 4; i++) {
        uint32_t sh = RGBA(90, 70, 40, 60 - i * 14);
        hline(0, PAPER_W, ROLL_OVERLAP + i, sh);
        hline(0, PAPER_W, PAPER_H - 1 - ROLL_OVERLAP - i, sh);
    }

    /* footer */
    hline(2, PAPER_W - 2, FOOT_RULE_Y, FADED);
    font_draw(c, 6, FOOT_Y, A.mode == MODE_LIST ? A.str->hint_list : A.str->hint_settings,
              FADED, 0);
    if (A.mode == MODE_LIST && A.n_results) {
        char pos[32];
        snprintf(pos, sizeof pos, "%d/%d", A.sel + 1, A.n_results);
        font_draw(c, PAPER_W - 6 - font_width(pos), FOOT_Y, pos, FADED, 0);
    }
}

/* ───────────── frame ───────────── */

bool app_frame(double now, int buf_w, int buf_h, unsigned target)
{
    A.now = now;
    if (!A.started) {
        A.started = true;
        A.start = A.last_frame = A.last_type = now;
    }
    float dt = (float)(now - A.last_frame);
    A.last_frame = now;
    if (dt > 0.1f)
        dt = 0.1f;

    if (A.done)
        return false;
    if (A.paging && now - A.page_start >= T_PAGE)
        A.paging = false;

    /* smooth scrolling that lands exactly on whole pixels */
    float k = 1 - expf(-dt * 16);
    A.scroll += (A.scroll_target - A.scroll) * k;
    if (fabsf(A.scroll_target - A.scroll) < 0.5f)
        A.scroll = A.scroll_target;

    /* the scroll turns a little towards the mouse, and back when it rests */
    float ty = 0, tx = 0;
    if (A.mouse_in && now - A.last_mouse < 1.5) {
        ty = clampf((A.mx - WIN_W / 2.0f) / (WIN_W / 2.0f), -1, 1) * 0.12f;
        tx = clampf((A.my - WIN_H / 2.0f) / (WIN_H / 2.0f), -1, 1) * 0.07f;
    }
    float kt = 1 - expf(-dt * 6);
    A.tilt_x += (tx - A.tilt_x) * kt;
    A.tilt_y += (ty - A.tilt_y) * kt;
    if (fabsf(A.tilt_x) < 0.0004f && tx == 0)
        A.tilt_x = 0;
    if (fabsf(A.tilt_y) < 0.0004f && ty == 0)
        A.tilt_y = 0;

    float open = ease_out(clampf((float)((now - A.start) / T_OPEN), 0, 1));
    float glitch = 1 - open;
    if (A.closing) {
        float t = clampf((float)((now - A.close_start) / T_CLOSE), 0, 1);
        open *= 1 - t * t;
        glitch = t;
        if (t >= 1)
            A.done = true;
    }
    if (A.paging)
        glitch = fmaxf(glitch, 0.6f * (1 - (float)((now - A.page_start) / T_PAGE)));

    float page = A.paging ? ease_out(clampf((float)((now - A.page_start) / T_PAGE), 0, 1)) : 0;
    A.scene = (struct scene_state){
        .open = open,
        .scroll = A.scroll + (A.paging ? page * LIST_H : 0) + (A.mode == MODE_SETTINGS) * 0.0f,
        .tilt_x = A.tilt_x,
        .tilt_y = A.tilt_y,
        .time = (float)(now - A.start),
        .glitch = glitch,
    };
    if (A.mouse_in)
        locate_mouse();
    bool over = A.where == ON_TOP_ROLL || A.where == ON_BOTTOM_ROLL || A.hover >= 0;
    if (!A.dry_run)
        plat_set_cursor(A.dragging ? CURSOR_GRAB : over ? CURSOR_POINTER : CURSOR_DEFAULT);

    draw_paper();
    scene_set_paper(&A.paper);
    scene_draw(&A.scene, buf_w, buf_h, target);
    return !A.done;
}

bool app_picked(void) { return A.picked; }

void app_show_settings(void)
{
    A.mode = MODE_SETTINGS;
    A.scroll = A.scroll_target = 0;
}

bool app_init(const char *lang_override, bool dry_run)
{
    A.dry_run = dry_run;
    A.hover = -1;
    config_load(&A.cfg);
    if (lang_override)
        snprintf(A.cfg.language, sizeof A.cfg.language, "%s", lang_override);
    if (!canvas_init(&A.paper, PAPER_W, PAPER_H))
        return false;
    A.results = malloc(sizeof(int) * (size_t)data_count());
    if (!A.results)
        return false;
    A.n_recent = dry_run ? 0 : recent_load(A.recent, RECENT_LIMIT);
    make_background();
    apply_language();
    return scene_init();
}
