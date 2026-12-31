/* SPDX-License-Identifier: MIT
 * Scenes that a program describes by their changes (the .PTK protocol of Potok 0.6), turned
 * into links of Potok. A frame is a header and 1 to 1024 records of 12 bytes, all
 * little endian. The receiver keeps points, faces and camera; a frame only says what is new.
 *
 *	struct ptk *p = ptk_open();
 *	while ((n = read a frame))
 *		if (ptk_frame(p, frame, n) || potok_begin(to) || ptk_draw(p, to) || potok_commit(to))
 *			break;
 *	ptk_close(p);
 *
 * There is no depth buffer. The faces are kept in a tree of planes, which gives the right order
 * from every camera, also for faces that cut each other. It is built again only when a point or
 * a face changes: a frame that moves the camera or changes colours needs no sorting.
 * Faces that cut each other cost triangles: a scene with 512 faces fits into a
 * frame of the ViRGE (256 KiB), but not one with more than about 25 large faces that all cut each
 * other. potok_commit() tells about it. */
#ifndef PTK_H
#define PTK_H
#include "../potok/potok.h"

#define PTK_MAGIC 0x3150
#define PTK_POINTS 256
#define PTK_FACES 512
#define PTK_RECORDS 1024
#define PTK_NEAR 32

enum { PTK_RESET = 1, PTK_POINT, PTK_FACE, PTK_ERASE, PTK_CAMERA, PTK_MASK };

struct ptk_header { unsigned short magic, sequence, records, sky; };	/* sky: RGB565 */
struct ptk_record { unsigned short op, id; short a, b, c; unsigned short color; };
#define PTK_BYTES(records) (sizeof(struct ptk_header) + (records) * sizeof(struct ptk_record))

struct ptk_stats { unsigned faces, pieces, builds; };	/* pieces: triangles after cutting */

struct ptk;
struct ptk *ptk_open(void);
void ptk_close(struct ptk *p);
/* -1: the frame is damaged or out of sequence. The scene stays as it was; send a RESET. */
int ptk_frame(struct ptk *p, const void *frame, unsigned bytes);
int ptk_draw(struct ptk *p, struct potok *to);	/* between potok_begin() and potok_commit() */
void ptk_stats(const struct ptk *p, struct ptk_stats *out);
#endif
