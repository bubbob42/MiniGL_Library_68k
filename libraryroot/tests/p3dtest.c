/*
 * P3DTest -- regression cases for the PiStorm3D V30 merge requests (branches
 * mr/core-01 .. mr/core-17 and mr/shell-01/02 on
 * https://github.com/bubbob42/MiniGL_Library_68k). Each case PRINTS numbers
 * or pixels that tell the fixed library from the unfixed one.
 *
 *   P3DTest [CASE=name ...] [ROUNDS=n] [VERBOSE]      (no CASE: the safe set)
 *
 * CASE=safe runs the safe set, CASE=all every case. S = in the safe set
 * (safe on the unfixed V30 library); R = run it on its own, on a fixed one.
 *
 *   case      set  MR                what it checks
 *   ctxleak    R   core-01           ROUNDS x bitmap context made and deleted:
 *                                    memory, signals, "MiniGL submit" tasks
 *   null       S   core-02           glTexImage2D(NULL) 64x64 RGB and RGBA:
 *                                    black, not RAM at $0; RGB samples alpha 1
 *   nullbig    R   core-02           the same at 2048x2048 (16.5 s RGB, a
 *                                    FREEZE with RGBA on 30.0 b519)
 *   texleak    S   core-03           20 x (gen, 256x256 upload, draw, delete):
 *                                    AvailMem flat
 *   enable     S   core-04           glEnable/glDisable GL_NORMALIZE,
 *                                    GL_LINE_SMOOTH: no error
 *   bmfmt      S   core-05           bitmap contexts on 32- and 16-bit formats:
 *                                    right colour or refused
 *   quadline   S   core-06           GL_LINE quads through glDrawElements /
 *                                    glDrawArrays: no diagonal
 *   normarray  S   core-07           lit vertex arrays: per-vertex normals
 *   vbuf       S   core-08           glBegin blocks of 3000 vertices (plain,
 *                                    lit with normals, glArrayElement)
 *   vbuf2      R   core-08           after a grow: an unset array pointer still
 *                                    reads NULL; glNormal3f outside a block
 *                                    grows nothing (run on a fresh context)
 *   add        S   core-09, core-17  GL_ADD on unit 1 (also fogged); GL_ADD on
 *                                    unit 0 under the alpha test; the extension
 *   add2       S   core-09, core-17  GL_ADD shapes that must NOT take the ADD
 *                                    shaders: lit, alpha-only textures
 *   twoside    S   core-10           GL_LIGHT_MODEL_TWO_SIDE: a back face takes
 *                                    the back material
 *   texswap    S   core-12           16-bit texels honour GL_UNPACK_SWAP_BYTES;
 *                                    width -1 gives GL_INVALID_VALUE
 *   window     R   core-15           window contexts: a grown window, a
 *                                    GimmeZeroZero window
 *   lscape     R   core-16           locked glDrawElements over 1024 vertices
 *                                    (Landscape's terrain), also as wireframe
 *   holder     R   shell-02          draws 120 frames (~12 s) and checks each;
 *                                    start "P3DTest CASE=probe" in another shell
 *                                    meanwhile: the probe opens and closes the
 *                                    library, the holder's context must survive
 *   swapset    R   core-12           sets GL_UNPACK_SWAP_BYTES and leaves; then
 *   swapcheck  R                     (library held) uploads big-endian 16-bit
 *                                    texels without it: must not be swapped
 *   xdelete    R   core-01           a fullscreen context deleted from another
 *   xdeletew   R                     process (window context): must return,
 *                                    and a new context must work afterwards
 *
 * Several programs at once (core-19 / shell-04), each beside "holder" in
 * another shell: duo (a context of its own, drawing), leaver (leaves without
 * mglDeleteContext), full (a fullscreen context: its render runs on after
 * mglSwitchDisplay), loop (mglMainLoop with an idle callback; the loop must
 * not hold the library).
 *
 * Cases for work that is NOT in these merge requests (several contexts at
 * once, lighting on the CPU, the panning flip) or for checks that found no
 * defect. On the merge requests every lit draw takes the shader path, so the
 * litcpu cases compare the shader with itself and pass -- except litcpu2,
 * which needs the CPU path and fails:
 *   twoside2, litcpu, litcpu2, litcpu3, litcpu4   S   CPU lighting
 *   multi, intruder                               R   several contexts
 *   pan                                           R   panning flip (ENV
 *                                                     MGLPanFlip=1)
 *   cache                                         S   CPU-painted canvas, then
 *   cachefast, cachedirect                        R   a GL clear: cache
 *                                                     coherency (no defect)
 *
 * A bitmap context on a 128 x 128 bitmap, friend of an 800 x 600 32-bit
 * screen (GLCompat's set-up); pixels read with p96ReadPixel. Each check
 * prints PASS or FAIL (NOTE lines are information); rc 0 when all passed,
 * 5 otherwise, 20 without a context.
 *
 * Build from libraryroot (m68k-amigaos-gcc, Picasso96 developer includes):
 *   make -f tests/Makefile_p3dtest.gcc P96INC=<Picasso96Develop>/Include
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <libraries/Picasso96.h>
#include <proto/Picasso96.h>
#include <proto/minigl.h>
#include <string.h>

#ifndef GL_ADD
#define GL_ADD 0x0104
#endif

#define TEMPLATE "CASE/M,ROUNDS/K/N,VERBOSE/S"
#define S 128

const char ver[] = "$VER: P3DTest 1.0 (18.11.2026)";
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *P96Base;

static struct Screen *scr;
static struct Window *win;
static struct BitMap *bm;
static struct RastPort rp;
static LONG passed, failed;
static LONG tol = 6;
static LONG rounds = 8;
static BOOL verbose;
static STRPTR *wanted;

/* --- helpers ---------------------------------------------------------------------- */

static BOOL Same(const char *a, const char *b)
{
    char x, y;

    for (;; a++, b++)
    {
        x = *a;
        y = *b;
        if (x >= 'A' && x <= 'Z')
            x = (char) (x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = (char) (y - 'A' + 'a');
        if (x != y)
            return FALSE;
        if (x == 0)
            return TRUE;
    }
}

static BOOL Selected(const char *name, BOOL safe)
{
    STRPTR *p;

    if (wanted == NULL)
        return safe;
    for (p = wanted; *p != NULL; p++)
        if (Same((const char *) *p, name) || (safe && Same((const char *) *p, "safe"))
            || Same((const char *) *p, "all"))
            return TRUE;
    return FALSE;
}

static void Count(BOOL ok)
{
    if (ok)
        passed++;
    else
        failed++;
}

static LONG Diff(LONG a, LONG b)
{
    return a > b ? a - b : b - a;
}

static ULONG Ticks(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return (ULONG) ds.ds_Days * 4320000UL + (ULONG) ds.ds_Minute * 3000UL + (ULONG) ds.ds_Tick;
}

static ULONG ReadRGB(struct RastPort *r, LONG x, LONG y)
{
    return p96ReadPixel(r, (UWORD) x, (UWORD) y) & 0xffffff;
}

static BOOL PixelIs(struct RastPort *r, LONG x, LONG y, float fr, float fg, float fb, LONG *got)
{
    ULONG px;
    LONG pr, pg, pb;

    px = ReadRGB(r, x, y);
    pr = (LONG) ((px >> 16) & 0xff);
    pg = (LONG) ((px >> 8) & 0xff);
    pb = (LONG) (px & 0xff);
    if (got != NULL)
    {
        got[0] = pr;
        got[1] = pg;
        got[2] = pb;
    }
    return (BOOL) (Diff(pr, (LONG) (fr * 255.0f + 0.49f)) <= tol && Diff(pg, (LONG) (fg * 255.0f + 0.49f)) <= tol
                   && Diff(pb, (LONG) (fb * 255.0f + 0.49f)) <= tol);
}

static void Want(const char *what, LONG x, LONG y, float r, float g, float b)
{
    LONG got[3];
    BOOL ok;

    ok = PixelIs(&rp, x, y, r, g, b, got);
    Count(ok);
    Printf("%s %-52s got %3ld %3ld %3ld  want %3ld %3ld %3ld\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what,
           got[0], got[1], got[2], (LONG) (r * 255.0f + 0.49f), (LONG) (g * 255.0f + 0.49f), (LONG) (b * 255.0f + 0.49f));
}

static void WantInt(const char *what, LONG got, LONG want)
{
    BOOL ok;

    ok = (BOOL) (got == want);
    Count(ok);
    Printf("%s %-52s got %ld, want %ld\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what, got, want);
}

static void WantBelow(const char *what, LONG got, LONG limit)
{
    BOOL ok;

    ok = (BOOL) (got < limit);
    Count(ok);
    Printf("%s %-52s got %ld, want < %ld\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what, got, limit);
}

static void Note(const char *what, LONG v)
{
    Printf("NOTE %-52s %ld\n", (LONG) what, v);
}

static void ClearErrors(void)
{
    int i;

    for (i = 0; i < 8 && glGetError() != GL_NO_ERROR; i++)
        ;
}

static void Begin(void)
{
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

static void Show(void)
{
    mglSwitchDisplay();
    if (win != NULL)
        BltBitMapRastPort(bm, 0, 0, win->RPort, win->BorderLeft, win->BorderTop, S, S, 0xc0);
}

/* eye space = window space: x right, y down (so object order TL,TR,BR,BL
 * is CLOCKWISE in GL's window coordinates: a back face) */
static void Ortho(void)
{
    glViewport(0, 0, S, S);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (GLdouble) S, (GLdouble) S, 0.0, -20.0, 20.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void Reset(void)
{
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    Ortho();
}

static void Nearest(void)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

static void TexQuad(void)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f); glVertex3f(0.0f, 0.0f, 0.0f);
    glTexCoord2f(1.0f, 0.0f); glVertex3f((GLfloat) S, 0.0f, 0.0f);
    glTexCoord2f(1.0f, 1.0f); glVertex3f((GLfloat) S, (GLfloat) S, 0.0f);
    glTexCoord2f(0.0f, 1.0f); glVertex3f(0.0f, (GLfloat) S, 0.0f);
    glEnd();
}

static GLuint GrayTex(GLubyte v)
{
    static GLubyte texels[4 * 4 * 4];
    GLuint t;
    int i;

    for (i = 0; i < 4 * 4; i++)
    {
        texels[i * 4 + 0] = v;
        texels[i * 4 + 1] = v;
        texels[i * 4 + 2] = v;
        texels[i * 4 + 3] = 255;
    }
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    return t;
}

/* --- null ------------------------------------------------------------------------- */

static void NullOne(GLenum fmt, const char *name)
{
    GLuint t;
    ULONG t0, dt;
    LONG x, y, bad;
    char what[64];
    GLenum err;

    Reset();
    ClearErrors();
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    t0 = Ticks();
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint) fmt, 64, 64, 0, fmt, GL_UNSIGNED_BYTE, NULL);
    dt = Ticks() - t0;
    err = glGetError();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Begin();
    TexQuad();
    Show();
    bad = 0;
    for (y = 4; y < S; y += 8)
        for (x = 4; x < S; x += 8)
            if (!PixelIs(&rp, x, y, 0.0f, 0.0f, 0.0f, NULL))
                bad++;
    strcpy(what, "null: 64x64 ");
    strcat(what, name);
    strcat(what, " NULL, pixels not black (of 256)");
    WantInt(what, bad, 0);
    strcpy(what, "null: ");
    strcat(what, name);
    strcat(what, " NULL, GL error");
    WantInt(what, (LONG) err, GL_NO_ERROR);
    Note("null: upload ticks (1/50 s)", (LONG) dt);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    if (fmt == GL_RGB)
    {
        /* GL samples alpha 1 from an RGB texture: under GL_MODULATE with a
         * white colour and the alpha test GREATER 0.5, its black texels
         * cover a white background; alpha 0 would discard them. */
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
        TexQuad();
        Show();
        glDisable(GL_ALPHA_TEST);
        Want("null: RGB NULL samples alpha 1 (black over white)", 64, 64, 0.0f, 0.0f, 0.0f);
    }
    glDeleteTextures(1, &t);
}

/* R: the sizes that took 16.5 s (RGB) and froze the machine (RGBA) on b519 */
static void NullBigCase(void)
{
    static const GLenum fmts[2] = { GL_RGB, GL_RGBA };
    GLuint t;
    ULONG t0, dt;
    GLenum err;
    int i;

    Reset();
    for (i = 0; i < 2; i++)
    {
        ClearErrors();
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        Nearest();
        t0 = Ticks();
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint) fmts[i], 2048, 2048, 0, fmts[i], GL_UNSIGNED_BYTE, NULL);
        dt = Ticks() - t0;
        err = glGetError();
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        Begin();
        TexQuad();
        Show();
        WantBelow(i ? "nullbig: 2048x2048 RGBA NULL, ticks (1/50 s)" : "nullbig: 2048x2048 RGB NULL, ticks (1/50 s)",
                  (LONG) dt, 25);
        WantInt("nullbig: GL error", (LONG) err, GL_NO_ERROR);
        Want("nullbig: texture black", 64, 64, 0.0f, 0.0f, 0.0f);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glDeleteTextures(1, &t);
    }
    glDisable(GL_TEXTURE_2D);
}

