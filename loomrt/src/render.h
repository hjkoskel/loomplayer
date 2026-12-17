/* loomrt - frame composition (pure C, 8-bit EGA indices). GPLv2+. */
#ifndef LOOMRT_RENDER_H
#define LOOMRT_RENDER_H

#include <stdint.h>

#define LAYER_TRANSPARENT 0xFF

/* 320x200 layers in screen coordinates; LAYER_TRANSPARENT = see-through */
uint8_t *render_text_layer(void);    /* talk text (_textSurface) */
uint8_t *render_screen_layer(void);  /* drawString / drawBox / verbs drawn into the virtual screens */

void render_init(void);
void render_room_changed(void);           /* new room loaded: rebuild canvas */
void render_handle_drawing(void);         /* scummLoop_handleDrawing */
void render_clear_text(void);             /* restoreCharsetBg */
void render_clear_main_screen_layer(void);
void render_draw_box(int x, int y, int x2, int y2, int color);
void render_draw_verb_image(int x, int y, const uint8_t *img, int size, int widthStrips, int height);
void render_clear_rect(int x1, int y1, int x2, int y2);
void render_fill_rows(int y0, int y1, int color); /* rows y0..y1-1 of the screen layer */
/* compose the visible 320x200 frame (EGA indices) */
void render_compose(uint8_t *out);
/* RGB shown for colour index idx: the EGA colour of its shadow palette entry (ScummVM's
 * _shadowPalRemap for v3 EGA: roomOps SO_ROOM_PALETTE remaps what a colour index displays as;
 * the end credits fade their text in this way) */
const uint8_t *display_rgb(uint8_t idx);
/* the v3 pause / restart banner, drawn over a composed frame */
void render_banner(uint8_t *out, const uint8_t *msg, int color, int cut);
/* actors: cleared each frame, drawn by processActors in y order */
void render_begin_actors(void);
void render_draw_actor(void *actor);

#endif
