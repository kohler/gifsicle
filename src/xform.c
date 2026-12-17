/* xform.c - Image transformation functions for gifsicle.
   Copyright (C) 1997-2026 Eddie Kohler, ekohler@gmail.com
   This file is part of gifsicle.

   Gifsicle is free software. It is distributed under the GNU Public License,
   version 2; you can copy, distribute, or alter it at will, as long
   as this notice is kept intact and this source code is made available. There
   is no warranty, express or implied. */

#include <config.h>
#include "gifsicle.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <limits.h>
#include "kcolor.h"
#if HAVE_UNISTD_H
# include <unistd.h>
#endif
#if HAVE_SYS_TYPES_H && HAVE_SYS_STAT_H
# include <sys/types.h>
# include <sys/stat.h>
#endif
#ifndef M_PI
/* -std=c89 does not define M_PI */
# define M_PI           3.14159265358979323846
#endif


/******
 * color transforms
 **/

Gt_ColorTransform *
append_color_transform(Gt_ColorTransform *list,
                       color_transform_func func, void *data)
{
  Gt_ColorTransform *trav;
  Gt_ColorTransform *xform = Gif_New(Gt_ColorTransform);
  xform->next = 0;
  xform->func = func;
  xform->data = data;

  for (trav = list; trav && trav->next; trav = trav->next)
    ;
  if (trav) {
    trav->next = xform;
    return list;
  }
  return xform;
}

static void delete_color_changes(void *thunk);

/* Delete the transforms in `list` that use `func`, or all transforms if
   `func` is null. Returns the new list. */
Gt_ColorTransform *
delete_color_transforms(Gt_ColorTransform *list, color_transform_func func)
{
  Gt_ColorTransform** pprev = &list;
  while (*pprev) {
    Gt_ColorTransform* cur = *pprev;
    if (!func || cur->func == func) {
        *pprev = cur->next;
        if (cur->func == &color_change_transformer)
            delete_color_changes(cur->data);
        Gif_Delete(cur);
    } else
        pprev = &cur->next;
  }
  return list;
}

void
apply_color_transforms(Gt_ColorTransform *list, Gif_Stream *gfs)
{
  int i;
  Gt_ColorTransform *xform;
  for (xform = list; xform; xform = xform->next) {
    if (gfs->global)
      xform->func(gfs->global, xform->data);
    for (i = 0; i < gfs->nimages; i++)
      if (gfs->images[i]->local)
        xform->func(gfs->images[i]->local, xform->data);
  }
}


typedef struct Gt_ColorChange {
  struct Gt_ColorChange *next;
  Gif_Color old_color;
  Gif_Color new_color;
} Gt_ColorChange;

static void
delete_color_changes(void *thunk)
{
  Gt_ColorChange *change = (Gt_ColorChange *)thunk;
  while (change) {
    Gt_ColorChange *next = change->next;
    Gif_Delete(change);
    change = next;
  }
}

void
color_change_transformer(Gif_Colormap *gfcm, void *thunk)
{
  int i, have;
  Gt_ColorChange *first_change = (Gt_ColorChange *)thunk;
  Gt_ColorChange *change;

  /* change colors named by color */
  for (i = 0; i < gfcm->ncol; i++)
    for (change = first_change; change; change = change->next) {
      if (!change->old_color.haspixel)
        have = GIF_COLOREQ(&gfcm->col[i], &change->old_color);
      else
        have = (change->old_color.pixel == (uint32_t)i);

      if (have) {
        gfcm->col[i] = change->new_color;
        break;                  /* ignore remaining color changes */
      }
    }
}

Gt_ColorTransform *
append_color_change(Gt_ColorTransform *list,
                    Gif_Color old_color, Gif_Color new_color)
{
  Gt_ColorTransform *xform;
  Gt_ColorChange *change = Gif_New(Gt_ColorChange);
  change->old_color = old_color;
  change->new_color = new_color;
  change->next = 0;

  for (xform = list; xform && xform->next; xform = xform->next)
    ;
  if (!xform || xform->func != &color_change_transformer)
    return append_color_transform(list, &color_change_transformer, change);
  else {
    Gt_ColorChange *prev = (Gt_ColorChange *)(xform->data);
    while (prev->next) prev = prev->next;
    prev->next = change;
    return list;
  }
}


void
pipe_color_transformer(Gif_Colormap *gfcm, void *thunk)
{
  int i, status;
  FILE *f;
  Gif_Color *col = gfcm->col;
  Gif_Colormap *new_cm = 0;
  char *command = (char *)thunk;
#ifdef HAVE_MKSTEMP
# ifdef P_tmpdir
  char tmp_file[] = P_tmpdir "/gifsicle.XXXXXX";
# else
  char tmp_file[] = "/tmp/gifsicle.XXXXXX";
# endif
#else
  char *tmp_file = tmpnam(0);
#endif
  char *new_command;
  size_t new_command_sz;

#ifdef HAVE_MKSTEMP
  {
    mode_t old_mode = umask(077);
    int fd = mkstemp(tmp_file);
    umask(old_mode);
    if (fd < 0) {
      error(1, "can%,t create temporary file: %s", strerror(errno));
      return;
    }
    close(fd);
  }
#else
  if (!tmp_file) {
    error(1, "can%,t create temporary file");
    return;
  }
#endif

  new_command_sz = strlen(command) + strlen(tmp_file) + 4;
  new_command = Gif_NewArray(char, new_command_sz);
  snprintf(new_command, new_command_sz, "%s  >%s", command, tmp_file);
  f = popen(new_command, "w");
  Gif_DeleteArray(new_command);
  if (!f) {
    error(1, "can%,t run color transformation command: %s", strerror(errno));
    goto done;
  }

  for (i = 0; i < gfcm->ncol; i++)
    fprintf(f, "%d %d %d\n", col[i].gfc_red, col[i].gfc_green, col[i].gfc_blue);

  errno = 0;
  status = pclose(f);
  if (status < 0) {
      error(1, "color transformation error: %s", strerror(errno));
      goto done;
  } else if (status > 0) {
    error(1, "color transformation command failed");
    goto done;
  }

  f = fopen(tmp_file, "r");
  if (!f || feof(f)) {
    error(1, "color transformation command generated no output", command);
    if (f) fclose(f);
    goto done;
  }
  new_cm = read_colormap_file("<color transformation>", f);
  fclose(f);

  if (new_cm) {
    int nc = new_cm->ncol;
    if (nc < gfcm->ncol)
      warning(1, "too few colors in color transformation results");
    else if (nc > gfcm->ncol) {
      warning(1, "too many colors in color transformation results");
      nc = gfcm->ncol;
    }
    for (i = 0; i < nc; i++)
      col[i] = new_cm->col[i];
  }

 done:
  remove(tmp_file);
  Gif_DeleteColormap(new_cm);
}


void
combine_crop(Gt_Crop* dstcrop, const Gt_Crop* srccrop, const Gif_Image* gfi)
{
    int cl = srccrop->x - gfi->left, cr = cl + srccrop->w,
        ct = srccrop->y - gfi->top, cb = ct + srccrop->h,
        dl = cl > 0 ? cl : 0, dr = cr < gfi->width ? cr : gfi->width,
        dt = ct > 0 ? ct : 0, db = cb < gfi->height ? cb : gfi->height;

    if (dl < dr) {
        dstcrop->x = dl;
        dstcrop->w = dr - dl;
    } else {
        dstcrop->x = (cl <= 0 || srccrop->w <= 0 ? 0 : srccrop->w - 1) + (srccrop->left_offset - gfi->left);
        dstcrop->w = 0;
    }
    if (dt < db) {
        dstcrop->y = dt;
        dstcrop->h = db - dt;
    } else {
        dstcrop->y = (ct <= 0 || srccrop->h <= 0 ? 0 : srccrop->h - 1) + (srccrop->top_offset - gfi->top);
        dstcrop->h = 0;
    }
}