static void NullCase(void)
{
    NullOne(GL_RGB, "RGB");
    NullOne(GL_RGBA, "RGBA");
}

/* --- texleak ---------------------------------------------------------------------- */

static void TexRound(GLubyte *buf)
{
    GLuint t;

    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    glEnable(GL_TEXTURE_2D);
    Begin();
    TexQuad();
    Show();
    glDeleteTextures(1, &t);
    Begin();
    Show();
}

static void TexLeakCase(void)
{
    GLubyte *buf;
    LONG a0, a1, i;

    Reset();
    buf = (GLubyte *) AllocVec(256 * 256 * 4, MEMF_ANY | MEMF_CLEAR);
    if (buf == NULL)
        return;
    for (i = 0; i < 256 * 256 * 4; i++)
        buf[i] = (GLubyte) i;
    TexRound(buf);
    TexRound(buf);
    glFinish();
    a0 = (LONG) AvailMem(MEMF_ANY);
    for (i = 0; i < 20; i++)
        TexRound(buf);
    Begin();
    Show();
    glFinish();
    a1 = (LONG) AvailMem(MEMF_ANY);
    Note("texleak: free before 20 rounds", a0);
    Note("texleak: free after", a1);
    WantBelow("texleak: bytes lost over 20 x 256 KB textures", a0 - a1, 65536);
    FreeVec(buf);
    glDisable(GL_TEXTURE_2D);
}

/* --- enable ----------------------------------------------------------------------- */

static void EnableOne(GLenum cap, const char *name)
{
    char what[64];

    ClearErrors();
    glEnable(cap);
    strcpy(what, "enable: glEnable(");
    strcat(what, name);
    strcat(what, ") error");
    WantInt(what, (LONG) glGetError(), GL_NO_ERROR);
    strcpy(what, "enable: glIsEnabled(");
    strcat(what, name);
    strcat(what, ")");
    WantInt(what, (LONG) glIsEnabled(cap), GL_TRUE);
    glDisable(cap);
    strcpy(what, "enable: glDisable(");
    strcat(what, name);
    strcat(what, ") error");
    WantInt(what, (LONG) glGetError(), GL_NO_ERROR);
}

static void EnableCase(void)
{
    EnableOne(GL_NORMALIZE, "GL_NORMALIZE");
    EnableOne(GL_LINE_SMOOTH, "GL_LINE_SMOOTH");
}

/* --- quadline --------------------------------------------------------------------- */

static GLfloat qv[8 * 3];
static GLushort qi[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

static void QuadAt(GLfloat *v, GLfloat x, GLfloat y, GLfloat d)
{
    /* counter-clockwise in window space (a front face) */
    v[0] = x;     v[1] = y;     v[2] = 0.0f;
    v[3] = x;     v[4] = y + d; v[5] = 0.0f;
    v[6] = x + d; v[7] = y + d; v[8] = 0.0f;
    v[9] = x + d; v[10] = y;    v[11] = 0.0f;
}

static void QuadLineCase(void)
{
    Reset();
    QuadAt(qv, 8.5f, 8.5f, 48.0f);
    QuadAt(qv + 12, 72.5f, 72.5f, 48.0f);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, qv);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glColor4f(0.0f, 0.0f, 1.0f, 1.0f);
    Begin();
    glDrawElements(GL_QUADS, 4, GL_UNSIGNED_SHORT, qi);
    glDrawArrays(GL_QUADS, 4, 4);
    Show();
    Want("quadline: glDrawElements quad, centre (no diagonal)", 32, 32, 0.0f, 0.0f, 0.0f);
    Want("quadline: glDrawElements quad, left edge", 8, 32, 0.0f, 0.0f, 1.0f);
    Want("quadline: glDrawArrays quad, centre (no diagonal)", 96, 96, 0.0f, 0.0f, 0.0f);
    Want("quadline: glDrawArrays quad, top edge", 96, 72, 0.0f, 0.0f, 1.0f);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisableClientState(GL_VERTEX_ARRAY);
}

/* --- lighting set-up -------------------------------------------------------------- */

static void LightFromViewer(void)
{
    static GLfloat pos[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
    static GLfloat white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static GLfloat black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, black);
    glLightfv(GL_LIGHT0, GL_POSITION, pos);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_AMBIENT, black);
    glLightfv(GL_LIGHT0, GL_SPECULAR, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, white);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
}

/* GL_LIGHT1 on, black (GL's own defaults for lights 1-7, set anyway): GL's sum is
 * unchanged, but a second light sends the draw to the CPU lighting path. */
static BOOL s_cpulit = FALSE;
static BOOL s_dimlight = FALSE;
static int s_litmode = 0;   /* 1: directional, no colour material, two-sided, back faces; 2: as 1 with colour material */

static void DarkLight1(void)
{
    static GLfloat black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

    glLightfv(GL_LIGHT1, GL_AMBIENT, black);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, black);
    glLightfv(GL_LIGHT1, GL_SPECULAR, black);
    glEnable(GL_LIGHT1);
}

/* --- normarray -------------------------------------------------------------------- */

static GLfloat nav[12 * 3];
static GLfloat nan[12 * 3];

static void TwoTris(GLfloat *v, GLfloat x0, GLfloat y0, GLfloat x1, GLfloat y1)
{
    /* two counter-clockwise triangles (window space) covering the rectangle */
    GLfloat p[6][2];
    int i;

    p[0][0] = x0; p[0][1] = y0;
    p[1][0] = x0; p[1][1] = y1;
    p[2][0] = x1; p[2][1] = y1;
    p[3][0] = x0; p[3][1] = y0;
    p[4][0] = x1; p[4][1] = y1;
    p[5][0] = x1; p[5][1] = y0;
    for (i = 0; i < 6; i++)
    {
        v[i * 3 + 0] = p[i][0];
        v[i * 3 + 1] = p[i][1];
        v[i * 3 + 2] = 0.0f;
    }
}

