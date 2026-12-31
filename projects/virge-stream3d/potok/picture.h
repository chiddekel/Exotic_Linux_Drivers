/* SPDX-License-Identifier: GPL-2.0-or-later
 * A state that is one form: a finished picture of numbers and the colours of these numbers. For
 * programs whose links nobody knows. It replaces the whole state in one transition, so it gains
 * nothing from the 3D engine. Only the ViRGE runs it; without one, potok_picture_open() fails and
 * the program shows its picture as before. */
#ifndef POTOK_PICTURE_H
#define POTOK_PICTURE_H

struct potok_picture;
/* Writes the numbers of line y to `to`. */
typedef void (*potok_line)(void *of, unsigned y, unsigned char *to);

/* Up to 640x480, the width a multiple of 8. Quiet if there is no executor. */
struct potok_picture *potok_picture_open(int width, int height);
void potok_picture_close(struct potok_picture *p);
/* 6 bits each; used with the next picture. */
void potok_picture_colours(struct potok_picture *p, const unsigned char rgb[256][3]);
int potok_picture_commit(struct potok_picture *p, potok_line line, void *of);
#endif
