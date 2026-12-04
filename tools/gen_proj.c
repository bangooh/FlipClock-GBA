/* Writes build/proj.bin: the globe's projection for every whole degree of
 * latitude (centre on longitude 0), made by the same code the ROM used to run. */
#include <stdio.h>
int globe_proj_dump(void *out_file);
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "wb");
    int blk = globe_proj_dump(f);
    fclose(f);
    printf("projection tables: 181 x %d bytes\n", blk);
    return 0;
}