/*****
 * crop image
 **/

void
crop_image(Gif_Image* gfi, Gt_Frame* fr)
{
    Gt_Crop c;
    int j;

    combine_crop(&c, fr->crop, gfi);

    fr->left_offset = fr->crop->left_offset;
    fr->top_offset = fr->crop->top_offset;

    if (c.w > 0 && c.h > 0 && gfi->img) {
        uint8_t** old_img = gfi->img;
        gfi->img = Gif_NewArray(uint8_t *, c.h + 1);
        for (j = 0; j < c.h; j++)
            gfi->img[j] = old_img[c.y + j] + c.x;
        gfi->img[c.h] = 0;
        Gif_DeleteArray(old_img);
        gfi->left += c.x - fr->left_offset;
        gfi->top += c.y - fr->top_offset;
        gfi->width = c.w;
        gfi->height = c.h;
    } else {
        /* The image was cropped out of existence. Keep an empty frame
           (positioned inside the crop by combine_crop) to preserve its
           delay, comments, and extensions. The original frame drew nothing
           visible, so drop its disposal; background disposal of the empty
           frame would erase a visible pixel. */
        gfi->left += c.x - fr->left_offset;
        gfi->top += c.y - fr->top_offset;
        Gif_MakeImageEmpty(gfi);
        gfi->disposal = GIF_DISPOSAL_NONE;
    }
}


/*****
 * flip and rotate
 **/

void
flip_image(Gif_Image* gfi, Gt_Frame *fr, int is_vert)
{
  int x, y;
  int width = gfi->width;
  int height = gfi->height;
  uint8_t **img = gfi->img;

  /* horizontal flips */
  if (!is_vert) {
    uint8_t *buffer = Gif_NewArray(uint8_t, width);
    uint8_t *trav;
    for (y = 0; y < height; y++) {
      memcpy(buffer, img[y], width);
      trav = img[y] + width - 1;
      for (x = 0; x < width; x++)
        *trav-- = buffer[x];
    }
    gfi->left = fr->stream->screen_width - (gfi->left + width);
    if (fr->crop)
        fr->left_offset = fr->stream->screen_width - (fr->left_offset + fr->crop->w);
    Gif_DeleteArray(buffer);
  }

  /* vertical flips */
  if (is_vert) {
    uint8_t **buffer = Gif_NewArray(uint8_t *, height);
    memcpy(buffer, img, height * sizeof(uint8_t *));
    for (y = 0; y < height; y++)
      img[y] = buffer[height - y - 1];
    gfi->top = fr->stream->screen_height - (gfi->top + height);
    if (fr->crop)
        fr->top_offset = fr->stream->screen_height - (fr->top_offset + fr->crop->h);
    Gif_DeleteArray(buffer);
  }
}

void
rotate_image(Gif_Image* gfi, Gt_Frame* fr, int rotation)
{
  int x, y;
  int width = gfi->width;
  int height = gfi->height;
  int ntop, nleft;
  uint8_t **img = gfi->img;
  uint8_t *new_data = Gif_NewArray(uint8_t, (unsigned) width * (unsigned) height);
  uint8_t *trav = new_data;

  /* this function can only rotate by 90 or 270 degrees */
  assert(rotation == 1 || rotation == 3);

  if (rotation == 1) {
    for (x = 0; x < width; x++)
      for (y = height - 1; y >= 0; y--)
        *trav++ = img[y][x];
  } else {
    for (x = width - 1; x >= 0; x--)
      for (y = 0; y < height; y++)
        *trav++ = img[y][x];
  }

  if (rotation == 1) {
    ntop = gfi->left;
    nleft = fr->stream->screen_height - (gfi->top + height);
    if (fr->crop) {
        x = fr->left_offset;
        fr->left_offset = fr->stream->screen_height - (fr->top_offset + fr->crop->h);
        fr->top_offset = x;
    }
  } else {
    ntop = fr->stream->screen_width - (gfi->left + width);
    nleft = gfi->top;
    if (fr->crop) {
        y = fr->top_offset;
        fr->top_offset = fr->stream->screen_width - (fr->left_offset + fr->crop->w);
        fr->left_offset = y;
    }
  }
  /* handle_flip_and_rotate clipped the image to the screen, so ntop and
     nleft are nonnegative unless the screen is empty */
  Gif_ReleaseUncompressedImage(gfi);
  gfi->width = height;
  gfi->height = width;
  gfi->left = nleft > 0 ? nleft : 0;
  gfi->top = ntop > 0 ? ntop : 0;
  Gif_SetUncompressedImage(gfi, new_data, Gif_Free, 0);
}


/*****
 * scale
 **/

/* kcscreen: A frame buffer containing `kacolor`s (one per pixel).
   Kcolors with components < 0 represent transparency. */
typedef struct {
    kacolor* data;      /* data buffer: (x,y) in data[y*width + x] */
    kacolor* scratch;   /* scratch buffer, used for previous disposal */
    unsigned width;     /* screen width */
    unsigned height;    /* screen height */
    kacolor bg;         /* background color */
} kcscreen;

/* initialize `kcs` to an empty state */
static void kcscreen_clear(kcscreen* kcs) {
    kcs->data = kcs->scratch = NULL;
}

/* set every pixel of `kcs` to the background */
static void kcscreen_reset(kcscreen* kcs) {
    unsigned i, sz = kcs->width * kcs->height;
    if (kcs->data)
        for (i = 0; i != sz; ++i)
            kcs->data[i] = kcs->bg;
}

/* initialize `kcs` for stream `gfs`. Screen size is `sw`x`sh`; if either
   component is <= 0, the value of `gfs->screen_*` is taken. */
static void kcscreen_init(kcscreen* kcs, Gif_Stream* gfs, int sw, int sh) {
    assert(!kcs->data && !kcs->scratch);
    kcs->width = sw <= 0 ? gfs->screen_width : sw;
    kcs->height = sh <= 0 ? gfs->screen_height : sh;
    kcs->data = Gif_NewArray(kacolor, kcs->width * kcs->height);
    /* the background is transparent, as in browsers */
    kcs->bg.a[0] = kcs->bg.a[1] = kcs->bg.a[2] = kcs->bg.a[3] = 0;
    kcscreen_reset(kcs);
}

/* free memory associated with `kcs` */
static void kcscreen_cleanup(kcscreen* kcs) {
    Gif_DeleteArray(kcs->data);
    Gif_DeleteArray(kcs->scratch);
}

