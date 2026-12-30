#ifndef POTOK_H
#define POTOK_H
/* x86 LE. A frame is a header followed by n records. */
typedef unsigned short Word;
typedef signed short Coord;
typedef struct { Word tag,seq,n,sky; } Header;
typedef struct { Word op,id; Coord a,b,c; Word color; } Record;
typedef struct { Header h; Record r[1024]; } Frame;
typedef char check_layout[sizeof(Header)==8 && sizeof(Record)==12 && sizeof(Frame)==12296 ? 1:-1];
enum { RESET=1, POINT, FACE, ERASE, CAMERA, MASK };
#define WIDTH 320
#define HEIGHT 240
#define PIXELS (WIDTH*HEIGHT)
#define SIZE(f) (8u+12u*(f)->h.n)
#define MAGIC 0x3150
#endif
