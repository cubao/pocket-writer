// Assemble the same immutable blobs in the host and X4 read-only sections.
#ifndef PINYIN_FILE
#define PINYIN_FILE "assets/pinyin.bin"
#define FONT_FILE "assets/font.bin"
#define WEB_FILE "web/index.html"
#endif
#ifdef __APPLE__
.section __TEXT,__const
#define SYM(x) _##x
#else
.section .rodata.writer,"a",@progbits
#define SYM(x) x
#endif
.balign 4
.globl SYM(writer_pinyin)
SYM(writer_pinyin):
.incbin PINYIN_FILE
.globl SYM(writer_pinyin_end)
SYM(writer_pinyin_end):
.balign 4
.globl SYM(writer_font)
SYM(writer_font):
.incbin FONT_FILE
.globl SYM(writer_font_end)
SYM(writer_font_end):
.balign 4
.globl SYM(writer_web)
SYM(writer_web):
.incbin WEB_FILE
.globl SYM(writer_web_end)
SYM(writer_web_end):
#if FREEINK_DEVICE_X4
// CrossPoint's SD picker scans the image segments for its board class.
// Keep this in the same retained section but outside the web page's bounds.
.asciz "CROSSPOINT-BOARD-V1:x4;"
#endif
#if defined(__linux__)
.section .note.GNU-stack,"",@progbits
#endif
