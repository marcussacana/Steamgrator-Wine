/* Shown while a game starts. Keep in sync with #start-* in app/romfs/theme/shell.rcss. No libnx here,
 * splash_test.c runs on the PC. Build without -include horizon.h. */
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H

static int W = 1280, H = 720;
/* the layout below is for 1280x720 */
#define S(v) ((v) * H / 720)
#define RGB(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))  /* bytes R,G,B,A */

enum { BOX_X = 330, BOX_Y = 216, BOX_W = 620, BOX_H = 288, BOX_R = 12, BOX_B = 2,
       COVER_X = BOX_X + 24, COVER_Y = BOX_Y + 24, COVER_W = 160, COVER_H = 240,
       TEXT_X = BOX_X + 212, TEXT_W = 384,
       BAR_X = TEXT_X, BAR_Y = BOX_Y + 226, BAR_W = 384, BAR_H = 8, FILL_W = 110, BAR_MS = 1800 };

/* before anything is created; 16:9 */
void horizon_splash_size( int width, int height )
{
    W = width;
    H = height;
}

static uint32_t mix( uint32_t d, uint32_t s, unsigned int a )
{
    uint32_t r = ((s & 0xff) * a + (d & 0xff) * (255 - a)) / 255;
    uint32_t g = ((s >> 8 & 0xff) * a + (d >> 8 & 0xff) * (255 - a)) / 255;
    uint32_t b = ((s >> 16 & 0xff) * a + (d >> 16 & 0xff) * (255 - a)) / 255;
    return 0xff000000u | b << 16 | g << 8 | r;
}

static void round_rect( uint32_t *px, int x, int y, int w, int h, float r, uint32_t c )
{
    int i, j;
    w = S( x + w ) - S( x );
    h = S( y + h ) - S( y );
    x = S( x );
    y = S( y );
    r = r * H / 720;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
        {
            float dx = i + 0.5f < r ? r - i - 0.5f : i + 0.5f > w - r ? i + 0.5f - (w - r) : 0;
            float dy = j + 0.5f < r ? r - j - 0.5f : j + 0.5f > h - r ? j + 0.5f - (h - r) : 0;
            float cov = r + 0.5f - sqrtf( dx * dx + dy * dy );
            uint32_t *d = px + (y + j) * W + x + i;
            if (cov >= 1) *d = c;
            else if (cov > 0) *d = mix( *d, c, (unsigned int)(cov * 255) );
        }
}

/* each character comes from the first font that has it */
#define FONTS 5
static FT_Library ft;
static FT_Face faces[FONTS];

static unsigned int next_char( const char **p )
{
    const unsigned char *s = (const unsigned char *)*p;
    int n = s[0] >= 0xf0 ? 3 : s[0] >= 0xe0 ? 2 : s[0] >= 0xc0 ? 1 : 0, i;
    unsigned int c = n == 3 ? s[0] & 7 : n == 2 ? s[0] & 15 : n == 1 ? s[0] & 31 : s[0];
    for (i = 1; i <= n; i++)
    {
        if ((s[i] & 0xc0) != 0x80) { *p += 1; return s[0]; }
        c = c << 6 | (s[i] & 0x3f);
    }
    *p += n + 1;
    return c;
}

static int glyph( uint32_t *px, int x, int base, unsigned int c, int size, uint32_t colour )
{
    unsigned int g = 0;
    int i, row, col;

    for (i = 0; i < FONTS; i++) if (faces[i] && (g = FT_Get_Char_Index( faces[i], c ))) break;
    if (i == FONTS) return 0;
    if (FT_Set_Pixel_Sizes( faces[i], 0, size ) || FT_Load_Glyph( faces[i], g, FT_LOAD_NO_BITMAP )) return 0;
    if (px && !FT_Render_Glyph( faces[i]->glyph, FT_RENDER_MODE_NORMAL ))
    {
        const FT_GlyphSlot s = faces[i]->glyph;
        for (row = 0; row < (int)s->bitmap.rows; row++)
            for (col = 0; col < (int)s->bitmap.width; col++)
            {
                int dx = x + s->bitmap_left + col, dy = base - s->bitmap_top + row;
                if (dx < 0 || dx >= W || dy < 0 || dy >= H) continue;
                px[dy * W + dx] = mix( px[dy * W + dx], colour, s->bitmap.buffer[row * s->bitmap.pitch + col] );
            }
    }
    return (int)(faces[i]->glyph->advance.x >> 6);
}

