/* inprocess.h - Force-included (with -include) into gifsicle sources when
   they are compiled for the in-process fuzz targets. This file is part of
   gifsicle's fuzzing harness.

   gifsicle calls exit() when it runs out of memory, which would end an
   in-process fuzzing run; uses the standard streams, which an in-process
   target must capture; and runs shell commands for --transform-colormap,
   which a fuzzer must never do. Redirect all of these without modifying
   gifsicle's sources. Also watch fopen(), to learn whether a run reads a
   file it wrote. Each target defines the replacements. The system
   headers are included first so that their include guards keep them from
   redefining the streams. */

#ifndef GIFSICLE_FUZZ_INPROCESS_H
#define GIFSICLE_FUZZ_INPROCESS_H
#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif

extern FILE* gifsicle_fuzz_stdin;
extern FILE* gifsicle_fuzz_stdout;
extern FILE* gifsicle_fuzz_stderr;
void gifsicle_fuzz_exit(int status)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((noreturn))
#endif
    ;
FILE* gifsicle_fuzz_popen(const char* command, const char* mode);
FILE* gifsicle_fuzz_fopen(const char* name, const char* mode);

#undef stdin
#define stdin gifsicle_fuzz_stdin
#undef stdout
#define stdout gifsicle_fuzz_stdout
#undef stderr
#define stderr gifsicle_fuzz_stderr
#define exit gifsicle_fuzz_exit
#define popen gifsicle_fuzz_popen
#define fopen gifsicle_fuzz_fopen
#define main gifsicle_cli_main      /* gifsicle.c's; the fuzzer has its own */

/* gifsicle.c is compiled with GIFSICLE_FUZZ_HOOK_CALLS. Its calls to the
   operations whose cost grows with the screen size go to wrappers that keep
   runs within the fuzzing budget (see budget.c). The definitions, in other
   files, keep their names. */
#ifdef GIFSICLE_FUZZ_HOOK_CALLS
#define resize_stream gifsicle_fuzz_resize_stream
#define optimize_fragments gifsicle_fuzz_optimize_fragments
#define Gif_FullUnoptimize gifsicle_fuzz_full_unoptimize
#define colormap_stream gifsicle_fuzz_colormap_stream
#endif

#ifdef __cplusplus
}
#endif
#endif
