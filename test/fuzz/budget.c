/* budget.c - Keep gifsicle's runs within the fuzzing budget.
   This file is part of gifsicle's fuzzing harness. See README.md.

   Command lines can legitimately ask for enormous outputs, such as
   `--resize 60000x60000`, or `--logical-screen 65535x65535 -O2`, whose
   optimizer allocates screen-sized buffers. Running such commands only
   measures the machine's memory and patience, and fuzzing services report
   them as out-of-memory or timeout bugs. The targets check their input
   GIFs against the budget before running (fuzz_within_budget), but the
   command line can grow the screen and the images in many ways.

   So gifsicle.c, compiled with GIFSICLE_FUZZ_HOOK_CALLS (see inprocess.h),
   calls these wrappers instead of the operations whose cost grows with the
   screen size or the number of pixels. A wrapper whose operation would
   exceed the budget skips it and sets fuzz_over_budget, and runner.c
   ignores the run. Wrappers of operations that use the screen size first
   call Gif_CalculateScreenSize(gfs, 0), as those operations do, so a run
   within the budget behaves exactly as it would otherwise.

   A command can run an operation many times: once per input in batch mode
   (and it can name an input repeatedly), or once per frame in explode
   mode. So the budget covers a run's total work of each kind. */

#include <config.h>
#include "runner.h"
#include "gifsicle.h"
#include <string.h>

int fuzz_over_budget;

/* The run's work so far, in pixels, by kind. */
enum { work_unoptimize, work_resize_from, work_resize_to, work_optimize,
       work_colormap, nwork };
static unsigned long long work[nwork];

void fuzz_budget_reset(void) {
    memset(work, 0, sizeof(work));
    fuzz_over_budget = 0;
}

/* Return 1 if a gfs->nimages-frame stream with a w x h screen is too
   expensive to resize, optimize, or unoptimize, given the run's earlier
   work of that `kind`. Unoptimizing makes every frame screen-sized, and
   the optimizer and the resizer do work proportional to the screen size
   for every frame. */
static int over_budget(int kind, const Gif_Stream* gfs,
                       unsigned long w, unsigned long h) {
    unsigned long long px = (unsigned long long) w * h;
    if (px > FUZZ_MAX_FRAME_PIXELS
        || (work[kind] += px * (unsigned) gfs->nimages) > FUZZ_MAX_SCREEN_WORK) {
        fuzz_over_budget = 1;
        return 1;
    }
    return 0;
}

int gifsicle_fuzz_resize_stream(Gif_Stream* gfs, double new_width, double new_height,
                                int flags, int method, int scale_colors,
                                int nthreads) {
    int w, h, nw, nh;
    Gif_CalculateScreenSize(gfs, 0);
    nw = w = gfs->screen_width;
    nh = h = gfs->screen_height;
    /* the resizer has screen-sized buffers for both the input and the
       output; resize_stream reports results too large for a GIF itself.
       The box method's work per frame is the larger width times the larger
       height, which matters when it shrinks one dimension and grows the
       other. With --resize-colors, the resizer can look up the color of
       every output pixel several times, so count that as more pixels. */
    if (gfs->nimages > 0 && w > 0 && h > 0) {
        if (over_budget(work_resize_from, gfs, w, h))
            return -1;
        if (resize_dimensions(&nw, &nh, new_width, new_height, flags) == 0) {
            unsigned long work_h;
            if (method == SCALE_METHOD_BOX) {
                nw = nw > w ? nw : w;
                nh = nh > h ? nh : h;
            }
            work_h = (unsigned long) nh * (scale_colors > 0 ? 4 : 1);
            if (over_budget(work_resize_to, gfs, nw, work_h))
                return -1;
        }
    }
    return resize_stream(gfs, new_width, new_height, flags, method,
                         scale_colors, nthreads);
}

void gifsicle_fuzz_optimize_fragments(Gif_Stream* gfs, const Gt_OutputData* od,
                                      int huge_stream) {
    Gif_CalculateScreenSize(gfs, 0);
    if (!over_budget(work_optimize, gfs, gfs->screen_width, gfs->screen_height))
        optimize_fragments(gfs, od, huge_stream);
}

int gifsicle_fuzz_full_unoptimize(Gif_Stream* gfs, int flags) {
    Gif_CalculateScreenSize(gfs, 0);
    if (over_budget(work_unoptimize, gfs, gfs->screen_width, gfs->screen_height))
        return 1;
    return Gif_FullUnoptimize(gfs, flags);
}

/* Mapping to a new colormap, especially with dithering, costs time for every
   image pixel. Unoptimizing and frame selection can multiply the input's
   pixels. Error-diffusion dithering searches the new colormap for every
   pixel, and a search far from every color (easy with --gamma=oklab) can
   visit most of the colormap, so count those pixels as more. */
void gifsicle_fuzz_colormap_stream(Gif_Stream* gfs, Gif_Colormap* new_cm,
                                   Gt_OutputData* od, int allow_shrink) {
    unsigned long long px = 0;
    int i;
    for (i = 0; i < gfs->nimages; ++i)
        px += (unsigned long long) gfs->images[i]->width * gfs->images[i]->height;
    if (od->dither_type == dither_default
        || od->dither_type == dither_floyd_steinberg
        || od->dither_type == dither_atkinson)
        px *= 8;
    if ((work[work_colormap] += px) > FUZZ_MAX_TOTAL_PIXELS)
        fuzz_over_budget = 1;
    else
        colormap_stream(gfs, new_cm, od, allow_shrink);
}