/* apply image `gfi` to screen `kcs`, using the color array `ks` */
static void kcscreen_apply(kcscreen* kcs, const Gif_Image* gfi,
                           const kcolor* ks) {
    int x, y;
    assert((unsigned) gfi->left + gfi->width <= kcs->width);
    assert((unsigned) gfi->top + gfi->height <= kcs->height);

    if (gfi->disposal == GIF_DISPOSAL_PREVIOUS) {
        if (!kcs->scratch)
            kcs->scratch = Gif_NewArray(kacolor, kcs->width * kcs->height);
        for (y = gfi->top; y != gfi->top + gfi->height; ++y)
            memcpy(&kcs->scratch[y * kcs->width + gfi->left],
                   &kcs->data[y * kcs->width + gfi->left],
                   sizeof(kacolor) * gfi->width);
    }

    for (y = gfi->top; y != gfi->top + gfi->height; ++y) {
        const uint8_t* linein = gfi->img[y - gfi->top];
        kacolor* lineout = &kcs->data[y * kcs->width + gfi->left];
        for (x = 0; x != gfi->width; ++x)
            if (linein[x] != gfi->transparent) {
                lineout[x].k = ks[linein[x]];
                lineout[x].a[3] = KC_MAX;
            }
    }
}

/* dispose of image `gfi`, which was previously applied by kcscreen_apply */
static void kcscreen_dispose(kcscreen* kcs, const Gif_Image* gfi) {
    int x, y;
    assert((unsigned) gfi->left + gfi->width <= kcs->width);
    assert((unsigned) gfi->top + gfi->height <= kcs->height);

    if (gfi->disposal == GIF_DISPOSAL_PREVIOUS) {
        for (y = gfi->top; y != gfi->top + gfi->height; ++y)
            memcpy(&kcs->data[y * kcs->width + gfi->left],
                   &kcs->scratch[y * kcs->width + gfi->left],
                   sizeof(kacolor) * gfi->width);
    } else if (gfi->disposal == GIF_DISPOSAL_BACKGROUND) {
        for (y = gfi->top; y != gfi->top + gfi->height; ++y)
            for (x = gfi->left; x != gfi->left + gfi->width; ++x)
                kcs->data[y * kcs->width + x] = kcs->bg;
    }
}


/* ksscreen: A frame buffer containing `scale_color`s (one per pixel).
   Kcolors with components < 0 represent transparency. */
typedef struct {
    scale_color* data;      /* data buffer: (x,y) in data[y*width + x] */
    scale_color* scratch;   /* scratch buffer, used for previous disposal */
    unsigned width;         /* screen width */
    unsigned height;        /* screen height */
    scale_color bg;         /* background color */
} ksscreen;

/* initialize `kss` to an empty state */
static void ksscreen_clear(ksscreen* kss) {
    kss->data = kss->scratch = NULL;
}

/* set every pixel of `kss` to the background */
static void ksscreen_reset(ksscreen* kss) {
    unsigned i, sz = kss->width * kss->height;
    if (kss->data)
        for (i = 0; i != sz; ++i)
            kss->data[i] = kss->bg;
}

/* initialize `kss` for stream `gfs`. Screen size is `sw`x`sh`; if either
   component is <= 0, the value of `gfs->screen_*` is taken. */
static void ksscreen_init(ksscreen* kss, Gif_Stream* gfs, int sw, int sh) {
    assert(!kss->data && !kss->scratch);
    kss->width = sw <= 0 ? gfs->screen_width : sw;
    kss->height = sh <= 0 ? gfs->screen_height : sh;
    kss->data = Gif_NewArray(scale_color, kss->width * kss->height);
    /* the background is transparent, as in browsers */
    sc_clear(&kss->bg);
    ksscreen_reset(kss);
}

/* free memory associated with `kss` */
static void ksscreen_cleanup(ksscreen* kss) {
    Gif_DeleteArray(kss->data);
    Gif_DeleteArray(kss->scratch);
}

/* set `*right` and `*bottom` to the edges of image `gfi`, clipped to screen
   `kss`. Frames can extend past the logical screen; those parts are
   invisible. Returns 0 if no part of `gfi` is on the screen. */
static int ksscreen_clip(const ksscreen* kss, const Gif_Image* gfi,
                         unsigned* right, unsigned* bottom) {
    *right = (unsigned) gfi->left + gfi->width;
    if (*right > kss->width)
        *right = kss->width;
    *bottom = (unsigned) gfi->top + gfi->height;
    if (*bottom > kss->height)
        *bottom = kss->height;
    return gfi->left < *right && gfi->top < *bottom;
}

/* apply image `gfi` to screen `kss`, using the color array `ks` */
static void ksscreen_apply(ksscreen* kss, const Gif_Image* gfi,
                           const kcolor* ks) {
    unsigned x, y, right, bottom;
    if (!ksscreen_clip(kss, gfi, &right, &bottom))
        return;

    if (gfi->disposal == GIF_DISPOSAL_PREVIOUS) {
        if (!kss->scratch)
            kss->scratch = Gif_NewArray(scale_color, kss->width * kss->height);
        for (y = gfi->top; y != bottom; ++y)
            memcpy(&kss->scratch[y * kss->width + gfi->left],
                   &kss->data[y * kss->width + gfi->left],
                   sizeof(scale_color) * (right - gfi->left));
    }

    for (y = gfi->top; y != bottom; ++y) {
        const uint8_t* linein = gfi->img[y - gfi->top];
        scale_color* lineout = &kss->data[y * kss->width + gfi->left];
        for (x = 0; x != right - gfi->left; ++x)
            if (linein[x] != gfi->transparent)
                lineout[x] = sc_makekc(ks[linein[x]]);
    }
}

/* dispose of image `gfi`, which was previously applied by ksscreen_apply */
static void ksscreen_dispose(ksscreen* kss, const Gif_Image* gfi) {
    unsigned x, y, right, bottom;
    if (!ksscreen_clip(kss, gfi, &right, &bottom))
        return;

    if (gfi->disposal == GIF_DISPOSAL_PREVIOUS) {
        for (y = gfi->top; y != bottom; ++y)
            memcpy(&kss->data[y * kss->width + gfi->left],
                   &kss->scratch[y * kss->width + gfi->left],
                   sizeof(scale_color) * (right - gfi->left));
    } else if (gfi->disposal == GIF_DISPOSAL_BACKGROUND) {
        for (y = gfi->top; y != bottom; ++y)
            for (x = gfi->left; x != right; ++x)
                kss->data[y * kss->width + x] = kss->bg;
    }
}


typedef struct {
    float w;
    int ipos;
    int opos;
} scale_weight;

typedef struct {
    scale_weight* ws;
    int n;
} scale_weightset;

typedef struct {
    Gif_Stream* gfs;
    Gif_Image* gfi;
    int imageno;
    kd3_tree* kd3;
    ksscreen iscr;
    kcscreen oscr;
    kcscreen xscr;
    float oxf;                 /* (input width) / (output width) */
    float oyf;                 /* (input height) / (output height) */
    float ixf;                 /* (output width) / (input width) */
    float iyf;                 /* (output height) / (input height) */
    scale_weightset xweights;
    scale_weightset yweights;
    kd3_tree global_kd3;
    kd3_tree local_kd3;
    unsigned max_desired_dist;
    int scale_colors;
} scale_context;

#if ENABLE_THREADS
static pthread_mutex_t global_colormap_lock = PTHREAD_MUTEX_INITIALIZER;
#define GLOBAL_COLORMAP_LOCK() pthread_mutex_lock(&global_colormap_lock)
#define GLOBAL_COLORMAP_UNLOCK() pthread_mutex_unlock(&global_colormap_lock)
#else
#define GLOBAL_COLORMAP_LOCK() /* nada */
#define GLOBAL_COLORMAP_UNLOCK() /* nada */
#endif