static void NormArrayCase(void)
{
    int i;

    Reset();
    LightFromViewer();
    TwoTris(nav, 0.0f, 0.0f, 64.0f, 128.0f);
    TwoTris(nav + 18, 64.0f, 0.0f, 128.0f, 128.0f);
    for (i = 0; i < 6; i++)
    {
        nan[i * 3 + 0] = 0.0f; nan[i * 3 + 1] = 0.0f; nan[i * 3 + 2] = 1.0f;          /* facing the light */
        nan[18 + i * 3 + 0] = 1.0f; nan[18 + i * 3 + 1] = 0.0f; nan[18 + i * 3 + 2] = 0.0f; /* at 90 degrees */
    }
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, nav);
    glNormalPointer(GL_FLOAT, 0, nan);
    Begin();
    glDrawArrays(GL_TRIANGLES, 0, 12);
    Show();
    Want("normarray: glDrawArrays, normal to the light", 32, 64, 1.0f, 1.0f, 1.0f);
    Want("normarray: glDrawArrays, normal across the light", 96, 64, 0.0f, 0.0f, 0.0f);
    Begin();
    {
        static GLushort all[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
        glDrawElements(GL_TRIANGLES, 12, GL_UNSIGNED_SHORT, all);   /* both halves in ONE draw */
    }
    Show();
    Want("normarray: glDrawElements, normal to the light", 32, 64, 1.0f, 1.0f, 1.0f);
    Want("normarray: glDrawElements, normal across the light", 96, 64, 0.0f, 0.0f, 0.0f);
    Begin();
    {
        static GLushort all2[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
        glLockArrays(0, 12);
        glDrawElements(GL_TRIANGLES, 12, GL_UNSIGNED_SHORT, all2);
        glUnlockArrays();
    }
    Show();
    Want("normarray: locked glDrawElements, normal to the light", 32, 64, 1.0f, 1.0f, 1.0f);
    Want("normarray: locked glDrawElements, across the light", 96, 64, 0.0f, 0.0f, 0.0f);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
}

/* --- twoside ---------------------------------------------------------------------- */

static void TwoSideCase(void)
{
    static GLfloat red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static GLfloat green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };

    Reset();
    LightFromViewer();
    if (s_cpulit)
        DarkLight1();
    glLightModelf(GL_LIGHT_MODEL_TWO_SIDE, 1.0f);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, red);
    glMaterialfv(GL_BACK, GL_DIFFUSE, green);
    Begin();
    /* left: a FRONT face (counter-clockwise in window space), normal to the light */
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glVertex3f(0.0f, 128.0f, 0.0f);
    glVertex3f(64.0f, 128.0f, 0.0f);
    glVertex3f(64.0f, 0.0f, 0.0f);
    glEnd();
    /* right: a BACK face (clockwise); its normal points AWAY from the light, so
     * the flipped normal GL uses for the back faces it */
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(64.0f, 0.0f, 0.0f);
    glVertex3f(128.0f, 0.0f, 0.0f);
    glVertex3f(128.0f, 128.0f, 0.0f);
    glVertex3f(64.0f, 128.0f, 0.0f);
    glEnd();
    Show();
    Want("twoside: front face, front material", 32, 64, 1.0f, 0.0f, 0.0f);
    Want("twoside: back face, back material, flipped normal", 96, 64, 0.0f, 1.0f, 0.0f);

    /* the same two faces from a vertex array, one glDrawElements */
    {
        static GLfloat tv[8 * 3] = {
            0.0f, 0.0f, 0.0f,   0.0f, 128.0f, 0.0f,   64.0f, 128.0f, 0.0f,   64.0f, 0.0f, 0.0f,
            64.0f, 0.0f, 0.0f,  128.0f, 0.0f, 0.0f,   128.0f, 128.0f, 0.0f,  64.0f, 128.0f, 0.0f };
        static GLfloat tn[8 * 3] = {
            0, 0, 1,  0, 0, 1,  0, 0, 1,  0, 0, 1,
            0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1 };
        static GLushort ti[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, tv);
        glNormalPointer(GL_FLOAT, 0, tn);
        Begin();
        glDrawElements(GL_QUADS, 8, GL_UNSIGNED_SHORT, ti);
        Show();
        Want("twoside: glDrawElements front face", 32, 64, 1.0f, 0.0f, 0.0f);
        Want("twoside: glDrawElements back face", 96, 64, 0.0f, 1.0f, 0.0f);

        /* culling decides: GL_FRONT leaves the back face only, GL_BACK the front */
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);
        Begin();
        glDrawElements(GL_QUADS, 8, GL_UNSIGNED_SHORT, ti);
        Show();
        Want("twoside: cull GL_FRONT, front face gone", 32, 64, 0.0f, 0.0f, 0.0f);
        Want("twoside: cull GL_FRONT, back face drawn", 96, 64, 0.0f, 1.0f, 0.0f);
        glCullFace(GL_BACK);
        Begin();
        glDrawElements(GL_QUADS, 8, GL_UNSIGNED_SHORT, ti);
        Show();
        Want("twoside: cull GL_BACK, front face drawn", 32, 64, 1.0f, 0.0f, 0.0f);
        Want("twoside: cull GL_BACK, back face gone", 96, 64, 0.0f, 0.0f, 0.0f);
        glDisable(GL_CULL_FACE);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
    }
    glLightModelf(GL_LIGHT_MODEL_TWO_SIDE, 0.0f);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
}

/* --- litcpu ----------------------------------------------------------------------- */

/* A lit perspective grid: a positional light, specular, colour material, normals
 * that vary per vertex. Drawn once by the lit shader (one light) and once with a
 * black GL_LIGHT1 enabled as well, which adds nothing to GL's sum but sends the
 * draw to the CPU lighting path. The two pictures must agree. */
#define LC_N 16
#define LC_STEP 4
static ULONG lc_a[(S / LC_STEP) * (S / LC_STEP)];

static void LitGrid(void)
{
    int i, j, k;
    GLfloat x, y;

    for (j = 0; j < LC_N; j++)
    {
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= LC_N; i++)
            for (k = 0; k < 2; k++)
            {
                x = -1.0f + 2.0f * (GLfloat) i / LC_N;
                y = -1.0f + 2.0f * (GLfloat) (j + k) / LC_N;
                glColor3f(0.5f + 0.5f * x, 0.5f + 0.5f * y, 0.6f);
                glNormal3f(0.7f * x, 0.7f * y, 1.0f);
                glVertex3f(x, y, 0.0f);
            }
        glEnd();
    }
}

static void LitScene(BOOL cpu)
{
    static GLfloat lpos[4] = { 0.6f, 0.8f, 1.5f, 1.0f };
    static GLfloat la[4] = { 0.1f, 0.1f, 0.1f, 1.0f };
    static GLfloat ld[4] = { 0.9f, 0.9f, 0.8f, 1.0f };
    static GLfloat ls[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static GLfloat ms[4] = { 0.7f, 0.7f, 0.7f, 1.0f };
    static GLfloat gamb[4] = { 0.15f, 0.15f, 0.15f, 1.0f };
    static GLfloat black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

    Reset();
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-0.6, 0.6, -0.6, 0.6, 1.0, 10.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glLightfv(GL_LIGHT0, GL_POSITION, lpos);
    glLightfv(GL_LIGHT0, GL_AMBIENT, la);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, ld);
    glLightfv(GL_LIGHT0, GL_SPECULAR, ls);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, gamb);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, ms);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, black);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 16.0f);
    if (s_litmode != 1)
    {
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        glEnable(GL_COLOR_MATERIAL);
    }
    if (s_litmode != 0)
    {
        static GLfloat dir[4] = { 0.3f, 0.5f, 1.0f, 0.0f };
        static GLfloat fd[4] = { 0.8f, 0.6f, 0.4f, 1.0f };
        static GLfloat bd[4] = { 0.2f, 0.7f, 0.3f, 1.0f };
        static GLfloat fa[4] = { 0.3f, 0.2f, 0.1f, 1.0f };

        glLightfv(GL_LIGHT0, GL_POSITION, dir);
        glMaterialfv(GL_FRONT, GL_DIFFUSE, fd);
        glMaterialfv(GL_FRONT, GL_AMBIENT, fa);
        glMaterialfv(GL_BACK, GL_DIFFUSE, bd);
        glMaterialfv(GL_BACK, GL_AMBIENT, fa);
        glMaterialf(GL_BACK, GL_SHININESS, 40.0f);
        glLightModelf(GL_LIGHT_MODEL_TWO_SIDE, 1.0f);
    }
    glEnable(GL_NORMALIZE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    if (cpu)
        DarkLight1();
    if (s_dimlight)
    {
        static GLfloat dim[4] = { 0.0f, 0.0f, 0.3f, 1.0f };
        glLightfv(GL_LIGHT1, GL_DIFFUSE, dim);
    }
    glTranslatef(0.0f, 0.0f, -2.0f);
    Begin();
    if (s_litmode == 0)
        LitGrid();
    else
    {
        /* left half front faces; right half mirrored: clockwise, back faces */
        glPushMatrix();
        glTranslatef(-0.5f, 0.0f, 0.0f);
        glScalef(0.5f, 1.0f, 1.0f);
        LitGrid();
        glPopMatrix();
        glPushMatrix();
        glTranslatef(0.5f, 0.0f, 0.0f);
        glScalef(-0.5f, 1.0f, 1.0f);
        LitGrid();
        glPopMatrix();
    }
    Show();
    glLightModelf(GL_LIGHT_MODEL_TWO_SIDE, 0.0f);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_NORMALIZE);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    Ortho();
}

static void LitCpuCase(void)
{
    LONG x, y, n, worst, over, lit;
    ULONG a, b;
    LONG d;
    int c;

    LitScene(FALSE);
    n = 0;
    for (y = LC_STEP / 2; y < S; y += LC_STEP)
        for (x = LC_STEP / 2; x < S; x += LC_STEP)
            lc_a[n++] = ReadRGB(&rp, x, y);
    LitScene(TRUE);
    n = 0;
    worst = 0;
    over = 0;
    lit = 0;
    for (y = LC_STEP / 2; y < S; y += LC_STEP)
        for (x = LC_STEP / 2; x < S; x += LC_STEP)
        {
            a = lc_a[n++];
            b = ReadRGB(&rp, x, y);
            if (a != 0)
                lit++;
            for (c = 0; c < 24; c += 8)
            {
                d = Diff((LONG) ((a >> c) & 0xff), (LONG) ((b >> c) & 0xff));
                if (d > worst)
                    worst = d;
                if (d > 3)
                {
                    over++;
                    break;
                }
            }
        }
    if (s_dimlight)
    {
        /* GL_LIGHT1 dim blue: only the CPU path sees a second light */
        Note("litcpu2: samples differing (dim second light)", over);
        WantBelow("litcpu2: the second light shows (worst > 20)", 20 - worst, 0);
        return;
    }
    Note("litcpu: samples drawn (of 1024)", lit);
    Note("litcpu: worst channel difference shader vs CPU", worst);
    WantBelow("litcpu: samples differing by more than 3", over, 1);
    WantBelow("litcpu: picture empty?", 1024 - lit, 1024);
}

/* --- vbuf ------------------------------------------------------------------------- */

