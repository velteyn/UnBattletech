/* BattleTech CHI C recreation - Training Center written quiz.
 *
 * Original: fn1467_08A8 (1467:08A8), run by the BLD loader fn0FDC_0008
 * before a building is staged when its [bp+6] index == 0 (TRAINING),
 * D320 (D30C[0x14]) == 0 and ([56E8]:3938 | [56EA]:458C) == 0
 * (0FDC:0041..0085).  This file ports the quiz body and keeps the
 * surrounding app entry in loop.c.
 *
 * Verified against reko/segments/UNBTECH_1467.asm fn1467_08A8 and the DS
 * data it reads (file = DS + 0x3A1B0 in UNBTECH.exe):
 *   DS:0x27F2 intro, DS:0x286C question, DS:0x2886 failure,
 *   DS:0x28C4/0x28D8 part silhouette X/Y words,
 *   DS:0x28EC correct menu row per part (10 words),
 *   DS:0x4DE2 20 far pointers -> answer names.
 * The quiz is rendered into the shared chunky g_fb (render.h); the
 * original draws through the adapter-2 planar path (1F3D:031C/01FB/00D5,
 * 207F:0260/245C) which this port models as the same chunky framebuffer
 * used by the rest of the recreation.
 *
 * Cracked working copy: the local UNBTECH.exe carries the one-byte patch
 * at unpacked file 0x104DE (packed 0xD2DE): 0xEB (JMP +5) where pristine
 * 1988 BTECH.EXE has 0x74 (JZ +5) before `mov word [bp-0x12],1`.  With the
 * patch a wrong answer never sets the failure flag.  The default here is
 * PRISTINE semantics; cracked=1 reproduces the patched behavior.
 */
#ifndef BTECH_TRAINING_H
#define BTECH_TRAINING_H

#include "types.h"
#include "state.h"
#include "bld.h"
#include "font.h"

/* fn1467_08A8 shapes: 3 questions, 10 mech parts, 20 answer rows. */
#define TRAINING_QUIZ_QUESTIONS 3
#define TRAINING_QUIZ_PARTS     10
#define TRAINING_QUIZ_ANSWERS   20

/* Menu 0x25 static record (EXE descriptor table file 0x2B9B0, menu record
 * 0x90 + 0x25*16): yoff 4, width 0x10, rows 0x14, selection 0,
 * fg 0x0F, bar colour 0x0E. */
#define TRAINING_QUIZ_MENU_ID 0x25u

/* 1F3D:0006(0x32) retrace count in fn1CD3_17EA (1F3D:086A). */
#define TRAINING_QUIZ_DELAY_FRAMES 50

typedef enum {
    TRAINING_QUIZ_IDLE = 0,
    TRAINING_QUIZ_INTRO_DELAY,  /* 50-frame delay + key drain (1F3D:086A) */
    TRAINING_QUIZ_INTRO_KEY,    /* 1F3D:0259 after the intro text */
    TRAINING_QUIZ_QUESTION,     /* silhouette + menu 0x25 active */
    TRAINING_QUIZ_FAIL_MESSAGE, /* failure text shown; key wait then fail */
    TRAINING_QUIZ_PASSED,       /* returned 0: entry may continue */
    TRAINING_QUIZ_FAILED        /* returned nonzero: entry aborted */
} TrainingQuizPhase;

typedef struct {
    TrainingQuizPhase phase;
    int cracked;              /* model the 0x104DE patched binary */
    int failed;               /* [bp-0x12] failure flag */
    int question;             /* [bp-0x0E] answered question count 0..3 */
    int current_pick;         /* part index of the active question, -1 none */
    u8 picks[TRAINING_QUIZ_QUESTIONS]; /* [bp-0x0C/-0A/-08] */
    unsigned draws;           /* raw 207F:0BC0 draws (pick + dedup redraw) */
    int delay;                /* intro retrace countdown */
    TextWindowTable table;    /* shared 1E56 descriptor records */
    TextWindow window;        /* live 1E56 window words */
    TextMenuState menu;       /* 0B5E session for menu 0x25 */
    int menu_started;
    u8 last_answer;           /* last menu row confirmed */
    int have_answer;
    GameState *gs;            /* not owned: shared 207F:0BC0 roller */
    BldState *bs;             /* not owned: shared D30C block / menu record */
} TrainingQuiz;

/* DS-relative data read by fn1467_08A8 (see the header note). */
extern const char *const training_quiz_answers[TRAINING_QUIZ_ANSWERS];
extern const u16 training_quiz_part_x[TRAINING_QUIZ_PARTS];
extern const u16 training_quiz_part_y[TRAINING_QUIZ_PARTS];
extern const u8 training_quiz_correct[TRAINING_QUIZ_PARTS];
extern const char training_quiz_intro[];
extern const char training_quiz_question[];
extern const char training_quiz_fail[];

/* Zero a quiz and put it in IDLE. */
void training_quiz_init(TrainingQuiz *q);

/* Start the quiz: load/decode BTSTATS.CMP into g_fb (missing data prints a
 * loud warning and leaves a black screen), select/clear window 6, draw
 * frame 0, print the intro and arm the 50-frame delay.  Returns 1 when
 * started, 0 on NULL arguments. */
int training_quiz_begin(TrainingQuiz *q, GameState *gs, BldState *bs,
                        int cracked);

/* Advance the frame-based intro delay (one display retrace per call).
 * The original 1F3D:0006(0x32) waits 50 retraces; keys during the delay are
 * drained (0800:2A2B), so training_quiz_key ignores them until the delay
 * expires. */
void training_quiz_tick(TrainingQuiz *q);

/* Feed one raw key.  Returns 0 while running, 1 when the quiz passed
 * (original AX == 0) and -1 when it failed (original AX != 0, D320 already
 * set to 0xFF).  IDLE/terminal quizzes return their result without
 * consuming the key. */
int training_quiz_key(TrainingQuiz *q, int key);

/* 1 while the quiz still needs frames/keys, 0 at PASSED/FAILED/IDLE. */
int training_quiz_running(const TrainingQuiz *q);

/* 0 while running, 1 passed, -1 failed. */
int training_quiz_result(const TrainingQuiz *q);

/* Part pick of question i (0..2); -1 when not drawn yet. */
int training_quiz_pick(const TrainingQuiz *q, int i);

/* Correct menu row for a part index (DS:0x28EC[pick]). */
int training_quiz_answer_for(int part);

#endif /* BTECH_TRAINING_H */