static void sctx_init(scale_context* sctx, Gif_Stream* gfs, int nw, int nh) {
    sctx->gfs = gfs;
    sctx->gfi = NULL;
    sctx->global_kd3.ks = NULL;
    sctx->local_kd3.ks = NULL;
    ksscreen_clear(&sctx->iscr);
    kcscreen_clear(&sctx->oscr);
    kcscreen_clear(&sctx->xscr);
    sctx->iscr.width = gfs->screen_width;
    sctx->iscr.height = gfs->screen_height;
    sctx->oscr.width = nw;
    sctx->oscr.height = nh;
    sctx->xscr.width = nw;
    sctx->xscr.height = nh;
    sctx->ixf = (double) nw / gfs->screen_width;
    sctx->iyf = (double) nh / gfs->screen_height;
    sctx->oxf = gfs->screen_width / (double) nw;
    sctx->oyf = gfs->screen_height / (double) nh;
    sctx->xweights.ws = sctx->yweights.ws = NULL;
    sctx->xweights.n = sctx->yweights.n = 0;
    sctx->max_desired_dist = 16000;
    sctx->scale_colors = 0;
    sctx->kd3 = NULL;
    sctx->imageno = 0;
}

static void sctx_cleanup(scale_context* sctx) {
    if (sctx->global_kd3.ks)
        kd3_cleanup(&sctx->global_kd3);
    ksscreen_cleanup(&sctx->iscr);
    kcscreen_cleanup(&sctx->oscr);
    kcscreen_cleanup(&sctx->xscr);
    Gif_DeleteArray(sctx->xweights.ws);
    Gif_DeleteArray(sctx->yweights.ws);
}

static void scale_image_data_point(scale_context* sctx, Gif_Image* gfo) {
    Gif_Image* gfi = sctx->gfi;
    uint8_t* data = gfo->image_data;
    int xo, yo;
    uint16_t* xoff = Gif_NewArray(uint16_t, gfo->width);
    for (xo = 0; xo != gfo->width; ++xo)
        xoff[xo] = (int) ((gfo->left + xo + 0.5) * sctx->oxf) - gfi->left;

    for (yo = 0; yo != gfo->height; ++yo) {
        int yi = (int) ((gfo->top + yo + 0.5) * sctx->oyf) - gfi->top;
        const uint8_t* in_line = gfi->img[yi];
        for (xo = 0; xo != gfo->width; ++xo, ++data)
            *data = in_line[xoff[xo]];
    }

    Gif_DeleteArray(xoff);
}

static void scale_image_update_global_kd3(scale_context* sctx) {
    Gif_Colormap* gfcm = sctx->gfs->global;
    assert(sctx->kd3 == &sctx->global_kd3);
    while (sctx->kd3->nitems < gfcm->ncol) {
        Gif_Color* gfc = &gfcm->col[sctx->kd3->nitems];
        kd3_add8g(sctx->kd3, gfc->gfc_red, gfc->gfc_green, gfc->gfc_blue);
    }
}

static void scale_image_prepare(scale_context* sctx) {
    if (sctx->gfi->local) {
        sctx->kd3 = &sctx->local_kd3;
        kd3_init_build(sctx->kd3, NULL, sctx->gfi->local);
    } else {
        sctx->kd3 = &sctx->global_kd3;
        if (!sctx->kd3->ks)
            kd3_init(sctx->kd3, NULL);
        GLOBAL_COLORMAP_LOCK();
        scale_image_update_global_kd3(sctx);
        GLOBAL_COLORMAP_UNLOCK();
        if (!sctx->kd3->tree)
            kd3_build(sctx->kd3);
        kd3_enable_all(sctx->kd3);
    }
    if (sctx->gfi->transparent >= 0
        && sctx->gfi->transparent < sctx->kd3->nitems)
        kd3_disable(sctx->kd3, sctx->gfi->transparent);

    /* apply image to sctx->iscr */
    if (!sctx->iscr.data) {
        /* first image, set up screens */
        ksscreen_init(&sctx->iscr, sctx->gfs, 0, 0);
        kcscreen_init(&sctx->oscr, sctx->gfs,
                      sctx->oscr.width, sctx->oscr.height);
        kcscreen_init(&sctx->xscr, sctx->gfs,
                      sctx->xscr.width, sctx->xscr.height);
    }
    ksscreen_apply(&sctx->iscr, sctx->gfi, sctx->kd3->ks);
}

static void scale_image_output_row(scale_context* sctx, scale_color* sc,
                                   Gif_Image* gfo, int yo) {
    int k, xo;
    kacolor* oscr = &sctx->xscr.data[sctx->xscr.width * (yo + gfo->top)
                                     + gfo->left];

    /* if the input image has no transparent color, output is opaque
       wherever any input pixel contributed */
    float min_alpha = sctx->gfi->transparent >= 0 ? KC_MAX / 4 : 0;

    for (xo = 0; xo != gfo->width; ++xo)
        if (sc[xo].a[3] <= min_alpha)
            oscr[xo] = kac_transparent();
        else {
            /* don't effectively mix partially transparent pixels with black */
            if (sc[xo].a[3] <= (int) (KC_MAX * 31 / 32))
                SCVEC_MULF(sc[xo], KC_MAX / sc[xo].a[3]);
            /* find closest color */
            for (k = 0; k != 3; ++k) {
                float v = sc[xo].a[k] + 0.5f;
                oscr[xo].a[k] = v <= 0 ? 0 : v >= KC_MAX ? KC_MAX : (int) v;
            }
            oscr[xo].a[3] = KC_MAX;
        }
}

static int scale_image_add_colors(scale_context* sctx, Gif_Image* gfo) {
    kchist kch;
    kcdiversity div;
    Gif_Color gfc;
    Gif_Colormap* gfcm = sctx->gfi->local ? sctx->gfi->local : sctx->gfs->global;
    int yo, xo, i, nadded;

    kchist_init(&kch);
    for (yo = 0; yo != gfo->height; ++yo) {
        kacolor* xscr = &sctx->xscr.data[sctx->xscr.width * (yo + gfo->top)
                                         + gfo->left];
        for (xo = 0; xo != gfo->width; ++xo)
            if (xscr[xo].a[3])
                kchist_add(&kch, xscr[xo].k, 1);
    }
    for (i = 0; i != gfcm->ncol; ++i)
        kchist_add(&kch, kc_makegfcg(&gfcm->col[i]), (kchist_count_t) -1);
    kchist_compress(&kch);

    kcdiversity_init(&div, &kch, 0);
    for (i = 0; i != kch.n && i != gfcm->ncol
             && kch.h[i].count == (kchist_count_t) -1; ++i)
        kcdiversity_choose(&div, i, 0);

    nadded = 0;
    while (gfcm->ncol < sctx->scale_colors) {
        int chosen = kcdiversity_find_diverse(&div, 0);
        if (chosen >= kch.n || div.min_dist[chosen] <= sctx->max_desired_dist)
            break;
        kcdiversity_choose(&div, chosen, 0);
        gfc = kc_togfcg(kch.h[chosen].ka.k);
        /* Rounding to 8 bits can yield a color already in the colormap
           (the rounding error can exceed max_desired_dist); don't add it
           again. */
        if (Gif_FindColor(gfcm, &gfc) >= 0)
            continue;
        Gif_AddColor(gfcm, &gfc, gfcm->ncol);
        kd3_add8g(sctx->kd3, gfc.gfc_red, gfc.gfc_green, gfc.gfc_blue);
        ++nadded;
    }

    kcdiversity_cleanup(&div);
    kchist_cleanup(&kch);
    return nadded != 0;
}