static void VbufCase(void)
{
    int i;
    GLenum err;

    Reset();
    ClearErrors();
    Begin();
    glColor4f(1.0f, 0.0f, 0.0f, 1.0f);
    glBegin(GL_TRIANGLES);
    /* 999 triangles across the left half, then the last one on the right */
    for (i = 0; i < 999; i++)
    {
        GLfloat y = (GLfloat) (i % 128);
        glVertex3f(0.0f, y, 0.0f);
        glVertex3f(0.0f, y + 1.0f, 0.0f);
        glVertex3f(60.0f, y + 1.0f, 0.0f);
    }
    glColor4f(0.0f, 1.0f, 0.0f, 1.0f);
    glVertex3f(70.0f, 10.0f, 0.0f);
    glVertex3f(70.0f, 120.0f, 0.0f);
    glVertex3f(125.0f, 120.0f, 0.0f);
    glEnd();
    err = glGetError();
    Show();
    WantInt("vbuf: 3000-vertex glBegin block, GL error", (LONG) err, GL_NO_ERROR);
    Want("vbuf: the block's last triangle (vertex 3000)", 80, 110, 0.0f, 1.0f, 0.0f);
    Want("vbuf: the block's first triangles", 4, 64, 1.0f, 0.0f, 0.0f);

    /* a lit block with a glNormal3f per vertex: the normal buffer grows too */
    LightFromViewer();
    ClearErrors();
    Begin();
    glBegin(GL_TRIANGLES);
    for (i = 0; i < 999; i++)
    {
        GLfloat y = (GLfloat) (i % 128);
        glNormal3f(1.0f, 0.0f, 0.0f);
        glVertex3f(0.0f, y, 0.0f);
        glNormal3f(1.0f, 0.0f, 0.0f);
        glVertex3f(0.0f, y + 1.0f, 0.0f);
        glNormal3f(1.0f, 0.0f, 0.0f);
        glVertex3f(60.0f, y + 1.0f, 0.0f);
    }
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(70.0f, 10.0f, 0.0f);
    glVertex3f(70.0f, 120.0f, 0.0f);
    glVertex3f(125.0f, 120.0f, 0.0f);
    glEnd();
    err = glGetError();
    Show();
    WantInt("vbuf: lit 3000-vertex block with normals, GL error", (LONG) err, GL_NO_ERROR);
    Want("vbuf: its last triangle lit by ITS normal", 80, 110, 1.0f, 1.0f, 1.0f);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);

    /* glArrayElement, 3000 of them in one block */
    {
        static GLfloat av[3 * 3];
        av[0] = 70.0f; av[1] = 10.0f;  av[2] = 0.0f;
        av[3] = 70.0f; av[4] = 120.0f; av[5] = 0.0f;
        av[6] = 125.0f; av[7] = 120.0f; av[8] = 0.0f;
        glEnableClientState(GL_VERTEX_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, av);
        glColor4f(0.0f, 0.0f, 1.0f, 1.0f);
        ClearErrors();
        Begin();
        glBegin(GL_TRIANGLES);
        for (i = 0; i < 1000; i++)
        {
            glArrayElement(0);
            glArrayElement(1);
            glArrayElement(2);
        }
        glEnd();
        err = glGetError();
        Show();
        glDisableClientState(GL_VERTEX_ARRAY);
        WantInt("vbuf: 3000 x glArrayElement in one block, GL error", (LONG) err, GL_NO_ERROR);
        Want("vbuf: the glArrayElement block drawn", 80, 110, 0.0f, 0.0f, 1.0f);
    }
}

/* vbuf2 (run alone, on a fresh context): what the growth must NOT do. An
 * array pointer the program never set still reads NULL after the buffers
 * grew (the placeholders move with the buffer), and glNormal3f between draws,
 * outside any block, grows nothing and keeps the current normal. */
static void Vbuf2Case(void)
{
    GLvoid *p0 = (GLvoid *) 1, *p1 = (GLvoid *) 1;
    GLfloat n[4];
    ULONG a0, a1;
    GLenum err;
    int i;

    Reset();
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p0);
    ClearErrors();
    Begin();
    glColor4f(1.0f, 0.0f, 0.0f, 1.0f);
    glBegin(GL_TRIANGLES);
    for (i = 0; i < 1000; i++)
    {
        GLfloat y = (GLfloat) (i % 128);
        glVertex3f(0.0f, y, 0.0f);
        glVertex3f(0.0f, y + 1.0f, 0.0f);
        glVertex3f(60.0f, y + 1.0f, 0.0f);
    }
    glEnd();
    Show();
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p1);
    if (p0 == NULL)
        WantInt("vbuf2: unset vertex array pointer after a grow is NULL", (LONG) (p1 == NULL), 1);
    else
        Note("vbuf2: vertex array pointer was set before, skipped", (LONG) p0);

    a0 = AvailMem(MEMF_ANY);
    for (i = 0; i < 5000; i++)
        glNormal3f(0.0f, 0.0f, 1.0f);
    glNormal3f(0.0f, 0.6f, 0.8f);
    err = glGetError();
    a1 = AvailMem(MEMF_ANY);
    glGetFloatv(GL_CURRENT_NORMAL, n);
    WantInt("vbuf2: 5001 glNormal3f outside a block, GL error", (LONG) err, GL_NO_ERROR);
    WantBelow("vbuf2: ... memory they took (bytes)", (LONG) (a0 > a1 ? a0 - a1 : 0), 65536);
    WantInt("vbuf2: ... current normal is the last one (y x 10)", (LONG) (n[1] * 10.0f + 0.5f), 6);
}

/* --- add -------------------------------------------------------------------------- */

static void AddCase(void)
{
    GLuint t0, t1;
    const char *ext;

    Reset();
    ext = (const char *) glGetString(GL_EXTENSIONS);
    WantInt("add: GL_EXT_texture_env_add advertised", (ext != NULL && strstr(ext, "GL_EXT_texture_env_add") != NULL) ? 1 : 0, 1);

    /* unit 0: 0.25, unit 1: 0.5 added */
    glActiveTextureARB(GL_TEXTURE0_ARB);
    t0 = GrayTex(64);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glActiveTextureARB(GL_TEXTURE1_ARB);
    t1 = GrayTex(128);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    Begin();
    glBegin(GL_QUADS);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 0.0f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 1.0f);
    glVertex3f(0.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 1.0f);
    glVertex3f(128.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 0.0f);
    glVertex3f(128.0f, 0.0f, 0.0f);
    glEnd();
    Show();
    Want("add: unit 1 GL_ADD (0.25 + 0.5)", 64, 64, 0.75f, 0.75f, 0.75f);
    /* the same with fog on, its factor 1 (start and end far beyond the quad):
     * the fogged unit-1 ADD shader, same colour */
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 100.0f);
    glFogf(GL_FOG_END, 200.0f);
    glEnable(GL_FOG);
    Begin();
    glBegin(GL_QUADS);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 0.0f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 1.0f);
    glVertex3f(0.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 1.0f);
    glVertex3f(128.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 0.0f);
    glVertex3f(128.0f, 0.0f, 0.0f);
    glEnd();
    Show();
    glDisable(GL_FOG);
    Want("add: unit 1 GL_ADD with fog (factor 1)", 64, 64, 0.75f, 0.75f, 0.75f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t1);
    glActiveTextureARB(GL_TEXTURE0_ARB);

    /* unit 0 alone, GL_ADD with the alpha test on: primary 0.25 + texel 0.25 */
    glBindTexture(GL_TEXTURE_2D, t0);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);
    glColor4f(0.25f, 0.25f, 0.25f, 1.0f);
    Begin();
    TexQuad();
    Show();
    Want("add: unit 0 GL_ADD with the alpha test (0.25 + 0.25)", 64, 64, 0.5f, 0.5f, 0.5f);
    /* the same flat-shaded (Zod's hit flash: GL_FLAT, glColor4ub, GL_GREATER 0) */
    glShadeModel(GL_FLAT);
    glAlphaFunc(GL_GREATER, 0.0f);
    Begin();
    TexQuad();
    Show();
    Want("add: unit 0 GL_ADD, alpha test, GL_FLAT (0.25 + 0.25)", 64, 64, 0.5f, 0.5f, 0.5f);
    /* GL_LESS 0.1 discards everything (alpha 1): the discard still works */
    glAlphaFunc(GL_LESS, 0.1f);
    Begin();
    TexQuad();
    Show();
    Want("add: unit 0 GL_ADD, GL_FLAT, GL_LESS 0.1 discards", 64, 64, 0.0f, 0.0f, 0.0f);
    glShadeModel(GL_SMOOTH);
    Begin();
    TexQuad();
    Show();
    Want("add: unit 0 GL_ADD, smooth, GL_LESS 0.1 discards", 64, 64, 0.0f, 0.0f, 0.0f);
    glAlphaFunc(GL_GREATER, 0.1f);
    glDisable(GL_ALPHA_TEST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t0);
}

static GLuint AlphaTex(GLubyte a)
{
    static GLubyte texels[4 * 4];
    GLuint t;
    int i;

    for (i = 0; i < 16; i++)
        texels[i] = a;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 4, 4, 0, GL_ALPHA, GL_UNSIGNED_BYTE, texels);
    return t;
}

static void MtexQuad(void)
{
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 0.0f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 0.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 0.0f, 1.0f);
    glVertex3f(0.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 1.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 1.0f);
    glVertex3f(128.0f, 128.0f, 0.0f);
    glMultiTexCoord2fARB(GL_TEXTURE0_ARB, 1.0f, 0.0f); glMultiTexCoord2fARB(GL_TEXTURE1_ARB, 1.0f, 0.0f);
    glVertex3f(128.0f, 0.0f, 0.0f);
    glEnd();
}

/* texswap: 16-bit texels honour GL_UNPACK_SWAP_BYTES; a negative sub-image
 * size is GL_INVALID_VALUE for them as for bytes. */
static void TexSwapCase(void)
{
    static GLubyte le[4 * 4 * 2];
    GLuint t;
    GLenum err;
    int i;

    Reset();
    for (i = 0; i < 16; i++)
    {
        le[i * 2 + 0] = 0x00;   /* 0x8000 little-endian: 0.5 */
        le[i * 2 + 1] = 0x80;
    }
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 4, 4, 0, GL_LUMINANCE, GL_UNSIGNED_SHORT, le);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Begin();
    TexQuad();
    Show();
    Want("texswap: LE 16-bit luminance with SWAP_BYTES = 0.5", 64, 64, 0.5f, 0.5f, 0.5f);
    ClearErrors();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, -1, 4, GL_LUMINANCE, GL_UNSIGNED_SHORT, le);
    err = glGetError();
    WantInt("texswap: 16-bit sub-image width -1: GL_INVALID_VALUE", (LONG) err, GL_INVALID_VALUE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t);
}

/* add2: the GL_ADD shapes that must NOT take the ADD shaders -- a lit
 * multitextured draw keeps its lighting, and an alpha-only texture (texels
 * stored white) gives GL's C = Cf under GL_ADD, on either unit. */