static int text_w = TEXT_W;

/* breaks at spaces (anywhere without one), ellipsis when cut */
static void text( uint32_t *px, int x, int base, const char *s, int size, int line_h, int lines, uint32_t colour )
{
    const int max_w = S( text_w );

    x = S( x );
    base = S( base );
    size = S( size );
    line_h = S( line_h );
    while (*s && lines-- > 0)
    {
        const char *p = s, *end = s, *space = NULL, *next;
        int w = 0, dots = 0, cx = x;

        while (*p)
        {
            const char *at = p;
            unsigned int c = next_char( &p );
            w += glyph( NULL, 0, 0, c, size, 0 );
            if (w > max_w) { p = at; break; }
            if (c == ' ') space = at;
            end = p;
        }
        next = end;
        if (*p && lines > 0 && space && space > s) { end = space; next = space + 1; }
        else if (*p && end == s) next_char( &end ), next = end;  /* wider than the line: still goes on */
        else if (*p && lines <= 0)
        {
            int dot = 3 * glyph( NULL, 0, 0, '.', size, 0 );
            for (p = s, end = s, w = 0; *p; end = p)
            {
                w += glyph( NULL, 0, 0, next_char( &p ), size, 0 );
                if (w > max_w - dot) break;
            }
            dots = 1;
        }
        for (p = s; p < end;) cx += glyph( px, cx, base, next_char( &p ), size, colour );
        if (dots) for (w = 0; w < 3; w++) cx += glyph( px, cx, base, '.', size, colour );
        s = next;
        base += line_h;
    }
}

/* splash.bin: "SGSP", width, height (uint32), then R,G,B,A pixels */
static int cover( uint32_t *px, const char *path )
{
    static uint32_t image[COVER_W * COVER_H];
    const int w = S( COVER_X + COVER_W ) - S( COVER_X ), h = S( COVER_Y + COVER_H ) - S( COVER_Y );
    uint32_t head[3];
    FILE *f = path ? fopen( path, "rb" ) : NULL;
    int x, y, ok = 0;

    if (!f) return 0;
    if (fread( head, 1, sizeof(head), f ) == sizeof(head) && !memcmp( head, "SGSP", 4 ) &&
        head[1] == COVER_W && head[2] == COVER_H)
        ok = fread( image, 4, COVER_W * COVER_H, f ) == COVER_W * COVER_H;
    fclose( f );
    if (!ok) return 0;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
        {
            /* bilinear between pixel centres, in 1/256. The same pixels at 720p */
            int u = (2 * x + 1) * COVER_W * 128 / w - 128, v = (2 * y + 1) * COVER_H * 128 / h - 128;
            int fu = u < 0 ? 0 : u & 255, fv = v < 0 ? 0 : v & 255;
            int c = u < 0 ? 0 : u >> 8, r = v < 0 ? 0 : v >> 8;
            const uint32_t *a = image + r * COVER_W + c, *b = r + 1 < COVER_H ? a + COVER_W : a;
            int next = c + 1 < COVER_W;
            uint32_t top = mix( a[0], a[next], fu ), low = mix( b[0], b[next], fu );
            px[(S( COVER_Y ) + y) * W + S( COVER_X ) + x] = mix( top, low, fv );
        }
    return 1;
}

static void bar( uint32_t *px, uint64_t ms )
{
    float t = (float)(ms % BAR_MS) / BAR_MS;
    int x = (int)((1 - cosf( t * 6.2831853f )) / 2 * (BAR_W - FILL_W) + 0.5f);
    round_rect( px, BAR_X, BAR_Y, BAR_W, BAR_H, BAR_H / 2, RGB( 0x44, 0x44, 0x44 ) );
    round_rect( px, BAR_X + x, BAR_Y, FILL_W, BAR_H, BAR_H / 2, RGB( 0, 0xc3, 0xe3 ) );
}

