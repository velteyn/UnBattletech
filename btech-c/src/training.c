/* BattleTech CHI C recreation - Training Center written quiz.
 * See training.h for the original routine map and the verified data. */
#include "training.h"

#include "assets.h"
#include "loop.h"    /* rng_draw_from: the shared 207F:0BC0 game roller */
#include "render.h"
#include "scene.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

/* --- DS-relative data of fn1467_08A8 (UNBTECH.exe, DS + 0x3A1B0) --- */

const char training_quiz_intro[] =
    "Before you can go on a training mission, you will have to pass the "
    "written quiz.  Hopefully, you have studied your books.";
const char training_quiz_question[] = "Identify this 'Mech part:";
const char training_quiz_fail[] =
    "That was miserable.  Study up before coming back here again.";

/* DS:0x4DE2 far-pointer order; each pointer is 36DB:xxxx in the link image,
 * relocated to DS:0x426E.. at runtime (0x36DB + 0x17D = DS 0x3858). */
const char *const training_quiz_answers[TRAINING_QUIZ_ANSWERS] = {
    "Intercooler",      "Hip Unit",         "Foot Unit",
    "Weather Seal",     "Foot Casting",     "Foot Actuator",
    "Shoulder Joint",   "Leg Mainshaft",    "Balance Strut",
    "Armor Plating",    "Elbow Actuator",   "Myomer Bundle",
    "Antennae Mount",   "Collective Strut", "Stabilizer",
    "Torso Mainframe",  "Jump Jet Intake",  "Heat Sink",
    "Gyro Housing",     "Venting"
};

/* DS:0x28C4 / DS:0x28D8: silhouette anchor per mech part (word arrays). */
const u16 training_quiz_part_x[TRAINING_QUIZ_PARTS] =
    { 151, 230, 240, 221, 239, 248, 213, 217, 193, 157 };
const u16 training_quiz_part_y[TRAINING_QUIZ_PARTS] =
    { 186, 189, 168, 120, 88, 55, 69, 26, 38, 95 };

/* DS:0x28EC: correct answer-menu row per mech part. */
const u8 training_quiz_correct[TRAINING_QUIZ_PARTS] =
    { 2, 4, 5, 7, 8, 10, 18, 15, 0, 16 };

/* Decoded BTSTATS.CMP background (320x200 chunky). The original keeps it in
 * the render segment (246C:244B nibbles, expanded to A800/A000 on EGA); the
 * chunky model keeps one background copy and blits it on every question.
 * Module-static like the other HARNESS buffers: one quiz at a time. */
static u8 s_quiz_bg[SCREEN_N];

/* --- 1F3D primitives on the chunky framebuffer --- */

/* Inclusive clipped span fill; adapter-2 05D0/03EB equivalent. */
static void fb_span(int x1, int x2, int y, u8 color)
{
    int x;
    if (y < 0 || y >= SCREEN_H)
        return;
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (x1 < 0) x1 = 0;
    if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
    for (x = x1; x <= x2; x++)
        g_fb[(size_t)y * SCREEN_W + (size_t)x] = color;
}

/* 1F3D:031C filled rectangle outline primitive: normalize the corners,
 * clamp to the 320x200 screen, then draw a horizontal line when y1 == y2 or
 * a vertical line when x1 == x2 (any other rectangle is a no-op, exactly the
 * 03E7 exit). */
static void fb_rect_outline(int x1, int y1, int x2, int y2, u8 color)
{
    int t, y;
    if (x1 > x2) { t = x1; x1 = x2; x2 = t; }
    if (y1 > y2) { t = y1; y1 = y2; y2 = t; }
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 < 0) x2 = 0;
    if (y2 < 0) y2 = 0;
    if (x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
    if (x2 > SCREEN_W - 1) x2 = SCREEN_W - 1;
    if (y1 > SCREEN_H - 1) y1 = SCREEN_H - 1;
    if (y2 > SCREEN_H - 1) y2 = SCREEN_H - 1;
    if (x1 == x2) {
        for (y = y1; y <= y2; y++)
            fb_span(x1, x1, y, color);
    } else if (y1 == y2) {
        fb_span(x1, x2, y1, color);
    }
}

/* 1F3D:01FB filled rectangle (adapter-2 path: one horizontal line per row
 * from y1 to y2 inclusive). */
static void fb_rect_fill(int x1, int y1, int x2, int y2, u8 color)
{
    int y;
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    for (y = y1; y <= y2; y++)
        fb_span(x1, x2, y, color);
}

/* One 16x16 mech-part silhouette: the four 1F3D:031C edges (8x8 square) and
 * the 1F3D:01FB mask strip back to the x=0x80 divider, fg 15. */
static void draw_part(int part)
{
    int x = (int)training_quiz_part_x[part] - 3;
    int y = (int)training_quiz_part_y[part] - 3;

    fb_rect_outline(x, y, x + 8, y, 15u);         /* top    */
    fb_rect_outline(x, y + 8, x + 8, y + 8, 15u); /* bottom */
    fb_rect_outline(x, y, x, y + 8, 15u);         /* left   */
    fb_rect_outline(x + 8, y, x + 8, y + 8, 15u); /* right  */
    fb_rect_fill(0x80, y + 2, x, y + 6, 15u);     /* mask   */
}