static void scale_image_complete(scale_context* sctx, Gif_Image* gfo) {
    int yo, xo, transparent = sctx->gfi->transparent;
    unsigned dist, dist2, max_dist, prev_max_dist = (unsigned) -1;

 retry:
    max_dist = 0;
    /* look up palette for output screen */
    for (yo = 0; yo != gfo->height; ++yo) {
        uint8_t* data = gfo->img[yo];
        kacolor* xscr = &sctx->xscr.data[sctx->xscr.width * (yo + gfo->top)
                                         + gfo->left];
        kacolor* oscr = &sctx->oscr.data[sctx->oscr.width * (yo + gfo->top)
                                         + gfo->left];
        for (xo = 0; xo != gfo->width; ++xo)
            if (xscr[xo].a[3]) {
                int c = kd3_closest_transformed(sctx->kd3, xscr[xo].k, &dist);
                /* maybe previous color is actually closer to desired */
                if (transparent >= 0 && oscr[xo].a[3]) {
                    dist2 = kc_distance(oscr[xo].k, xscr[xo].k);
                    if (dist2 <= dist) {
                        c = transparent;
                        dist = dist2;
                    }
                }
                /* a colormap with no opaque colors (c < 0) leaves the
                   pixel transparent */
                if (c < 0)
                    c = transparent >= 0 ? transparent : 0;
                data[xo] = c;
                max_dist = dist > max_dist ? dist : max_dist;
            } else if (transparent >= 0)
                data[xo] = transparent;
            else {
                /* no input pixel contributed, but the image is opaque */
                int c = kd3_closest_transformed(sctx->kd3, oscr[xo].a[3] ? oscr[xo].k : xscr[xo].k, &dist);
                data[xo] = c >= 0 ? c : 0;
            }
    }

    /* if the global colormap has changed, we must retry
       (this can only happen if ENABLE_THREADS) */
    if (!sctx->gfi->local) {
        Gif_Colormap* gfcm = sctx->gfs->global;
        GLOBAL_COLORMAP_LOCK();
        if (gfcm->ncol > sctx->kd3->nitems) {
            scale_image_update_global_kd3(sctx);
            if (transparent >= 0 && transparent < sctx->kd3->nitems)
                kd3_disable(sctx->kd3, transparent);
            GLOBAL_COLORMAP_UNLOCK();
            goto retry;
        }
    }

    /* maybe add some colors, while that still reduces the error (8-bit
       rounding can make max_desired_dist unreachable) */
    if (max_dist > sctx->max_desired_dist && max_dist < prev_max_dist) {
        Gif_Colormap* gfcm = sctx->gfi->local ? sctx->gfi->local : sctx->gfs->global;
        prev_max_dist = max_dist;
        if (gfcm->ncol < sctx->scale_colors
            && scale_image_add_colors(sctx, gfo)) {
            if (!sctx->gfi->local)
                GLOBAL_COLORMAP_UNLOCK();
            goto retry;
        }
    }

    if (!sctx->gfi->local)
        GLOBAL_COLORMAP_UNLOCK();

    /* apply disposal to sctx->iscr and sctx->oscr */
    if (sctx->imageno != sctx->gfs->nimages - 1) {
        ksscreen_dispose(&sctx->iscr, sctx->gfi);

        if (sctx->gfi->disposal == GIF_DISPOSAL_BACKGROUND)
            kcscreen_dispose(&sctx->oscr, gfo);
        else if (sctx->gfi->disposal != GIF_DISPOSAL_PREVIOUS)
            kcscreen_apply(&sctx->oscr, gfo, sctx->kd3->ks);
    }

    if (sctx->gfi->local)
        kd3_cleanup(sctx->kd3);
}

typedef struct pixel_range {
    int lo;
    int hi;
} pixel_range;

typedef struct pixel_range2 {
    float bounds[2];
    int lo;
    int hi;
} pixel_range2;

static inline pixel_range make_pixel_range(int xi, int maxi,
                                           int maxo, float f) {
    pixel_range pr;
    pr.lo = (int) (xi * f);
    if (xi + 1 == maxi)
        pr.hi = maxo;
    else
        pr.hi = (int) ((xi + 1) * f);
    if (pr.hi == pr.lo)
        ++pr.hi;
    return pr;
}

static inline pixel_range2 make_pixel_range2(int xi, int maxi,
                                             int maxo, float f) {
    pixel_range2 pr;
    pr.bounds[0] = xi * f;
    pr.bounds[1] = (xi + 1) * f;
    pr.lo = (int) pr.bounds[0];
    if (xi + 1 == maxi)
        pr.hi = maxo;
    else
        pr.hi = (int) ceil(pr.bounds[1]);
    if (pr.hi == pr.lo)
        ++pr.hi;
    return pr;
}

static void scale_image_data_box(scale_context* sctx, Gif_Image* gfo) {
    pixel_range* xpr = Gif_NewArray(pixel_range, gfo->width);
    scale_color* sc = Gif_NewArray(scale_color, gfo->width);
    int xo, yo, i, j;
    scale_image_prepare(sctx);

    /* input column range for each output column; ranges overlap when
       upscaling */
    for (xo = 0; xo != gfo->width; ++xo)
        xpr[xo] = make_pixel_range(xo + gfo->left, sctx->oscr.width,
                                   sctx->iscr.width, sctx->oxf);

    /* walk over output image */
    for (yo = 0; yo != gfo->height; ++yo) {
        pixel_range ypr = make_pixel_range(yo + gfo->top, sctx->oscr.height,
                                           sctx->iscr.height, sctx->oyf);

        for (xo = 0; xo != gfo->width; ++xo) {
            /* collect input mix */
            sc_clear(&sc[xo]);
            for (j = ypr.lo; j != ypr.hi; ++j) {
                const scale_color* indata = &sctx->iscr.data[sctx->iscr.width*j];
                for (i = xpr[xo].lo; i != xpr[xo].hi; ++i)
                    SCVEC_ADDV(sc[xo], indata[i]);
            }

            /* scale channels */
            SCVEC_DIVF(sc[xo], (float) ((ypr.hi - ypr.lo)
                                        * (xpr[xo].hi - xpr[xo].lo)));
        }

        /* generate output */
        scale_image_output_row(sctx, sc, gfo, yo);
    }

    scale_image_complete(sctx, gfo);

    Gif_DeleteArray(xpr);
    Gif_DeleteArray(sc);
}

static inline float mix_factor(int val, const float bounds[2]) {
    if (val < bounds[0] && bounds[1] < val + 1)
        return bounds[1] - bounds[0];
    else if (val < bounds[0])
        return 1 - (bounds[0] - val);
    else if (bounds[1] < val + 1)
        return bounds[1] - val;
    else
        return 1.0;
}

static void scale_weightset_add(scale_weightset* wset,
                                int ipos, int opos, double w) {
    if (wset->n && wset->ws[wset->n - 1].ipos == ipos
        && wset->ws[wset->n - 1].opos == opos)
        wset->ws[wset->n - 1].w += w;
    else {
        if (!wset->ws)
            wset->ws = Gif_NewArray(scale_weight, 256);
        else if (wset->n > 128 && (wset->n & (wset->n - 1)) == 0)
            Gif_ReArray(wset->ws, scale_weight, wset->n * 2);
        wset->ws[wset->n].w = w;
        wset->ws[wset->n].ipos = ipos;
        wset->ws[wset->n].opos = opos;
        ++wset->n;
    }
}