static void Add2Case(void)
{
    GLuint t0, t1;
    ULONG px;

    Reset();
    /* lit, unit 0 0.5 MODULATE, unit 1 0.5 GL_ADD: the ADD shader would draw
     * 0.5 + 0.5 = white and drop the light; lit it stays at most 0.25 */
    glActiveTextureARB(GL_TEXTURE0_ARB);
    t0 = GrayTex(128);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glActiveTextureARB(GL_TEXTURE1_ARB);
    t1 = GrayTex(128);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    LightFromViewer();
    Begin();
    MtexQuad();
    Show();
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    px = ReadRGB(&rp, 64, 64);
    WantBelow("add2: lit, unit 1 GL_ADD keeps the light (red)", (LONG) ((px >> 16) & 0xff), 100);
    glDeleteTextures(1, &t1);

    /* unit 1 alpha-only under GL_ADD: C = C0 = 0.5 (white texels would give 1) */
    t1 = AlphaTex(255);
    Begin();
    MtexQuad();
    Show();
    Want("add2: unit 1 GL_ADD, GL_ALPHA texture: C = C0", 64, 64, 0.5f, 0.5f, 0.5f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t1);
    glActiveTextureARB(GL_TEXTURE0_ARB);
    glDeleteTextures(1, &t0);

    /* unit 0 alpha-only under GL_ADD: C = Cf = 0.25 */
    t0 = AlphaTex(255);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    glColor4f(0.25f, 0.25f, 0.25f, 1.0f);
    Begin();
    TexQuad();
    Show();
    Want("add2: unit 0 GL_ADD, GL_ALPHA texture: C = Cf", 64, 64, 0.25f, 0.25f, 0.25f);
    /* ... and under the alpha test (the GL_ADD + alpha-test shaders' path) */
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);
    Begin();
    TexQuad();
    Show();
    glDisable(GL_ALPHA_TEST);
    Want("add2: unit 0 GL_ADD + alpha test, GL_ALPHA tex: C = Cf", 64, 64, 0.25f, 0.25f, 0.25f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t0);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

/* --- lscape: Landscape's terrain path, one feature at a time ---------------------- */

#define LSN 32
#define LSV (LSN + 1)
static GLfloat ls_v[LSV * LSV * 7];
static GLushort ls_i[LSN * LSN * 6];

static GLuint RgbaTex(GLubyte r, GLubyte g, GLubyte b)
{
    static GLubyte texels[4 * 4 * 4];
    GLuint t;
    int i;

    for (i = 0; i < 16; i++)
    {
        texels[i * 4 + 0] = r;
        texels[i * 4 + 1] = g;
        texels[i * 4 + 2] = b;
        texels[i * 4 + 3] = 255;
    }
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    return t;
}

static void LsDraw(int units, int lock, int landscape_seq, const char *what)
{
    if (landscape_seq)
    {
        /* Landscape's order: depth-only clear, a background quad with the
         * depth test off, then the terrain with GL_LEQUAL */
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);
        glActiveTextureARB(GL_TEXTURE1_ARB);
        glDisable(GL_TEXTURE_2D);
        glActiveTextureARB(GL_TEXTURE0_ARB);
        glDisable(GL_TEXTURE_2D);
        glDisableClientState(GL_VERTEX_ARRAY);
        glBegin(GL_QUADS);
        glColor4f(0.1f, 0.1f, 0.4f, 1.0f);
        glVertex3f(0.0f, 0.0f, 0.0f);
        glVertex3f(0.0f, 128.0f, 0.0f);
        glVertex3f(128.0f, 128.0f, 0.0f);
        glVertex3f(128.0f, 0.0f, 0.0f);
        glEnd();
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnable(GL_TEXTURE_2D);
        if (units == 2)
        {
            glActiveTextureARB(GL_TEXTURE1_ARB);
            glEnable(GL_TEXTURE_2D);
            glActiveTextureARB(GL_TEXTURE0_ARB);
        }
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
    }
    else
        Begin();
    if (lock)
        glLockArrays(0, LSV * LSV);
    glDrawElements(GL_TRIANGLES, LSN * LSN * 6, GL_UNSIGNED_SHORT, ls_i);
    if (lock)
        glUnlockArrays();
    Show();
    Want(what, 64, 64, 1.0f, 0.0f, 0.0f);
    glDisable(GL_DEPTH_TEST);
}

/* Pixels with red above half in a box: wireframe pictures are compared by count. */
static LONG CountRed(LONG x0, LONG y0, LONG x1, LONG y1)
{
    LONG x, y, n = 0;

    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            if (((ReadRGB(&rp, x, y) >> 16) & 0xff) > 128)
                n++;
    return n;
}

/* got within pct percent of want (and want not empty) */
static void WantClose(const char *what, LONG got, LONG want, LONG pct)
{
    BOOL ok;

    ok = (BOOL) (want > 0 && Diff(got, want) * 100 <= want * pct);
    Count(ok);
    Printf("%s %-52s got %ld, want %ld (+-%ld %%)\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what, got, want, pct);
}

/* glPolygonMode GL_LINE over locked draws (d_DrawWireframeLocked): the
 * picture must equal the same draw unlocked. A lock wider than one gather
 * splits into runs whose first vertex is not 0; a narrow lock may start
 * anywhere. */
static void LsWire(const GLushort *idx, int count, int lockfirst, int locksize, LONG y0, LONG y1, const char *what)
{
    LONG unlocked, locked;
    char name[64];

    Begin();
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, idx);
    Show();
    unlocked = CountRed(0, y0, S, y1);
    Begin();
    glLockArrays(lockfirst, locksize);
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, idx);
    glUnlockArrays();
    Show();
    locked = CountRed(0, y0, S, y1);
    strcpy(name, "lscape: wire, ");
    strcat(name, what);
    WantClose(name, locked, unlocked, 0);
}

static void LscapeCase(void)
{
    GLuint t0, t1;
    int i, j;
    GLushort *ip;

    Reset();
    for (j = 0; j < LSV; j++)
        for (i = 0; i < LSV; i++)
        {
            GLfloat *p = &ls_v[(j * LSV + i) * 7];

            p[0] = (GLfloat) i * 4.0f;
            p[1] = (GLfloat) j * 4.0f;
            p[2] = -1.0f;
            p[3] = (GLfloat) i / 8.0f;
            p[4] = (GLfloat) j / 8.0f;
            p[5] = (GLfloat) i / (GLfloat) LSN;
            p[6] = (GLfloat) j / (GLfloat) LSN;
        }
    ip = ls_i;
    for (j = 0; j < LSN; j++)
        for (i = 0; i < LSN; i++)
        {
            GLushort a = (GLushort) (j * LSV + i);
            GLushort b = (GLushort) (a + 1);
            GLushort c = (GLushort) (a + LSV);
            GLushort d = (GLushort) (c + 1);

            *ip++ = a; *ip++ = c; *ip++ = b;
            *ip++ = b; *ip++ = c; *ip++ = d;
        }

    glActiveTextureARB(GL_TEXTURE0_ARB);
    t0 = RgbaTex(255, 0, 0);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glActiveTextureARB(GL_TEXTURE1_ARB);
    t1 = RgbaTex(255, 255, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glActiveTextureARB(GL_TEXTURE0_ARB);

    glVertexPointer(3, GL_FLOAT, 28, ls_v);
    glEnableClientState(GL_VERTEX_ARRAY);
    glClientActiveTextureARB(GL_TEXTURE0_ARB);
    glTexCoordPointer(2, GL_FLOAT, 28, ls_v + 3);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTextureARB(GL_TEXTURE1_ARB);
    glTexCoordPointer(2, GL_FLOAT, 28, ls_v + 5);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTextureARB(GL_TEXTURE0_ARB);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

    glActiveTextureARB(GL_TEXTURE0_ARB);
    glBindTexture(GL_TEXTURE_2D, t0);
    glEnable(GL_TEXTURE_2D);
    LsDraw(1, 0, 0, "lscape: 1 unit, unlocked");
    LsDraw(1, 1, 0, "lscape: 1 unit, locked 1089");
    glActiveTextureARB(GL_TEXTURE1_ARB);
    glBindTexture(GL_TEXTURE_2D, t1);
    glEnable(GL_TEXTURE_2D);
    glActiveTextureARB(GL_TEXTURE0_ARB);
    LsDraw(2, 0, 0, "lscape: 2 units, unlocked");
    LsDraw(2, 1, 0, "lscape: 2 units, locked 1089");
    LsDraw(2, 1, 1, "lscape: 2 units, locked, Landscape's sequence");
    LsDraw(1, 1, 1, "lscape: 1 unit, locked, Landscape's sequence");

    /* wireframe, one unit (unit 1 is off after the call above) */
    glDisable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    LsWire(ls_i, LSN * LSN * 6, 0, LSV * LSV, 100, S, "wide lock, rows of run 2");
    LsWire(ls_i, LSN * LSN * 6, 0, LSV * LSV, 0, 60, "wide lock, rows of run 1");
    /* rows 2..20 of cells use vertices of rows 2..21: a narrow lock from row 2 */
    LsWire(ls_i + 2 * LSN * 6, 19 * LSN * 6, 2 * LSV, 20 * LSV, 8, 84, "narrow lock from 66");
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glActiveTextureARB(GL_TEXTURE1_ARB);
    glDisable(GL_TEXTURE_2D);
    glClientActiveTextureARB(GL_TEXTURE1_ARB);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTextureARB(GL_TEXTURE0_ARB);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glActiveTextureARB(GL_TEXTURE0_ARB);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDeleteTextures(1, &t0);
    glDeleteTextures(1, &t1);
}

/* --- cache ------------------------------------------------------------------------ */

static void CacheCase(void)
{
    LONG x, y, bad, i;

    Reset();
    for (i = 0; i < 3; i++)
    {
        /* the CPU paints the canvas grey (cached lines), then GL clears it blue */
        SetAPen(&rp, 0);
        p96RectFill(&rp, 0, 0, S - 1, S - 1, 0x808080);
        for (y = 0; y < S; y += 4)
            for (x = 0; x < S; x += 16)
                (void) ReadRGB(&rp, x, y);        /* and reads it, so the lines are in the cache */
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        Show();
        bad = 0;
        for (y = 2; y < S; y += 4)
            for (x = 2; x < S; x += 4)
                if (!PixelIs(&rp, x, y, 0.0f, 0.0f, 1.0f, NULL))
                    bad++;
        WantInt("cache: CPU-painted canvas, GL clear: pixels not blue", bad, 0);
    }
}

/* --- solo cases: contexts of their own -------------------------------------------- */

static LONG SubmitTasks(void)
{
    struct Node *n;
    LONG count;

    count = 0;
    Forbid();
    for (n = SysBase->TaskWait.lh_Head; n->ln_Succ != NULL; n = n->ln_Succ)
        if (n->ln_Name != NULL && strcmp(n->ln_Name, "MiniGL submit") == 0)
            count++;
    for (n = SysBase->TaskReady.lh_Head; n->ln_Succ != NULL; n = n->ln_Succ)
        if (n->ln_Name != NULL && strcmp(n->ln_Name, "MiniGL submit") == 0)
            count++;
    Permit();
    return count;
}

static LONG SigsUsed(void)
{
    ULONG m;
    LONG n;

    m = FindTask(NULL)->tc_SigAlloc;
    for (n = 0; m != 0; m >>= 1)
        n += (LONG) (m & 1);
    return n;
}

static void CtxLeakCase(void)
{
    struct BitMap *b2;
    LONG a0, a1, s0, s1, k0, k1, i;
    GLuint t;

    a0 = (LONG) AvailMem(MEMF_ANY);
    s0 = SigsUsed();
    k0 = SubmitTasks();
    for (i = 0; i < rounds; i++)
    {
        b2 = AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap);
        if (b2 == NULL)
            break;
        if (!mglCreateContextFromBitMap(b2))
        {
            Printf("ctxleak: round %ld: no context\n", i);
            FreeBitMap(b2);
            break;
        }
        Reset();
        t = GrayTex(200);
        glEnable(GL_TEXTURE_2D);
        Begin();
        TexQuad();
        mglSwitchDisplay();
        glDeleteTextures(1, &t);
        mglDeleteContext();
        FreeBitMap(b2);
    }
    a1 = (LONG) AvailMem(MEMF_ANY);
    s1 = SigsUsed();
    k1 = SubmitTasks();
    Note("ctxleak: rounds", i);
    WantInt("ctxleak: rounds completed", i, rounds);
    WantBelow("ctxleak: bytes lost over all rounds", a0 - a1, 4096);
    WantInt("ctxleak: signals of this task gained", s1 - s0, 0);
    WantInt("ctxleak: 'MiniGL submit' tasks left", k1 - k0, 0);
}