static pthread_mutex_t fonts_lock = PTHREAD_MUTEX_INITIALIZER;

static int fonts_open( const char *fonts )  /* the lock is held until fonts_close */
{
    char path[256];
    int i;

    pthread_mutex_lock( &fonts_lock );
    if (FT_Init_FreeType( &ft )) { pthread_mutex_unlock( &fonts_lock ); return 0; }
    for (i = 0; i < FONTS; i++)
    {
        snprintf( path, sizeof(path), fonts, i );
        if (FT_New_Face( ft, path, 0, &faces[i] )) faces[i] = NULL;
    }
    return 1;
}

static void fonts_close(void)
{
    int i;
    for (i = 0; i < FONTS; i++) if (faces[i]) FT_Done_Face( faces[i] );
    memset( faces, 0, sizeof(faces) );
    FT_Done_FreeType( ft );
    pthread_mutex_unlock( &fonts_lock );
}

uint32_t *horizon_notice_create( const char *title, const char *body, const char *fonts )
{
    uint32_t *px = malloc( W * H * sizeof(*px) );
    int i;

    if (!px) return NULL;
    for (i = 0; i < W * H; i++) px[i] = RGB( 0x2d, 0x2d, 0x2d );
    round_rect( px, BOX_X, BOX_Y, BOX_W, BOX_H, BOX_R, RGB( 0x4a, 0x4a, 0x4a ) );
    round_rect( px, BOX_X + BOX_B, BOX_Y + BOX_B, BOX_W - 2 * BOX_B, BOX_H - 2 * BOX_B, BOX_R - BOX_B, RGB( 0x26, 0x26, 0x26 ) );
    round_rect( px, BOX_X + 40, BOX_Y + 100, BOX_W - 80, 4, 2, RGB( 0, 0xc3, 0xe3 ) );
    if (fonts_open( fonts ))
    {
        text_w = BOX_W - 80;
        text( px, BOX_X + 40, BOX_Y + 72, title, 32, 40, 1, RGB( 0xff, 0xff, 0xff ) );
        text( px, BOX_X + 40, BOX_Y + 144, body, 22, 32, 4, RGB( 0xbd, 0xbd, 0xbd ) );
        text_w = TEXT_W;
        fonts_close();
    }
    return px;
}

/* malloc'd W x H pixels, or NULL. fonts: a "font%d.ttf" path pattern. */
uint32_t *horizon_splash_create( const char *title, const char *name, const char *cover_path, const char *fonts )
{
    uint32_t *px = malloc( W * H * sizeof(*px) );
    int i;

    if (!px) return NULL;
    for (i = 0; i < W * H; i++) px[i] = RGB( 0x2d, 0x2d, 0x2d );
    round_rect( px, BOX_X, BOX_Y, BOX_W, BOX_H, BOX_R, RGB( 0x4a, 0x4a, 0x4a ) );
    round_rect( px, BOX_X + BOX_B, BOX_Y + BOX_B, BOX_W - 2 * BOX_B, BOX_H - 2 * BOX_B, BOX_R - BOX_B, RGB( 0x26, 0x26, 0x26 ) );
    if (!cover( px, cover_path )) round_rect( px, COVER_X, COVER_Y, COVER_W, COVER_H, 0, RGB( 0x3a, 0x3a, 0x3a ) );
    if (fonts_open( fonts ))
    {
        if (title) text( px, TEXT_X, BOX_Y + 61, title, 32, 40, 1, RGB( 0xff, 0xff, 0xff ) );
        if (name) text( px, TEXT_X, BOX_Y + 101, name, 20, 28, 3, RGB( 0xbd, 0xbd, 0xbd ) );
        fonts_close();
    }
    bar( px, 0 );
    return px;
}

/* ms since the start; only the bar changes */
void horizon_splash_animate( uint32_t *px, uint64_t ms )
{
    bar( px, ms );
}
