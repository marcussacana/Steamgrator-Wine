/* Usage: splash_test <fonts "...font%d.ttf"> <splash.bin> <out prefix> [1080]. Writes PPMs. */
#include "../src/horizon_splash.c"

static void ppm( const char *prefix, int n, const uint32_t *px )
{
    char path[300];
    FILE *f;
    int i;
    snprintf( path, sizeof(path), "%s%d.ppm", prefix, n );
    if (!(f = fopen( path, "wb" ))) return;
    fprintf( f, "P6 %d %d 255\n", W, H );
    for (i = 0; i < W * H; i++) fwrite( &px[i], 1, 3, f );
    fclose( f );
}

int main( int argc, char **argv )
{
    static const char *names[] = { "AKIBA'S TRIP: Hellbound & Debriefed", "ニーア オートマタ 한국어 \xff\xe3",
        "The Extraordinarily Long Name of a Game That Never Ends: Definitive Ultimate Remastered Edition of the Year with Every DLC",
        "Semespacossemespacossemespacossemespacossemespacossemespacossemespacossemespacossemespacossemespacossemespacos", "" };
    uint32_t *px;
    int i;
    if (argc > 4 && !strcmp( argv[4], "1080" )) horizon_splash_size( 1920, 1080 );
    for (i = 0; i < 5; i++)
    {
        px = horizon_splash_create( "Iniciando", names[i], i == 3 ? "missing" : argv[2], i == 4 ? "none%d" : argv[1] );
        horizon_splash_animate( px, i * 300 );
        ppm( argv[3], i, px );
        free( px );
    }
    return 0;
}