static inline double scale_weight_cubic(double x, double b, double c) {
    x = fabs(x);
    if (x < 1)
        return ((12 - 9*b - 6*c) * x*x*x
                + (-18 + 12*b + 6*c) * x*x
                + (6 - 2*b)) / 6;
    else if (x < 2)
        return ((-b - 6*c) * x*x*x
                + (6*b + 30*c) * x*x
                + (-12*b - 48*c) * x
                + (8*b + 24*c)) / 6;
    else
        return 0;
}

static inline double scale_weight_catrom(double x) {
    return scale_weight_cubic(x, 0, 0.5);
}

static inline double scale_weight_mitchell(double x) {
    return scale_weight_cubic(x, 1.0/3, 1.0/3);
}

static inline double sinc(double x) {
    if (x <= 0.000000005)
        return 1;
    else
        return sin(M_PI * x) / (M_PI * x);
}

static inline double scale_weight_lanczos(double x, int lobes) {
    x = fabs(x);
    if (x < lobes)
        return sinc(x) * sinc(x / lobes);
    else
        return 0;
}

static inline double scale_weight_lanczos2(double x) {
    return scale_weight_lanczos(x, 2);
}

static inline double scale_weight_lanczos3(double x) {
    return scale_weight_lanczos(x, 3);
}

static void scale_weightset_create(scale_weightset* wset, int nin, int nout,
                                   double (*weightf)(double), double radius) {
    double of = (double) nin / nout;
    double reduction = of > 1.0 ? of : 1.0;
    int opos;

    for (opos = 0; opos != nout; ++opos) {
        double icenter = (opos + 0.5) * of - 0.5;
        int ipos0 = (int) ceil(icenter - radius * reduction - 0.0001);
        int ipos1 = (int) floor(icenter + radius * reduction + 0.0001) + 1;
        int wset0 = wset->n;
        double sum = 0;

        for (; ipos0 != ipos1; ++ipos0) {
            double w = (*weightf)((ipos0 - icenter) / reduction);
            if (w != 0.0) {
                int ripos = ipos0 < 0 ? 0 : (ipos0 < nin ? ipos0 : nin - 1);
                scale_weightset_add(wset, ripos, opos, w);
                sum += w;
            }
        }

        for (; wset0 != wset->n; ++wset0)
            wset->ws[wset0].w /= sum;
    }

    scale_weightset_add(wset, nin, nout, 0);
}

/* Weights for the `mix` method: an output pixel averages the input pixels
   it covers, counting partly covered pixels in proportion. `xyf`
   scales every weight. */
static void scale_weightset_create_mix(scale_weightset* wset, int nin, int nout,
                                       float of, double xyf) {
    int ipos, opos;

    for (opos = 0; opos != nout; ++opos) {
        pixel_range2 pr = make_pixel_range2(opos, nout, nin, of);
        for (ipos = pr.lo; ipos < pr.hi; ++ipos) {
            scale_weightset_add(wset, ipos, opos, mix_factor(ipos, pr.bounds) * xyf);
        }
    }

    scale_weightset_add(wset, nin, nout, 0);
}

/* Scale the input screen into `gfo` by sctx->xweights and sctx->yweights,
   one dimension at a time. */
static void scale_image_data_weights(scale_context* sctx, Gif_Image* gfo) {
    int xi, xi0, xi1, yi, yi0, yi1, xo, yo;
    scale_color* sc = Gif_NewArray(scale_color, gfo->width);
    scale_color* k;
    const scale_weight* wx0, *wx, *wy0, *wy;

    scale_image_prepare(sctx);

    /* find the input columns [xi0, xi1) and rows [yi0, yi1) that
       contribute to the output */
    for (wx0 = sctx->xweights.ws; wx0->opos < gfo->left; ++wx0)
        /* skip */;
    xi0 = xi1 = wx0->ipos;
    for (wx = wx0; wx->opos < gfo->left + gfo->width; ++wx) {
        xi0 = wx->ipos < xi0 ? wx->ipos : xi0;
        xi1 = wx->ipos >= xi1 ? wx->ipos + 1 : xi1;
    }
    for (wy0 = sctx->yweights.ws; wy0->opos < gfo->top; ++wy0)
        /* skip */;
    yi0 = yi1 = wy0->ipos;
    for (wy = wy0; wy->opos < gfo->top + gfo->height; ++wy) {
        yi0 = wy->ipos < yi0 ? wy->ipos : yi0;
        yi1 = wy->ipos >= yi1 ? wy->ipos + 1 : yi1;
    }
    wy = wy0;

    /* Scaling Y first costs about (input columns) x (output rows) and
       needs one row of scratch space. That is slow when the width shrinks
       a lot and the height grows a lot; then scale X first, which costs
       about (input rows) x (input columns) and needs (output columns) x
       (input rows) of scratch space, less than the input screen. */
    if (sctx->oscr.width * 2 > sctx->iscr.width
        || sctx->oscr.height < sctx->iscr.height * 2) {
        k = Gif_NewArray(scale_color, xi1 > xi0 ? xi1 - xi0 : 1);

        for (yo = 0; yo != gfo->height; ++yo) {
            /* scale the input columns by the Y factor... */
            for (xi = xi0; xi != xi1; ++xi)
                sc_clear(&k[xi - xi0]);
            for (; wy->opos < gfo->top + yo + 1; ++wy) {
                const scale_color* iscr = &sctx->iscr.data[sctx->iscr.width * wy->ipos];
                for (xi = xi0; xi != xi1; ++xi)
                    SCVEC_ADDVxF(k[xi - xi0], iscr[xi], wy->w);
            }
            /* ...then by the X factor */
            for (xo = 0; xo != gfo->width; ++xo)
                sc_clear(&sc[xo]);
            for (wx = wx0; wx->opos < gfo->left + gfo->width; ++wx)
                SCVEC_ADDVxF(sc[wx->opos - gfo->left], k[wx->ipos - xi0], wx->w);
            /* generate output */
            scale_image_output_row(sctx, sc, gfo, yo);
        }

    } else {
        size_t nrows = yi1 > yi0 ? yi1 - yi0 : 1;
        k = Gif_NewArray(scale_color, nrows * gfo->width);

        /* scale the input rows by the X factor... */
        for (yi = yi0; yi != yi1; ++yi) {
            const scale_color* iscr = &sctx->iscr.data[sctx->iscr.width * yi];
            scale_color* kx = &k[(size_t) (yi - yi0) * gfo->width];
            for (xo = 0; xo != gfo->width; ++xo)
                sc_clear(&kx[xo]);
            for (wx = wx0; wx->opos < gfo->left + gfo->width; ++wx)
                SCVEC_ADDVxF(kx[wx->opos - gfo->left], iscr[wx->ipos], wx->w);
        }

        for (yo = 0; yo != gfo->height; ++yo) {
            /* ...then by the Y factor */
            for (xo = 0; xo != gfo->width; ++xo)
                sc_clear(&sc[xo]);
            for (; wy->opos < gfo->top + yo + 1; ++wy) {
                const scale_color* kx = &k[(size_t) (wy->ipos - yi0) * gfo->width];
                for (xo = 0; xo != gfo->width; ++xo)
                    SCVEC_ADDVxF(sc[xo], kx[xo], wy->w);
            }
            /* generate output */
            scale_image_output_row(sctx, sc, gfo, yo);
        }
    }

    scale_image_complete(sctx, gfo);

    Gif_DeleteArray(sc);
    Gif_DeleteArray(k);
}