/* the canvas in fast RAM (P96 BMF_USERPRIVATE): CPU-cacheable on Emu68 */
static void CacheFastCase(void)
{
    struct BitMap *b2;
    struct RastPort r2;
    LONG x, y, bad, i;

    b2 = p96AllocBitMap(S, S, 32, BMF_USERPRIVATE | BMF_CLEAR, NULL, RGBFB_B8G8R8A8);
    if (b2 == NULL)
    {
        Printf("SKIP cachefast: no fast-RAM bitmap\n");
        return;
    }
    InitRastPort(&r2);
    r2.BitMap = b2;
    if (!mglCreateContextFromBitMap(b2))
    {
        Printf("SKIP cachefast: no context on a fast-RAM bitmap\n");
        p96FreeBitMap(b2);
        return;
    }
    Reset();
    for (i = 0; i < 3; i++)
    {
        p96RectFill(&r2, 0, 0, S - 1, S - 1, 0x808080);
        for (y = 0; y < S; y += 4)
            for (x = 0; x < S; x += 16)
                (void) ReadRGB(&r2, x, y);
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        mglSwitchDisplay();
        bad = 0;
        for (y = 2; y < S; y += 4)
            for (x = 2; x < S; x += 4)
                if (!PixelIs(&r2, x, y, 0.0f, 0.0f, 1.0f, NULL))
                    bad++;
        WantInt("cachefast: fast-RAM canvas, GL clear: pixels not blue", bad, 0);
    }
    mglDeleteContext();
    p96FreeBitMap(b2);
}

/* the CPU writes and reads the canvas memory ITSELF (inside a CGX lock), as a
 * host that composites a GL frame does -- no P96 call that might flush */
static LONG DirectNotBlue(struct BitMap *b, ULONG fill)
{
    struct RenderInfo ri;
    ULONG base, bprow;
    LONG lock;
    LONG x, y, bad;
    volatile ULONG *row;

    bad = 0;
    lock = p96LockBitMap(b, (UBYTE *) &ri, sizeof(ri));
    if (lock == 0)
        return -1;
    base = (ULONG) ri.Memory;
    bprow = (ULONG) (UWORD) ri.BytesPerRow;
    for (y = 0; y < S; y++)
    {
        row = (volatile ULONG *) (base + (ULONG) y * bprow);
        for (x = 0; x < S; x++)
        {
            if (fill != 0)
                row[x] = fill;
            else if ((row[x] & 0xffffff00UL) != 0xff000000UL)   /* B,G,R,A: blue first */
                bad++;
        }
    }
    p96UnlockBitMap(b, lock);
    return bad;
}

static void CacheDirectCase(void)
{
    struct BitMap *b2;
    LONG i, bad;

    b2 = p96AllocBitMap(S, S, 32, BMF_USERPRIVATE | BMF_CLEAR, NULL, RGBFB_B8G8R8A8);
    if (b2 == NULL || !mglCreateContextFromBitMap(b2))
    {
        Printf("SKIP cachedirect: no fast-RAM bitmap or context\n");
        if (b2 != NULL)
            p96FreeBitMap(b2);
        return;
    }
    Reset();
    for (i = 0; i < 3; i++)
    {
        (void) DirectNotBlue(b2, 0x808080ffUL);   /* grey, written by the CPU */
        (void) DirectNotBlue(b2, 0);              /* and read: the lines are cached now */
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        mglSwitchDisplay();
        bad = DirectNotBlue(b2, 0);
        WantInt("cachedirect: CPU reads of the GL frame not blue", bad, 0);
    }
    mglDeleteContext();
    p96FreeBitMap(b2);
}

/* window contexts: an adopted window, grown; and a GimmeZeroZero one */
static BOOL WinPixel(struct Window *w, LONG x, LONG y, float r, float g, float b)
{
    return PixelIs(w->RPort, x, y, r, g, b, NULL);
}

static void WindowCase(void)
{
    struct Window *w;
    LONG ix, iy;
    BOOL ok;

    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG) scr, WA_Left, 300, WA_Top, 60,
                       WA_InnerWidth, S, WA_InnerHeight, S, WA_Title, (ULONG) "P3D window",
                       WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_MaxWidth, 600, WA_MaxHeight, 500,
                       TAG_DONE);
    if (w == NULL)
        return;
    if (!mglCreateContextFromWindow(w))
    {
        Printf("SKIP window: no context\n");
        CloseWindow(w);
        return;
    }
    Reset();
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    mglSwitchDisplay();
    ix = w->BorderLeft;
    iy = w->BorderTop;
    ok = WinPixel(w, ix + 64, iy + 64, 1.0f, 0.0f, 0.0f);
    Count(ok);
    Printf("%s window: frame inside the window\n", (LONG) (ok ? "PASS" : "FAIL"));

    /* grown by 64 x 64; the context stays 128 x 128 */
    ChangeWindowBox(w, w->LeftEdge, w->TopEdge, w->Width + 64, w->Height + 64);
    Delay(25);
    SetAPen(w->RPort, 0);
    RectFill(w->RPort, ix, iy, w->Width - w->BorderRight - 1, w->Height - w->BorderBottom - 1);
    {
        ULONG bg = ReadRGB(w->RPort, ix + 160, iy + 160);

        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        mglSwitchDisplay();
        ok = WinPixel(w, ix + 64, iy + 64, 0.0f, 1.0f, 0.0f);
        Count(ok);
        Printf("%s window grown: the frame drawn\n", (LONG) (ok ? "PASS" : "FAIL"));
        ok = (BOOL) (ReadRGB(w->RPort, ix + 160, iy + 160) == bg);
        Count(ok);
        Printf("%s window grown: beyond the frame untouched (no read past the bitmap)\n",
               (LONG) (ok ? "PASS" : "FAIL"));
    }
    mglDeleteContext();
    CloseWindow(w);

    /* GimmeZeroZero: its RastPort is the inner area */
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG) scr, WA_Left, 300, WA_Top, 60,
                       WA_InnerWidth, S, WA_InnerHeight, S, WA_Title, (ULONG) "P3D GZZ",
                       WA_DragBar, TRUE, WA_GimmeZeroZero, TRUE, TAG_DONE);
    if (w == NULL)
        return;
    if (!mglCreateContextFromWindow(w))
    {
        Printf("SKIP window gzz: no context\n");
        CloseWindow(w);
        return;
    }
    Reset();
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    mglSwitchDisplay();
    ok = WinPixel(w, 1, 1, 0.0f, 0.0f, 1.0f);
    Count(ok);
    Printf("%s window gzz: the frame's top-left corner at the inner (1,1)\n", (LONG) (ok ? "PASS" : "FAIL"));
    ok = WinPixel(w, S - 2, S - 2, 0.0f, 0.0f, 1.0f);
    Count(ok);
    Printf("%s window gzz: the frame's bottom-right corner at the inner (126,126)\n", (LONG) (ok ? "PASS" : "FAIL"));
    mglDeleteContext();
    CloseWindow(w);
}

/* keep: 0 = a refusal is fine, else orange; 1 = must give a context (the
 * alpha-first layouts: drawn in the old B,G,R,A order, colours noted only) */
static void BmFmtOne(RGBFTYPE fmt, ULONG depth, const char *name, BOOL keep)
{
    struct BitMap *b2;
    struct RastPort r2;
    char what[72];
    LONG got[3];
    BOOL ok;

    b2 = p96AllocBitMap(S, S, depth, BMF_CLEAR, NULL, fmt);
    strcpy(what, "bmfmt: ");
    strcat(what, name);
    if (b2 == NULL)
    {
        Printf("SKIP %-52s (no such bitmap)\n", (LONG) what);
        return;
    }
    InitRastPort(&r2);
    r2.BitMap = b2;
    if (!mglCreateContextFromBitMap(b2))
    {
        strcat(what, keep ? ": refused" : ": refused (fine)");
        Count(!keep);
        Printf("%s %s\n", (LONG) (keep ? "FAIL" : "PASS"), (LONG) what);
        p96FreeBitMap(b2);
        return;
    }
    Reset();
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor4f(1.0f, 0.5f, 0.0f, 1.0f);
    glBegin(GL_QUADS);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glVertex3f(0.0f, 128.0f, 0.0f);
    glVertex3f(128.0f, 128.0f, 0.0f);
    glVertex3f(128.0f, 0.0f, 0.0f);
    glEnd();
    mglSwitchDisplay();
    if (depth == 16)
        tol = 12;
    ok = PixelIs(&r2, 64, 64, 1.0f, 0.5f, 0.0f, got);
    tol = 6;
    if (keep)
    {
        strcat(what, ": context made, colours as before");
        Count(TRUE);
        Printf("PASS %-52s got %3ld %3ld %3ld\n", (LONG) what, got[0], got[1], got[2]);
        mglDeleteContext();
        p96FreeBitMap(b2);
        return;
    }
    strcat(what, ": orange");
    Count(ok);
    Printf("%s %-52s got %3ld %3ld %3ld  want 255 128 0\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what,
           got[0], got[1], got[2]);
    {
        GLubyte px[4] = { 0, 0, 0, 0 };

        glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        ok = (BOOL) (Diff(px[0], 255) <= 12 && Diff(px[1], 128) <= 12 && Diff(px[2], 0) <= 12);
        strcpy(what, "bmfmt: ");
        strcat(what, name);
        strcat(what, ": glReadPixels orange");
        Count(ok);
        Printf("%s %-52s got %3ld %3ld %3ld  want 255 128 0\n", (LONG) (ok ? "PASS" : "FAIL"), (LONG) what,
               (LONG) px[0], (LONG) px[1], (LONG) px[2]);
    }
    mglDeleteContext();
    p96FreeBitMap(b2);
}

