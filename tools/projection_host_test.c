#include "globe.c"
#include <assert.h>
#include <string.h>
#define N 14505

static u8 save_r[N]; static u16 save_c[N]; static signed char save_n[N][3];
int main(int argc, char **argv){
    assert(argc==2);
    FILE *f=fopen(argv[1],"wb");assert(f);
    int half_samples=0;
    for(int a=-90;a<=90;a++){
        float phi=a+0.145f;
        set_view(phi, a*1.999f);
        signed char rim[RIM_N][3]; memcpy(rim,rim_n3,sizeof rim);
        memset(h_row,0xfc,N); memset(h_col,0xfc,2*N); memset(h_nrm,0xfc,3*N);
        proj_select(phi,1);
        assert(!memcmp(rim,rim_n3,sizeof rim));
        fwrite(h_row,1,N,f);fwrite(h_col,2,N,f);fwrite(h_nrm,3,N,f);
        memcpy(save_r,h_row,N); memcpy(save_c,h_col,2*N); memcpy(save_n,h_nrm,3*N);
        proj_select(phi,0);
        assert(!memcmp(rim,rim_n3,sizeof rim));
        fwrite(h_row,1,N,f);fwrite(h_col,2,N,f);fwrite(h_nrm,3,N,f);
        int n=0;
        for(int dy=-GR;dy<=GR;dy++) {
            int w=isqrt32((u32)(GR*GR-dy*dy));
            int row=dy+GR;
            assert(span_x0[row]==GX-w&&span_n[row]==2*w+1&&span_i0[row]==n);
            for(int dx=-w;dx<=w;dx++,n++){
                if(!(row&1)&&!((dx+w)&1)){
                    assert(h_row[n]==save_r[n]&&h_col[n]==save_c[n]&&!memcmp(save_n[n],h_nrm[n],3));
                    half_samples++;
                }else assert(save_c[n]==0xfcfc);
                assert(h_row[n]<GTEX_H&&h_col[n]<GTEX_W);
            }
        }
        assert(n==N);
    }
    assert(!fclose(f));printf("PASS 181 latitudes, %d full, %d half, rim unchanged; no stray writes\n",181*N,half_samples);
}
