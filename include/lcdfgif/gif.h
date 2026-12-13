/* gif.h - Interface to the LCDF GIF library.
   Copyright (C) 1997-2026 Eddie Kohler, ekohler@gmail.com
   This file is part of the LCDF GIF library.

   The GIF library is free software. It is distributed under the GNU General
   Public License, version 2; you can copy, distribute, or alter it at will,
   as long as this notice is kept intact and this source code is made
   available. There is no warranty, express or implied. */

#ifndef LCDF_GIF_H /* -*- mode: c -*- */
#define LCDF_GIF_H
#include <stdio.h>
#include <stdlib.h>
#include <lcdf/inttypes.h>
#ifdef __cplusplus
extern "C" {
#endif

/* NOTE: You should define the types uint8_t, uint16_t and uint32_t before
   including this file, probably by #including <inttypes.h>. */

#define GIF_MAJOR_VERSION       2
#define GIF_MINOR_VERSION       0
#define GIF_VERSION             "2.0"

typedef struct Gif_Stream       Gif_Stream;
typedef struct Gif_Image        Gif_Image;
typedef struct Gif_Colormap     Gif_Colormap;
typedef struct Gif_Extension    Gif_Extension;
typedef struct Gif_ExtensionList Gif_ExtensionList;
typedef struct Gif_Record       Gif_Record;

typedef uint16_t Gif_Code;
#define GIF_MAX_CODE_BITS       12
#define GIF_MAX_CODE            0x1000
#define GIF_MAX_BLOCK           255


/** GIF_EXTENSIONLIST **/

struct Gif_ExtensionList {
    Gif_Extension* head;
    Gif_Extension* tail;
};

/** GIF_STREAM **/

struct Gif_Stream {
    Gif_Image **images;
    int nimages;
    int imagescap;

    Gif_Colormap *global;
    uint16_t background;        /* 256 means no background */

    uint16_t screen_width;
    uint16_t screen_height;
    long loopcount;             /* -1 means no loop count */

    Gif_ExtensionList end_extensions;

    unsigned errors;
    uint32_t user_flags;

    char* landmark;             /* owned; freed with Gif_DeleteArray */
    int refcount;
};

Gif_Stream *    Gif_NewStream(void);
void            Gif_DeleteStream(Gif_Stream *);

Gif_Stream *    Gif_CopyStreamSkeleton(Gif_Stream *);
Gif_Stream *    Gif_CopyStreamImages(Gif_Stream *);

#define         Gif_ScreenWidth(gfs)            ((gfs)->screen_width)
#define         Gif_ScreenHeight(gfs)           ((gfs)->screen_height)
#define         Gif_ImageCount(gfs)             ((gfs)->nimages)

#define         GIF_UNOPTIMIZE_SIMPLEST_DISPOSAL        1
#define         GIF_MAX_SCREEN_WIDTH                    65535
#define         GIF_MAX_SCREEN_HEIGHT                   65535

void            Gif_CalculateScreenSize(Gif_Stream *, int force);
int             Gif_Unoptimize(Gif_Stream *);
int             Gif_FullUnoptimize(Gif_Stream *, int flags);


/** GIF_IMAGE **/

struct Gif_Image {
    uint8_t **img;              /* img[y][x] == image byte (x,y) */
    uint8_t *image_data;

    uint16_t width;
    uint16_t height;
    uint16_t left;
    uint16_t top;
    uint16_t delay;
    uint8_t disposal;
    uint8_t interlace;

    short transparent;          /* -1 means no transparent index */
    Gif_Colormap *local;

    Gif_ExtensionList extensions;

    void (*free_image_data)(void *);

    uint32_t compressed_len;
    uint32_t compressed_errors;
    uint8_t* compressed;
    void (*free_compressed)(void *);

    uint32_t user_flags;
    void* user_data;
    void (*free_user_data)(void *);
    int refcount;

};

#define         GIF_DISPOSAL_NONE               0
#define         GIF_DISPOSAL_ASIS               1
#define         GIF_DISPOSAL_BACKGROUND         2
#define         GIF_DISPOSAL_PREVIOUS           3

#define         GIF_MAX_DELAY                   65535

Gif_Image *     Gif_NewImage(void);
void            Gif_DeleteImage(Gif_Image *gfi);

int             Gif_AddImage(Gif_Stream *gfs, Gif_Image *gfi);
void            Gif_RemoveImage(Gif_Stream *gfs, int i);
Gif_Image *     Gif_CopyImage(Gif_Image *gfi);
void            Gif_MakeImageEmpty(Gif_Image* gfi);

Gif_Image *     Gif_GetImage(Gif_Stream *gfs, int i);
Gif_Image *     Gif_GetNamedImage(Gif_Stream *gfs, const char *name);
int             Gif_ImageNumber(Gif_Stream *gfs, Gif_Image *gfi);

#define         Gif_ImageWidth(gfi)             ((gfi)->width)
#define         Gif_ImageHeight(gfi)            ((gfi)->height)
#define         Gif_ImageDelay(gfi)             ((gfi)->delay)
#define         Gif_ImageUserData(gfi)          ((gfi)->userdata)
#define         Gif_SetImageUserData(gfi, v)    ((gfi)->userdata = v)
int             Gif_ImageColorBound(const Gif_Image* gfi);

typedef         void (*Gif_ReadErrorHandler)(Gif_Stream* gfs,
                                             Gif_Image* gfi,
                                             int is_error,
                                             const char* error_text);

/* Options for reading and uncompressing GIFs.
   `flags` is a combination of GIF_READ_ flags; `landmark` names the input in
   error messages; `handler` receives errors and warnings. If
   `max_screen_width` or `max_screen_height` is positive, it is a screen size
   limit: the decoder won't allocate memory for an image wider than
   `max_screen_width` or taller than `max_screen_height`. Reading a GIF
   reports an error for such an image and replaces it with an empty frame;
   Gif_FullUncompressImage reports an error and returns 0. */
typedef struct {
    int flags;
    const char* landmark;
    Gif_ReadErrorHandler handler;
    int max_screen_width;
    int max_screen_height;
} Gif_UncompressInfo;

typedef struct {
    int flags;
    int loss;
    void *padding[7];
} Gif_CompressInfo;

#define         Gif_UncompressImage(gfs, gfi) Gif_FullUncompressImage((gfs),(gfi),0)
int             Gif_FullUncompressImage(Gif_Stream* gfs, Gif_Image* gfi,
                                        const Gif_UncompressInfo* gucinfo);
int             Gif_CompressImage(Gif_Stream *gfs, Gif_Image *gfi);
int             Gif_FullCompressImage(Gif_Stream *gfs, Gif_Image *gfi,
                                      const Gif_CompressInfo *gcinfo);
void            Gif_ReleaseUncompressedImage(Gif_Image *gfi);
void            Gif_ReleaseCompressedImage(Gif_Image *gfi);
int             Gif_SetUncompressedImage(Gif_Image *gfi, uint8_t *data,
                        void (*free_data)(void *), int data_interlaced);
int             Gif_CreateUncompressedImage(Gif_Image* gfi, int data_interlaced);

int             Gif_ClipImage(Gif_Image *gfi, int l, int t, int w, int h);

void            Gif_InitUncompressInfo(Gif_UncompressInfo *guinfo);
void            Gif_InitCompressInfo(Gif_CompressInfo *gcinfo);


/** GIF_COLORMAP **/

typedef struct {
    uint8_t haspixel;      /* semantics assigned by user */
    uint8_t gfc_red;       /* red component (0-255) */
    uint8_t gfc_green;     /* green component (0-255) */
    uint8_t gfc_blue;      /* blue component (0-255) */
    uint32_t pixel;        /* semantics assigned by user */
} Gif_Color;


struct Gif_Colormap {
    int ncol;
    int capacity;
    uint32_t user_flags;
    int refcount;
    Gif_Color *col;
};

Gif_Colormap *  Gif_NewColormap(void);
Gif_Colormap *  Gif_NewFullColormap(int count, int capacity);
void            Gif_DeleteColormap(Gif_Colormap *);

Gif_Colormap *  Gif_CopyColormap(Gif_Colormap *);

int             Gif_ColorEq(Gif_Color *, Gif_Color *);
#define         GIF_COLOREQ(c1, c2) \
((c1)->gfc_red==(c2)->gfc_red && (c1)->gfc_green==(c2)->gfc_green && \
 (c1)->gfc_blue==(c2)->gfc_blue)
#define         GIF_SETCOLOR(c, r, g, b) \
((c)->gfc_red = (r), (c)->gfc_green = (g), (c)->gfc_blue = (b))

int             Gif_FindColor(Gif_Colormap *, Gif_Color *);
int             Gif_AddColor(Gif_Colormap *, Gif_Color *, int look_from);


/** GIF_EXTENSION **/

#define GIF_EX_NAME             0xCE
#define GIF_EX_COMMENT          0xFE
#define GIF_EX_APP              0xFF
#define GIF_EX_APPIDSIZE        11

struct Gif_Extension {
    int kind;                   /* negative kinds are reserved */
    char appname[GIF_EX_APPIDSIZE];
    uint8_t* data;
    uint32_t length;
    int packetized;
    Gif_Extension *next;

    void (*free_data)(void *);
};


Gif_Extension*  Gif_NewExtension(int kind, const char* appname);
Gif_Extension*  Gif_NewExtensionData(int kind, const char* appname,
                                     const void* data, uint32_t length);
void            Gif_DeleteExtension(Gif_Extension* gfex);
Gif_Extension*  Gif_CopyExtension(Gif_Extension* gfex);
void            Gif_AppendExtension(Gif_ExtensionList* list, Gif_Extension* gfex);
int             Gif_CopyExtensions(Gif_ExtensionList* dst, Gif_ExtensionList* src);
void            Gif_DeleteExtensions(Gif_ExtensionList* list);
const char*     Gif_ExtensionListName(const Gif_ExtensionList* list);
#define Gif_ImageName(gfi)      Gif_ExtensionListName(&(gfi)->extensions)
void            Gif_AppendExtensionNear(Gif_Stream* gfs, Gif_Image* gfi,
                                        Gif_Extension* gfex);


/** READING AND WRITING **/

struct Gif_Record {
    const unsigned char *data;
    uint32_t length;
};

#define GIF_READ_COMPRESSED             1
#define GIF_READ_UNCOMPRESSED           2
#define GIF_READ_CONST_RECORD           4
#define GIF_READ_TRAILING_GARBAGE_OK    8
#define GIF_WRITE_CAREFUL_MIN_CODE_SIZE 1
#define GIF_WRITE_EAGER_CLEAR           2
#define GIF_WRITE_OPTIMIZE              4
#define GIF_WRITE_SHRINK                8

void            Gif_SetErrorHandler(Gif_ReadErrorHandler handler);
Gif_Stream*     Gif_ReadFile(FILE* f);
Gif_Stream*     Gif_FullReadFile(FILE* f, const Gif_UncompressInfo* gucinfo);
Gif_Stream*     Gif_ReadRecord(const Gif_Record* record);
Gif_Stream*     Gif_FullReadRecord(const Gif_Record* record,
                                   const Gif_UncompressInfo* gucinfo);
int             Gif_WriteFile(Gif_Stream *gfs, FILE *f);
int             Gif_FullWriteFile(Gif_Stream *gfs,
                                  const Gif_CompressInfo *gcinfo, FILE *f);

#define Gif_ReadFile(f)         Gif_FullReadFile((f),0)
#define Gif_ReadRecord(r)       Gif_FullReadRecord((r),0)
#define Gif_CompressImage(s, i) Gif_FullCompressImage((s),(i),0)
#define Gif_WriteFile(s, f)     Gif_FullWriteFile((s),0,(f))

typedef struct Gif_Writer Gif_Writer;
Gif_Writer*     Gif_IncrementalWriteFileInit(Gif_Stream* gfs, const Gif_CompressInfo* gcinfo, FILE *f);
int             Gif_IncrementalWriteImage(Gif_Writer* grr, Gif_Stream* gfs, Gif_Image* gfi);
int             Gif_IncrementalWriteComplete(Gif_Writer* grr, Gif_Stream* gfs);


/** HOOKS AND MISCELLANEOUS **/

int             Gif_InterlaceLine(int y, int height);
char*           Gif_CopyString(const char*);

#define GIF_T_STREAM                    (0)
#define GIF_T_IMAGE                     (1)
#define GIF_T_COLORMAP                  (2)
typedef void    (*Gif_DeletionHookFunc)(int, void *, void *);
int             Gif_AddDeletionHook(int, Gif_DeletionHookFunc, void *);
void            Gif_RemoveDeletionHook(int, Gif_DeletionHookFunc, void *);

#ifdef GIF_DEBUGGING
#define         GIF_DEBUG(x)                    Gif_Debug x
void            Gif_Debug(char *x, ...);
#else
#define         GIF_DEBUG(x)
#endif

void*           Gif_Realloc(void* p, size_t s, size_t n,
                            const char* file, int line);
void            Gif_Free(void* p);
#if !GIF_ALLOCATOR_DEFINED
# define        Gif_Free        free
#endif

#ifndef Gif_New
# define Gif_New(t)             ((t*) Gif_Realloc(0, sizeof(t), 1, __FILE__, __LINE__))
# define Gif_NewArray(t, n)     ((t*) Gif_Realloc(0, sizeof(t), (n), __FILE__, __LINE__))
# define Gif_ReArray(p, t, n)   ((p)=(t*) Gif_Realloc((void*) (p), sizeof(t), (n), __FILE__, __LINE__))
# define Gif_Delete(p)          Gif_Free((void*) (p))
# define Gif_DeleteArray(p)     Gif_Free((void*) (p))
#endif

#ifdef __cplusplus
}
#endif
#endif