static void BmFmtCase(void)
{
    BmFmtOne(RGBFB_B8G8R8A8, 32, "B8G8R8A8", FALSE);
    BmFmtOne(RGBFB_R8G8B8A8, 32, "R8G8B8A8", FALSE);
    BmFmtOne(RGBFB_A8R8G8B8, 32, "A8R8G8B8", TRUE);
    BmFmtOne(RGBFB_A8B8G8R8, 32, "A8B8G8R8", TRUE);
    BmFmtOne(RGBFB_R5G6B5PC, 16, "R5G6B5PC", FALSE);
    BmFmtOne(RGBFB_B5G6R5PC, 16, "B5G6R5PC", FALSE);
    BmFmtOne(RGBFB_R5G6B5, 16, "R5G6B5 (big-endian)", FALSE);
}

static void MultiCase(void)
{
    struct BitMap *b2;
    GLcontext second;

    b2 = AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap);
    if (b2 == NULL)
        return;
    second = (GLcontext) MiniGLDispatch->MGLCreateContextFromBitMap(b2);
    Note("multi: second context while one exists (0 = refused)", (LONG) (second != NULL));
    Count(TRUE);
    Printf("PASS multi: the library survived a second create\n");
    if (second != NULL)
        MiniGLDispatch->MGLDeleteContext(second);
    FreeBitMap(b2);
}

/* --- two programs (run on a FIXED shell only) ------------------------------------ */

/* R: keeps the main context and draws ~12 s of frames, checking each one */
static void HolderCase(void)
{
    LONG i, bad;

    bad = 0;
    for (i = 0; i < 120; i++)
    {
        float c = (i & 1) ? 1.0f : 0.0f;

        if ((*MiniGLDispatch->currentContext) == NULL)
        {
            Printf("holder: frame %ld: the current context is GONE\n", i);
            bad++;
            break;
        }
        glClearColor(c, 0.0f, 1.0f - c, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glBegin(GL_TRIANGLES);
        glVertex3f(96.0f, 96.0f, 0.0f);
        glVertex3f(96.0f, 128.0f, 0.0f);
        glVertex3f(128.0f, 96.0f, 0.0f);
        glEnd();
        Show();
        if (!PixelIs(&rp, 64, 64, c, 0.0f, 1.0f - c, NULL) || !PixelIs(&rp, 100, 100, 1.0f, 1.0f, 1.0f, NULL))
            bad++;
        Delay(5);
    }
    Note("holder: frames drawn", i);
    WantInt("holder: frames wrong while another program meddled", bad, 0);
}

/* R: a second program WITH its own context, drawing while the holder draws
 * (several contexts): green/yellow frames on its own bitmap, ~8 s */
static void DuoCase(void)
{
    struct BitMap *b2;
    struct RastPort r2;
    LONG i, bad;

    b2 = AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap);
    if (b2 == NULL)
        return;
    InitRastPort(&r2);
    r2.BitMap = b2;
    if (!mglCreateContextFromBitMap(b2))
    {
        WantInt("duo: a context of its own", 0, 1);
        FreeBitMap(b2);
        return;
    }
    WantInt("duo: a context of its own", 1, 1);
    Reset();
    bad = 0;
    for (i = 0; i < 80; i++)
    {
        float c = (i & 1) ? 1.0f : 0.0f;

        glClearColor(c, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glColor4f(0.0f, 0.0f, 1.0f, 1.0f);
        glBegin(GL_TRIANGLES);
        glVertex3f(0.0f, 0.0f, 0.0f);
        glVertex3f(0.0f, 32.0f, 0.0f);
        glVertex3f(32.0f, 0.0f, 0.0f);
        glEnd();
        mglSwitchDisplay();
        if (!PixelIs(&r2, 64, 64, c, 1.0f, 0.0f, NULL) || !PixelIs(&r2, 4, 4, 0.0f, 0.0f, 1.0f, NULL))
            bad++;
        Delay(5);
    }
    Note("duo: frames drawn", i);
    WantInt("duo: its own frames wrong while the holder drew", bad, 0);
    mglDeleteContext();
    FreeBitMap(b2);
}

/* R: another program: may not make a context, may not delete the holder's,
 * and its open/close must not clear the holder's pointer */
static void IntruderCase(void)
{
    struct BitMap *b2;
    GLcontext mine;
    GLcontext before;

    b2 = AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap);
    if (b2 == NULL)
        return;
    before = (*MiniGLDispatch->currentContext);
    mine = (GLcontext) mglCreateContextFromBitMap(b2);
    Note("intruder: the holder's context seen (1 = yes)", (LONG) (before != NULL));
    WantInt("intruder: a second context refused", (LONG) (mine == NULL), 1);
    if (mine != NULL)
        mglDeleteContext();
    else
    {
        mglDeleteContext();                       /* would delete the holder's */
        WantInt("intruder: the holder's pointer back after a refused delete",
                (LONG) ((*MiniGLDispatch->currentContext) == before), 1);
    }
    FreeBitMap(b2);
}

/* R: the panning flip (fullscreen, 2 buffers, ENV MGLPanFlip=1): the program
 * reads both halves of its own screen after each present */