/* Load/decode BTSTATS.CMP through the verified 063B/049D chain
 * (render_icn_load) and unpack the nibbles into the chunky background.
 * Missing/invalid data is loud and falls back to black. */
static int load_stats_background(void)
{
    static u8 raw[0x8000];
    u8 nib[ASSET_FULL];
    size_t len = 0;

    memset(s_quiz_bg, 0, sizeof s_quiz_bg);
    if (!world_read_file("original/cmp/BTSTATS.CMP", raw, sizeof raw, &len)) {
        fprintf(stderr, "training: BTSTATS.CMP not found; quiz background "
                "is black (pass --workdir?)\n");
        return 0;
    }
    if (!render_icn_load(raw, len, nib)) {
        fprintf(stderr, "training: BTSTATS.CMP failed the 063B/049D decode; "
                "quiz background is black\n");
        return 0;
    }
    scene_unpack(nib, s_quiz_bg);
    return 1;
}

/* Redraw the full background (1467:0A95 -> 1F3D:0086(246C:244B,0,0,40,200)). */
static void redraw_background(const TrainingQuiz *q)
{
    memcpy(g_fb, s_quiz_bg, sizeof s_quiz_bg);
    /* 1467:0A9F: 1F3D:031C(0x80,0,0x80,0xC0, colour) with
     * colour = [4FBA] < 1 ? 10 : 9 (cmp/sbb/neg/add 9). */
    fb_rect_outline(0x80, 0, 0x80, 0xC0,
                    (q->gs != NULL && q->gs->w4FBA == 0u) ? 10u : 9u);
}

void training_quiz_init(TrainingQuiz *q)
{
    if (!q)
        return;
    memset(q, 0, sizeof *q);
    q->phase = TRAINING_QUIZ_IDLE;
    q->current_pick = -1;
}

/* Presentation/mode calls in the original that are HARNESS UI here and not
 * modelled: 0800:28CC(1) (called by the quiz and by the BLD loader gate),
 * 207F:00D1, the [4594] already-loaded flag around the 063B load, the
 * adapter-2 207F:0260 expansion into A800 (the chunky background is the
 * equivalent image), 207F:1FBE and 0800:4CAC(1). */
int training_quiz_begin(TrainingQuiz *q, GameState *gs, BldState *bs,
                        int cracked)
{
    if (!q || !gs || !bs)
        return 0;
    training_quiz_init(q);
    q->gs = gs;
    q->bs = bs;
    q->cracked = cracked ? 1 : 0;

    (void)load_stats_background();   /* loud fallback, never fatal */
    redraw_background(q);

    text_descriptors_defaults(&q->table);
    memset(&q->window, 0, sizeof q->window);
    /* The 0x25 record is shared live memory in the original; seed the
     * static copy from the BldState mirror (default 0). */
    (void)text_menu_set_selection(&q->table, TRAINING_QUIZ_MENU_ID,
                                  bs->menu_sel[TRAINING_QUIZ_MENU_ID]);
    /* 1467:0935: 1E56:0281(6); 0388; 1E56:0004(0); 1CD3:17EA(DS:27F2). */
    (void)text_window_select(&q->table, &q->window, 6u);
    text_window_clear(&q->window);
    (void)text_frame_draw(&q->table, &q->window, 0u);
    (void)text_03f5_len(&q->window, (const u8 *)training_quiz_intro,
                        sizeof training_quiz_intro - 1u);
    q->phase = TRAINING_QUIZ_INTRO_DELAY;
    q->delay = TRAINING_QUIZ_DELAY_FRAMES;
    return 1;
}

void training_quiz_tick(TrainingQuiz *q)
{
    if (!q || q->phase != TRAINING_QUIZ_INTRO_DELAY)
        return;
    if (q->delay > 0)
        q->delay--;
    if (q->delay == 0)
        q->phase = TRAINING_QUIZ_INTRO_KEY;
}

int training_quiz_running(const TrainingQuiz *q)
{
    if (!q)
        return 0;
    return q->phase == TRAINING_QUIZ_INTRO_DELAY ||
           q->phase == TRAINING_QUIZ_INTRO_KEY ||
           q->phase == TRAINING_QUIZ_QUESTION ||
           q->phase == TRAINING_QUIZ_FAIL_MESSAGE;
}

int training_quiz_result(const TrainingQuiz *q)
{
    if (!q)
        return 0;
    if (q->phase == TRAINING_QUIZ_PASSED)
        return 1;
    if (q->phase == TRAINING_QUIZ_FAILED)
        return -1;
    return 0;
}

int training_quiz_pick(const TrainingQuiz *q, int i)
{
    if (!q || i < 0 || i >= TRAINING_QUIZ_QUESTIONS)
        return -1;
    if (i < q->question)
        return (int)q->picks[i];
    if (i == q->question && q->current_pick >= 0)
        return (int)q->picks[i];
    return -1;
}