static void scale_image_data_mix(scale_context* sctx, Gif_Image* gfo) {
    if (!sctx->xweights.ws) {
        scale_weightset_create_mix(&sctx->xweights, sctx->iscr.width,
                                   sctx->oscr.width, sctx->oxf, 1);
        /* the Y weights carry the scale factor */
        scale_weightset_create_mix(&sctx->yweights, sctx->iscr.height,
                                   sctx->oscr.height, sctx->oyf,
                                   sctx->ixf * sctx->iyf);
    }
    scale_image_data_weights(sctx, gfo);
}

static void scale_image_data_weighted(scale_context* sctx, Gif_Image* gfo,
                                      double (*weightf)(double),
                                      double radius) {
    if (!sctx->xweights.ws) {
        scale_weightset_create(&sctx->xweights, sctx->iscr.width,
                               sctx->oscr.width, weightf, radius);
        scale_weightset_create(&sctx->yweights, sctx->iscr.height,
                               sctx->oscr.height, weightf, radius);
    }
    scale_image_data_weights(sctx, gfo);
}

static void scale_image_data_catrom(scale_context* sctx, Gif_Image* gfo) {
    scale_image_data_weighted(sctx, gfo, scale_weight_catrom, 2);
}

static void scale_image_data_mitchell(scale_context* sctx, Gif_Image* gfo) {
    scale_image_data_weighted(sctx, gfo, scale_weight_mitchell, 2);
}

static void scale_image_data_lanczos2(scale_context* sctx, Gif_Image* gfo) {
    scale_image_data_weighted(sctx, gfo, scale_weight_lanczos2, 2);
}

static void scale_image_data_lanczos3(scale_context* sctx, Gif_Image* gfo) {
    scale_image_data_weighted(sctx, gfo, scale_weight_lanczos3, 3);
}


static int scale_clip_coord(double v, int max) {
    return v <= 0 ? 0 : v >= max ? max : (int) v;
}

static void scale_image(scale_context* sctx, int method) {
    Gif_Image* gfi = sctx->gfi;
    Gif_Image gfo;
    int was_compressed = (gfi->img == 0);
    int left, top, right, bottom;

    /* Fri 9 Jan 1999: Fix problem with resizing animated GIFs: we scaled
       from left edge of the *subimage* to right edge of the subimage,
       causing consistency problems when several subimages overlap.
       Solution: always use scale factors relating to the *whole image* (the
       screen size). */

    /* calculate new width and height based on the four edges (left, right,
       top, bottom). This is better than simply multiplying the width and
       height by the scale factors because it avoids roundoff
       inconsistencies between frames on animated GIFs. Don't allow 0-width
       or 0-height images; GIF doesn't support them well. */
    gfo = *gfi;
    gfo.img = NULL;
    gfo.image_data = NULL;
    gfo.compressed = NULL;

    /* clip to the output screen. Frames can extend past the logical screen;
       those parts are invisible, and their scaled coordinates might not fit
       in 16 bits (or an int). */
    left = scale_clip_coord(gfi->left * sctx->ixf, sctx->oscr.width);
    top = scale_clip_coord(gfi->top * sctx->iyf, sctx->oscr.height);
    right = scale_clip_coord(ceil((gfi->left + gfi->width) * sctx->ixf),
                             sctx->oscr.width);
    bottom = scale_clip_coord(ceil((gfi->top + gfi->height) * sctx->iyf),
                              sctx->oscr.height);
    /* account for floating point errors at bottom right edge */
    if ((unsigned) gfi->left + gfi->width == sctx->iscr.width)
        right = sctx->oscr.width;
    if ((unsigned) gfi->top + gfi->height == sctx->iscr.height)
        bottom = sctx->oscr.height;
    if (left > right)
        left = right;
    if (top > bottom)
        top = bottom;
    gfo.left = left;
    gfo.top = top;
    gfo.width = right - left;
    gfo.height = bottom - top;

    /* Point scaling method is special: rather than rendering the input
       image into a frame buffer, it works on per-frame data. Thus we must
       verify that the output bounds completely fit into the input image's
       per-frame data. Using pixel midpoints complicates this task. */
    if (method == SCALE_METHOD_POINT) {
        if (gfo.width && (int) ((gfo.left + 0.5) * sctx->oxf) < gfi->left)
            ++gfo.left, --gfo.width;
        if (gfo.width && (int) ((gfo.left + gfo.width - 0.5) * sctx->oxf)
                             >= gfi->left + gfi->width)
            --gfo.width;
        if (gfo.height && (int) ((gfo.top + 0.5) * sctx->oyf) < gfi->top)
            ++gfo.top, --gfo.height;
        if (gfo.height && (int) ((gfo.top + gfo.height - 0.5) * sctx->oyf)
                              >= gfi->top + gfi->height)
            --gfo.height;
    }

    if (gfo.width == 0 || gfo.height == 0) {
        /* keep the placeholder on the screen */
        if (gfo.left >= sctx->oscr.width)
            gfo.left = sctx->oscr.width - 1;
        if (gfo.top >= sctx->oscr.height)
            gfo.top = sctx->oscr.height - 1;
        gfo.width = gfo.height = 1;
        Gif_CreateUncompressedImage(&gfo, 0);
        gfo.image_data[0] = gfo.transparent = 0;
        gfo.disposal = GIF_DISPOSAL_ASIS;
        goto done;
    }

    if (was_compressed)
        Gif_UncompressImage(sctx->gfs, gfi);
    Gif_CreateUncompressedImage(&gfo, 0);

    if (method == SCALE_METHOD_MIX)
        scale_image_data_mix(sctx, &gfo);
    else if (method == SCALE_METHOD_BOX)
        scale_image_data_box(sctx, &gfo);
    else if (method == SCALE_METHOD_CATROM)
        scale_image_data_catrom(sctx, &gfo);
    else if (method == SCALE_METHOD_LANCZOS2)
        scale_image_data_lanczos2(sctx, &gfo);
    else if (method == SCALE_METHOD_LANCZOS3)
        scale_image_data_lanczos3(sctx, &gfo);
    else if (method == SCALE_METHOD_MITCHELL)
        scale_image_data_mitchell(sctx, &gfo);
    else
        scale_image_data_point(sctx, &gfo);

 done:
    Gif_ReleaseUncompressedImage(gfi);
    Gif_ReleaseCompressedImage(gfi);
    *gfi = gfo;
    if (was_compressed) {
        compress_image(sctx->gfs, gfi, &gif_write_info);
        Gif_ReleaseUncompressedImage(gfi);
    }
}


#if ENABLE_THREADS
typedef struct {
    Gif_Stream* gfs;
    int next_imageno;
    int nw;
    int nh;
    int scale_colors;
    int method;
} scale_thread_context;

#if !HAVE___SYNC_FETCH_AND_ADD
static pthread_mutex_t next_imageno_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