static void PanCase(void)
{
    struct Window *w;
    struct RastPort *srp;
    LONG i;
    static const float col[4][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 0 } };

    mglChooseNumberOfBuffers(2);
    if (!mglCreateContext(0, 0, 640, 480))
    {
        WantInt("pan: a fullscreen context", 0, 1);
        return;
    }
    w = (struct Window *) mglGetWindowHandle();
    Printf("pan: window %lx screen %ld x %ld\n", (ULONG) w, w ? (LONG) w->WScreen->Width : 0L,
           w ? (LONG) w->WScreen->Height : 0L);
    if (w == NULL)
    {
        mglDeleteContext();
        return;
    }
    srp = &w->WScreen->RastPort;
    for (i = 0; i < 6; i++)
    {
        glClearColor(col[i & 3][0], col[i & 3][1], col[i & 3][2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        mglSwitchDisplay();
        Printf("pan: frame %ld (r %ld g %ld b %ld): top %06lx bottom %06lx, RyOffset %ld\n", i,
               (LONG) (col[i & 3][0] * 255), (LONG) (col[i & 3][1] * 255), (LONG) (col[i & 3][2] * 255),
               ReadRGB(srp, 100, 100), ReadRGB(srp, 100, 580),
               (LONG) w->WScreen->ViewPort.RasInfo->RyOffset);
    }
    mglDeleteContext();
}

/* R: a fullscreen context (single-buffered, the default: its render runs on
 * after mglSwitchDisplay) drawing 150 frames, ~10 s. Run beside "holder":
 * with two contexts the other program's present must not overlap this one's
 * render. Reports the frames and the GL error at the end. */
static void FullCase(void)
{
    LONG i;
    GLenum err;

    if (!mglCreateContext(0, 0, 640, 480))
    {
        WantInt("full: a fullscreen context", 0, 1);
        return;
    }
    Reset();
    glViewport(0, 0, 640, 480);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 640.0, 480.0, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    for (i = 0; i < 150; i++)
    {
        float c = (float)(i % 3) * 0.5f;

        glClearColor(c, 0.2f, 1.0f - c, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glBegin(GL_TRIANGLES);
        glVertex3f(100.0f + (GLfloat)(i * 2), 100.0f, 0.0f);
        glVertex3f(100.0f + (GLfloat)(i * 2), 380.0f, 0.0f);
        glVertex3f(400.0f + (GLfloat)(i * 2), 240.0f, 0.0f);
        glEnd();
        mglSwitchDisplay();
        Delay(3);
    }
    err = glGetError();
    Note("full: frames drawn", i);
    WantInt("full: GL error after the frames", (LONG)err, GL_NO_ERROR);
    mglDeleteContext();
}

/* R: mglMainLoop in a window context of its own, its idle callback drawing
 * 150 frames and then calling mglExit. Run beside "holder": the loop must not
 * hold the library for its whole run (the holder would stall), and its own
 * flushes must not overlap the holder's calls. */
static LONG s_loop_frames;

static void LoopIdle(void)
{
    float c = (float)(s_loop_frames % 2);

    glClearColor(c, 0.5f, 1.0f - c, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    mglSwitchDisplay();
    Delay(3);
    if (++s_loop_frames >= 150)
        mglExit();
}

static void LoopCase(void)
{
    GLenum err;

    mglChooseWindowMode(GL_TRUE);
    if (!mglCreateContext(20, 20, 160, 120))
    {
        WantInt("loop: a window context", 0, 1);
        return;
    }
    s_loop_frames = 0;
    mglIdleFunc(LoopIdle);
    mglMainLoop();
    err = glGetError();
    Note("loop: frames drawn by the idle callback", s_loop_frames);
    WantInt("loop: frames", s_loop_frames, 150);
    WantInt("loop: GL error after the loop", (LONG)err, GL_NO_ERROR);
    mglDeleteContext();
}

/* swapset / swapcheck (run one after the other, the library held between
 * them): swapset turns GL_UNPACK_SWAP_BYTES on and leaves; swapcheck, a
 * program that never touches it, uploads a big-endian 16-bit luminance
 * 0x8000 and must read 0.5. A library that keeps the setting for the library
 * instead of the context hands swapcheck 0x0080 (black). */
static void SwapSetCase(void)
{
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
    WantInt("swapset: GL_UNPACK_SWAP_BYTES set, GL error", (LONG)glGetError(), GL_NO_ERROR);
}

static void SwapCheckCase(void)
{
    static GLubyte be[4 * 4 * 2];
    GLuint t;
    int i;

    Reset();
    for (i = 0; i < 16; i++)
    {
        be[i * 2 + 0] = 0x80;   /* 0x8000 big-endian: 0.5 */
        be[i * 2 + 1] = 0x00;
    }
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    Nearest();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 4, 4, 0, GL_LUMINANCE, GL_UNSIGNED_SHORT, be);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Begin();
    TexQuad();
    Show();
    Want("swapcheck: BE 16-bit luminance, swap never set = 0.5", 64, 64, 0.5f, 0.5f, 0.5f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &t);
}

/* xdelete / xdeletew: a fullscreen (or window) context, drawn in this task,
 * is deleted from ANOTHER process -- the submit task belongs to this task, so
 * the delete must not wait for it. Then a new context of the same kind is
 * made, drawn and deleted normally, to show the library still works. A delete
 * that hangs is reported after ten seconds (the other process stays stuck). */
static struct Task *s_xd_main;
static GLcontext s_xd_ctx;
static volatile LONG s_xd_done;

static void XDeleteEntry(void)
{
    MiniGLDispatch->MGLDeleteContext(s_xd_ctx);
    Forbid();               /* the flag and the signal before this process ends */
    s_xd_done = 1;
    Signal(s_xd_main, SIGBREAKF_CTRL_F);
}

static BOOL XMake(BOOL window)
{
    if (window)
        mglChooseWindowMode(GL_TRUE);
    return (BOOL)(mglCreateContext(window ? 40 : 0, window ? 40 : 0, window ? 320 : 640,
                                   window ? 240 : 480) != NULL);
}

static void XFrames(int n)
{
    int i;

    Reset();
    glViewport(0, 0, 320, 240);
    for (i = 0; i < n; i++)
    {
        glClearColor((float)(i & 1), 0.3f, 0.6f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        mglSwitchDisplay();
        Delay(2);
    }
}

static void XDeleteCase(BOOL window)
{
    const char *kind = window ? "xdeletew" : "xdelete";
    char what[72];
    int i;

    if (!XMake(window))
    {
        strcpy(what, kind);
        strcat(what, ": a context");
        WantInt(what, 0, 1);
        return;
    }
    XFrames(10);
    s_xd_main = FindTask(NULL);
    s_xd_ctx = *MiniGLDispatch->currentContext;
    s_xd_done = 0;
    SetSignal(0, SIGBREAKF_CTRL_F);
    if (CreateNewProcTags(NP_Entry, (ULONG)XDeleteEntry, NP_Name, (ULONG)"P3DTest xdelete",
                          NP_StackSize, 16384, TAG_DONE) == NULL)
    {
        Printf("%s: no process\n", (LONG)kind);
        return;
    }
    for (i = 0; i < 500 && !s_xd_done; i++)
        Delay(1);
    strcpy(what, kind);
    strcat(what, ": delete from another process returned");
    WantInt(what, (LONG)s_xd_done, 1);
    if (!s_xd_done)
        return;             /* hung: leave the rest alone */
    SetSignal(0, SIGBREAKF_CTRL_F);
    *MiniGLDispatch->currentContext = (GLcontext)0;   /* the inline would have */

    if (!XMake(window))
    {
        strcpy(what, kind);
        strcat(what, ": a new context after it");
        WantInt(what, 0, 1);
        return;
    }
    XFrames(10);
    strcpy(what, kind);
    strcat(what, ": the new context draws, GL error");
    WantInt(what, (LONG)glGetError(), GL_NO_ERROR);
    mglDeleteContext();
    strcpy(what, kind);
    strcat(what, ": and is deleted normally");
    Count(TRUE);
    Printf("PASS %s\n", (LONG)what);
}

/* --- main ------------------------------------------------------------------------- */

int main(void)
{
    struct RDArgs *rd;
    LONG args[3];
    ULONG id;
    BOOL opened, ctx;
    int rc;

    rc = RETURN_FAIL;
    opened = FALSE;
    ctx = FALSE;
    memset(args, 0, sizeof(args));
    rd = ReadArgs((CONST_STRPTR) TEMPLATE, args, NULL);
    if (rd == NULL)
    {
        PrintFault(IoErr(), (CONST_STRPTR) "P3DTest");
        return RETURN_ERROR;
    }
    wanted = (STRPTR *) args[0];
    if (args[1])
        rounds = *(LONG *) args[1];
    verbose = (BOOL) (args[2] != 0);
    IntuitionBase = (struct IntuitionBase *) OpenLibrary((CONST_STRPTR) "intuition.library", 39);
    GfxBase = (struct GfxBase *) OpenLibrary((CONST_STRPTR) "graphics.library", 39);
    P96Base = OpenLibrary((CONST_STRPTR) "Picasso96API.library", 2);
    if (IntuitionBase == NULL || GfxBase == NULL || P96Base == NULL)
        goto out;
    if (!MiniGLOpen())
    {
        Printf("P3DTest: minigl.library did not open\n");
        goto out;
    }
    opened = TRUE;
    Printf("P3DTest: %s\n", (LONG) "minigl.library open");
    id = p96BestModeIDTags(P96BIDTAG_NominalWidth, 800, P96BIDTAG_NominalHeight, 600,
                           P96BIDTAG_Depth, 32, P96BIDTAG_FormatsAllowed, RGBFF_B8G8R8A8, TAG_DONE);
    scr = (id != (ULONG) INVALID_ID)
        ? p96OpenScreenTags(P96SA_DisplayID, id, P96SA_Width, 800, P96SA_Height, 600,
                            P96SA_Depth, 32, P96SA_Title, (ULONG) "P3DTest", TAG_DONE)
        : NULL;
    if (scr == NULL)
    {
        Printf("P3DTest: no 32-bit screen\n");
        goto out;
    }
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG) scr, WA_Left, 40, WA_Top, 40,
                         WA_InnerWidth, S, WA_InnerHeight, S, WA_Title, (ULONG) "P3DTest",
                         WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);
    bm = (win != NULL) ? AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap) : NULL;
    if (bm == NULL)
    {
        Printf("P3DTest: no window or bitmap\n");
        goto out;
    }
    InitRastPort(&rp);
    rp.BitMap = bm;

    /* contexts of their own first: the library has one context at a time */
    if (Selected("bmfmt", TRUE))
        BmFmtCase();
    if (Selected("window", FALSE))
        WindowCase();
    if (Selected("cachefast", FALSE))
        CacheFastCase();
    if (Selected("cachedirect", FALSE))
        CacheDirectCase();
    if (Selected("ctxleak", FALSE))
        CtxLeakCase();
    if (Selected("pan", FALSE))
    {
        PanCase();
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }
    if (Selected("xdelete", FALSE) || Selected("xdeletew", FALSE))
    {
        XDeleteCase((BOOL)Selected("xdeletew", FALSE));
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }
    if (Selected("loop", FALSE))
    {
        LoopCase();
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }
    if (Selected("full", FALSE))
    {
        FullCase();
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }
    if (Selected("duo", FALSE))
    {
        DuoCase();
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }
    /* R: a library probe (Herald asking which library is installed): open,
     * close, no context. Run beside "holder", whose pointer must survive. */
    if (Selected("probe", FALSE))
    {
        Printf("probe: library opened, closing without a context\n");
        rc = RETURN_OK;
        goto out;
    }
    /* R: a program that leaves WITHOUT mglDeleteContext (run beside "holder",
     * which must keep drawing): a bitmap context, three frames, then exit. The
     * context and its bitmap are left behind on purpose -- that is the case. */
    if (Selected("leaver", FALSE))
    {
        struct BitMap *lb = AllocBitMap(S, S, 32, BMF_MINPLANES, scr->RastPort.BitMap);
        int f;

        if (lb != NULL && mglCreateContextFromBitMap(lb))
        {
            Reset();
            for (f = 0; f < 3; f++)
            {
                glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                mglSwitchDisplay();
            }
            Delay(25);
            Printf("leaver: 3 frames drawn, leaving without mglDeleteContext\n");
            rc = RETURN_OK;
        }
        else
            Printf("leaver: no context\n");
        goto out;
    }
    if (Selected("intruder", FALSE))
    {
        IntruderCase();
        Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
        rc = (failed != 0) ? RETURN_WARN : RETURN_OK;
        goto out;
    }

    if (!mglCreateContextFromBitMap(bm))
    {
        Printf("P3DTest: no context\n");
        rc = 20;
        goto out;
    }
    ctx = TRUE;
    Printf("P3DTest: GL_RENDERER %s\n", (LONG) glGetString(GL_RENDERER));
    Ortho();
    if (Selected("null", TRUE))
        NullCase();
    if (Selected("nullbig", FALSE))
        NullBigCase();
    if (Selected("enable", TRUE))
        EnableCase();
    if (Selected("quadline", TRUE))
        QuadLineCase();
    if (Selected("normarray", TRUE))
        NormArrayCase();
    if (Selected("twoside", TRUE))
        TwoSideCase();
    if (Selected("twoside2", TRUE))
    {
        s_cpulit = TRUE;
        TwoSideCase();
        s_cpulit = FALSE;
    }
    if (Selected("litcpu", TRUE))
        LitCpuCase();
    if (Selected("litcpu3", TRUE))
    {
        s_litmode = 1;
        LitCpuCase();
        s_litmode = 0;
    }
    if (Selected("litcpu4", TRUE))
    {
        s_litmode = 2;
        LitCpuCase();
        s_litmode = 0;
    }
    if (Selected("litcpu2", TRUE))
    {
        s_dimlight = TRUE;
        LitCpuCase();
        s_dimlight = FALSE;
    }
    if (Selected("vbuf", TRUE))
        VbufCase();
    if (Selected("vbuf2", FALSE))
        Vbuf2Case();
    if (Selected("add", TRUE))
        AddCase();
    if (Selected("add2", TRUE))
        Add2Case();
    if (Selected("swapset", FALSE))
        SwapSetCase();
    if (Selected("swapcheck", FALSE))
        SwapCheckCase();
    if (Selected("texswap", TRUE))
        TexSwapCase();
    if (Selected("lscape", FALSE))
        LscapeCase();
    if (Selected("cache", TRUE))
        CacheCase();
    if (Selected("texleak", TRUE))
        TexLeakCase();
    if (Selected("multi", FALSE))
        MultiCase();
    if (Selected("holder", FALSE))
        HolderCase();
    mglDeleteContext();
    ctx = FALSE;
    Printf("P3DTest: %ld passed, %ld failed\n", passed, failed);
    rc = (failed != 0) ? RETURN_WARN : RETURN_OK;

out:
    if (ctx)
        mglDeleteContext();
    if (bm != NULL)
        FreeBitMap(bm);
    if (win != NULL)
        CloseWindow(win);
    if (scr != NULL)
        p96CloseScreen(scr);
    if (opened)
        MiniGLClose();
    if (P96Base != NULL)
        CloseLibrary(P96Base);
    if (GfxBase != NULL)
        CloseLibrary((struct Library *) GfxBase);
    if (IntuitionBase != NULL)
        CloseLibrary((struct Library *) IntuitionBase);
    FreeArgs(rd);
    return rc;
}
