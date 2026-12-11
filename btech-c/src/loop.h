/* BattleTech CHI C recreation — the main loop.
 * Faithful mirror of fn0800_0000 (cf. docs/engine/main-loop.md):
 *   while (w0152 == 0): INPUT -> DISPATCH -> TIMER -> ECONOMY -> RENDER -> BLD
 * Ring 0: phases exist and run in order; only input/render present real pixels.
 * Later rings fill each phase with verified logic, gated by T3 differential. */
#ifndef BTECH_LOOP_H
#define BTECH_LOOP_H

void phase_input(void);     /* 1F3D:002F/0259: timer tick or scancode read */
void phase_dispatch(void);  /* 0800:2A2B, key handling, 218F scroll, 051B, SPACE menu */
void phase_timer(void);     /* decrement bD335, bD343/44/45, bD329, bD320/21/22, bD323 */
void phase_economy(void);   /* on bD323 wrap: +15 credits display + stock tickers */
void phase_render(void);    /* 240B page swap, 24C2 NPC anim, 18EF tiles + 06C3 border (if w014A) */
void phase_bld(void);       /* 1CD3_17C6 text/dispatch, 1A13/4DC7 (if w014A==0 || w01A8) */

void loop_run(void);         /* fn0800_0000 proper */

#endif /* BTECH_LOOP_H */