void* scale_image_threaded(void* args) {
    scale_thread_context* ctx = (scale_thread_context*) args;
    scale_context sctx;
    int imageno, previous_disposal = GIF_DISPOSAL_BACKGROUND;
    sctx_init(&sctx, ctx->gfs, ctx->nw, ctx->nh);
    sctx.scale_colors = ctx->scale_colors;
    while (1) {
#if HAVE___SYNC_FETCH_AND_ADD
        imageno = __sync_fetch_and_add(&ctx->next_imageno, 1);
#else
        pthread_mutex_lock(&next_imageno_lock);
        imageno = ctx->next_imageno++;
        pthread_mutex_unlock(&next_imageno_lock);
#endif
        if (imageno >= ctx->gfs->nimages)
            break;
        /* Frames resized in threads don't depend on earlier frames (see
           resize_stream), except that a transparent frame always follows
           a frame with background disposal, but a frame followed by an
           opaque frame may have ASIS disposal. We may process frames out
           of order, so clear the screen if necessary. */
        if (ctx->gfs->images[imageno]->transparent >= 0
            && previous_disposal != GIF_DISPOSAL_BACKGROUND) {
            ksscreen_reset(&sctx.iscr);
            kcscreen_reset(&sctx.oscr);
        }
        sctx.gfi = ctx->gfs->images[imageno];
        sctx.imageno = imageno;
        scale_image(&sctx, ctx->method);
        previous_disposal = sctx.gfi->disposal;
    }
    sctx_cleanup(&sctx);
    return 0;
}
#endif

/* Set *w and *h to the dimensions of a *w x *h image resized as requested.
   Return -1 if the result would be larger than a GIF allows. */
int
resize_dimensions(int* w, int* h, double new_width, double new_height,
                  int flags)
{
    if (new_width < 0.5 && new_height < 0.5)
        /* do nothing */
        return 0;
    else if (new_width < 0.5)
        new_width = *w * new_height / *h;
    else if (new_height < 0.5)
        new_height = *h * new_width / *w;

    if (flags & GT_RESIZE_FIT) {
        double factor, xfactor, yfactor;
        xfactor = new_width / *w;
        yfactor = new_height / *h;
        if ((xfactor < yfactor) == !(flags & GT_RESIZE_MIN_DIMEN))
            factor = xfactor;
        else
            factor = yfactor;
        if (((flags & GT_RESIZE_FIT_DOWN) && factor >= 1)
            || ((flags & GT_RESIZE_FIT_UP) && factor <= 1))
            return 0;
        new_width = *w * factor;
        new_height = *h * factor;
    }

    if (new_width >= GIF_MAX_SCREEN_WIDTH + 0.5
        || new_height >= GIF_MAX_SCREEN_HEIGHT + 0.5)
        return -1;

    *w = (int) (new_width + 0.5);
    *h = (int) (new_height + 0.5);

    /* refuse to create 0-pixel dimensions */
    if (*w == 0)
        *w = 1;
    if (*h == 0)
        *h = 1;
    return 0;
}

/* Resize gfs. Return -1, after reporting an error, if the result would be
   larger than a GIF allows. */
int
resize_stream(Gif_Stream* gfs,
              double new_width, double new_height,
              int flags, int method, int scale_colors,
              int nthreads)
{
    int nw, nh, i;
    scale_context sctx;

    Gif_CalculateScreenSize(gfs, 0);
    assert(gfs->nimages > 0);
    if (gfs->screen_width == 0 || gfs->screen_height == 0)
        return 0;
    nw = gfs->screen_width;
    nh = gfs->screen_height;
    if (resize_dimensions(&nw, &nh, new_width, new_height, flags) < 0) {
        error(1, "new image is too large (max size 65535x65535)");
        return -1;
    }
    if (nw == gfs->screen_width && nh == gfs->screen_height)
        return 0;

    /* no point to MIX or BOX method if we're expanding the image in
       both dimens */
    if (method == SCALE_METHOD_BOX
        && gfs->screen_width <= nw && gfs->screen_height <= nh)
        method = SCALE_METHOD_POINT;
    if (method == SCALE_METHOD_MIX
        && gfs->screen_width <= nw && gfs->screen_height <= nh
        && (nw % gfs->screen_width) == 0 && (nh % gfs->screen_height) == 0)
        method = SCALE_METHOD_POINT;
    /* ensure we understand the method */
    if (method != SCALE_METHOD_MIX && method != SCALE_METHOD_BOX
        && method != SCALE_METHOD_CATROM && method != SCALE_METHOD_LANCZOS2
        && method != SCALE_METHOD_LANCZOS3 && method != SCALE_METHOD_MITCHELL)
        method = SCALE_METHOD_POINT;

    /* Opaque output pixels need a color other than the transparent one.
       Colors added by --resize-colors must not land at a transparent
       index, so extend colormaps past them with black, which is how
       pixels with no color display. */
    for (i = 0; i < gfs->nimages; ++i) {
        Gif_Image* gfi = gfs->images[i];
        Gif_Colormap* gfcm = gfi->local ? gfi->local : gfs->global;
        if (gfcm && gfcm->ncol == 1 && gfi->transparent == 0) {
            Gif_Color gfc = gfcm->col[0];
            Gif_AddColor(gfcm, &gfc, -1);
        }
        while (gfcm && scale_colors > 0 && gfcm->ncol <= gfi->transparent) {
            Gif_Color black = {0, 0, 0, 0, 0};
            Gif_AddColor(gfcm, &black, -1);
        }
    }

    if (nthreads > gfs->nimages)
        nthreads = gfs->nimages;
    sctx_init(&sctx, gfs, nw, nh);
    sctx.scale_colors = scale_colors;
    sctx.imageno = 0;
#if ENABLE_THREADS
    /* Threaded resize only works if the input image is unoptimized. */
    for (i = 0; nthreads > 1 && i < gfs->nimages; ++i)
        if (gfs->images[i]->left != 0
            || gfs->images[i]->top != 0
            || gfs->images[i]->width != gfs->screen_width
            || gfs->images[i]->height != gfs->screen_height
            || (i != gfs->nimages - 1
                && gfs->images[i]->disposal != GIF_DISPOSAL_BACKGROUND
                && gfs->images[i+1]->transparent >= 0)) {
            warning(1, "image too complex for multithreaded resize, using 1 thread\n  (Try running the GIF through %<gifsicle -U%>.)");
            nthreads = 1;
        }
    if (nthreads > 1 && scale_colors > 0 && gfs->global) {
        /* Frames add colors to the global colormap in the order they
           finish, so the output would depend on thread timing. Resize
           frames in order until the colormap is full. */
        while (sctx.imageno < gfs->nimages
               && gfs->global->ncol < scale_colors) {
            sctx.gfi = gfs->images[sctx.imageno];
            scale_image(&sctx, method);
            ++sctx.imageno;
        }
        if (nthreads > gfs->nimages - sctx.imageno)
            nthreads = gfs->nimages - sctx.imageno;
    }
    if (nthreads > 1) {
        int i;
        scale_thread_context stctx;
        pthread_t* tids = Gif_NewArray(pthread_t, nthreads);
        if (tids) {
            stctx.gfs = gfs;
            stctx.next_imageno = sctx.imageno;
            stctx.nw = nw;
            stctx.nh = nh;
            stctx.scale_colors = scale_colors;
            stctx.method = method;
            for (i = 0; i < nthreads; ++i) {
                if (pthread_create(&tids[i], NULL, scale_image_threaded, &stctx) != 0) {
                    nthreads = i;
                    break;
                }
            }
            for (i = 0; i < nthreads; ++i)
                pthread_join(tids[i], NULL);
            Gif_DeleteArray(tids);
            sctx.imageno = stctx.next_imageno;
        }
    }
#endif

    for (; sctx.imageno < gfs->nimages; ++sctx.imageno) {
        sctx.gfi = gfs->images[sctx.imageno];
        scale_image(&sctx, method);
    }
    sctx_cleanup(&sctx);

    gfs->screen_width = nw;
    gfs->screen_height = nh;
    return 0;
}