int training_quiz_answer_for(int part)
{
    if (part < 0 || part >= TRAINING_QUIZ_PARTS)
        return -1;
    return (int)training_quiz_correct[part];
}

/* Draw the question screen and arm menu 0x25 (1467:0A81..0AE9, 0B20..).
 * The 20 answer names are printed at column 0, row i+4, fg 15, bg 0 through
 * the direct 1F3D:00D5 path; the part pick is RNG % 10, redrawn while it
 * duplicates an earlier question. */
static void start_question(TrainingQuiz *q, int redraw_bg)
{
    unsigned i;
    int dup;

    if (redraw_bg)
        redraw_background(q);   /* 1F3D:0086 full screen */

    /* 1467:0AC9: 1E56:0281(8); 0388; 1E56:03F5(DS:286C). */
    (void)text_window_select(&q->table, &q->window, 8u);
    text_window_clear(&q->window);
    (void)text_03f5_len(&q->window, (const u8 *)training_quiz_question,
                        sizeof training_quiz_question - 1u);

    /* 1467:0AE9: 20 direct 00D5 draws. */
    for (i = 0; i < TRAINING_QUIZ_ANSWERS; i++) {
        const char *s = training_quiz_answers[i];
        (void)font_draw_00d5(0u, (u16)(i + 4u), 0x0Fu, 0x00u,
                             (const u8 *)s, strlen(s));
    }

    /* 1467:0B20: pick = 207F:0BC0() % 10, redraw on a duplicate. */
    do {
        u16 r = rng_draw_from(q->gs);
        int pick = (int)(r % 10u);
        q->draws++;
        dup = 0;
        for (i = 0; i < (unsigned)q->question; i++)
            if ((int)q->picks[i] == pick)
                dup = 1;
        q->current_pick = pick;
        if (!dup) {
            q->picks[q->question] = (u8)pick;
            break;
        }
    } while (1);

    draw_part(q->current_pick);

    /* 1467:0A4D: menu 0x25 through 1E56:0B5E. */
    q->menu_started = text_menu_begin(&q->table, &q->window,
                                      TRAINING_QUIZ_MENU_ID, &q->menu);
    q->phase = TRAINING_QUIZ_QUESTION;
}

/* 1467:0B3B..0B8F: clear window 8, then on failure select/clear window 6,
 * frame 0, print DS:2886, D320 = 0xFF and wait for a key. */
static void finish_questions(TrainingQuiz *q)
{
    /* 1467:0B3B also calls 207F:1FBE (presentation) and 0800:4CAC(1)
     * (roster summary panel, body OPEN) before the clear; both are
     * HARNESS UI not modelled here. */
    text_window_clear(&q->window);     /* 1E56:0388 (window 8) */
    if (!q->failed) {
        q->phase = TRAINING_QUIZ_PASSED;
        return;
    }
    (void)text_window_select(&q->table, &q->window, 6u);
    text_window_clear(&q->window);
    (void)text_frame_draw(&q->table, &q->window, 0u);
    (void)text_03f5_len(&q->window, (const u8 *)training_quiz_fail,
                        sizeof training_quiz_fail - 1u);
    q->bs->state[0x14] = 0xFFu;         /* D320 */
    q->phase = TRAINING_QUIZ_FAIL_MESSAGE;
}

int training_quiz_key(TrainingQuiz *q, int key)
{
    if (!q)
        return 0;
    switch (q->phase) {
    case TRAINING_QUIZ_INTRO_DELAY:
        return 0;                      /* keys drained during the 50 frames */
    case TRAINING_QUIZ_INTRO_KEY:
        start_question(q, 1);
        return 0;
    case TRAINING_QUIZ_QUESTION: {
        int r;
        if (!q->menu_started)
            return 0;
        r = text_menu_step(&q->table, &q->window, &q->menu, key);
        if (r != 1)
            return 0;
        /* 1467:0A62..0A75: compare the confirmed row with DS:28EC[pick];
         * the pristine binary marks [bp-0x12] = 1 on a mismatch, the
         * cracked one always jumps over that store (EB 05 vs 74 05). */
        q->last_answer = (u8)q->menu.returned;
        q->have_answer = 1;
        q->bs->menu_sel[TRAINING_QUIZ_MENU_ID] = q->menu.returned;
        if ((int)q->menu.returned !=
                (int)training_quiz_correct[q->picks[q->question]] &&
            !q->cracked)
            q->failed = 1;
        q->question++;
        q->current_pick = -1;
        if (q->question >= TRAINING_QUIZ_QUESTIONS) {
            finish_questions(q);
            return training_quiz_result(q);
        }
        start_question(q, 1);
        return 0;
    }
    case TRAINING_QUIZ_FAIL_MESSAGE:
        q->phase = TRAINING_QUIZ_FAILED;
        return -1;
    case TRAINING_QUIZ_PASSED:
        return 1;
    case TRAINING_QUIZ_FAILED:
        return -1;
    default:
        return 0;
    }
}
