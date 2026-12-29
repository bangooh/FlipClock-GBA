#include <ctype.h>
#include <time.h>
#ifdef __linux__
#include <mgba/flags.h>
#endif
#include <mgba/core/core.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>
_Static_assert(sizeof(color_t)==4, "Requires mGBA in RGBX8888 mode");
#ifdef __linux__
#include <mgba/internal/gba/overrides.h>
#else
_Static_assert(offsetof(struct mCore, init) == 222 * sizeof(void *), "mGBA build options mismatch");
/* libmgba 0.10.5 overrides ABI on the macOS build. */
struct GBACartridgeOverride { char id[4]; int savetype; uint32_t hardware, idleLoop; uint8_t flags[4]; };
void GBAOverrideApply(void *, const struct GBACartridgeOverride *);
#endif
static struct mCore *core;
#ifdef FLIP_RTC_MODEL
#include "rtc_model.h"
#endif
static color_t buffer[256*160];
static void run(int frames,int key) {
    core->setKeys(core,key);
    for(int i=0;i<frames;i++) {
        core->runFrame(core);
#ifdef FLIP_RTC_MODEL
        model_frame();
#endif
    }
}
static void dump(const char *name) {
    char path[512];
    snprintf(path,sizeof(path),"%s.rgb",name);
    FILE *f=fopen(path,"wb");
    if(!f) {perror(path);exit(1);}
    for(size_t y=0;y<160;y++) for(size_t x=0;x<240;x++) {
        uint32_t c=buffer[y*256+x];
        unsigned char t[3]={c,c>>8,c>>16};
        fwrite(t,1,3,f);
    }
    fclose(f);
}
int main(int argc,char **argv) {
    if(argc<5) return 2;
    setenv("TZ","UTC",1);
    tzset();
    const char *rom=argv[1], *save=argv[2];
    core=mCoreFind(rom);
    if(!core || !core->init(core)) return 3;
    mCoreInitConfig(core,NULL);
    core->setVideoBuffer(core,buffer,256);
    if(!mCoreLoadFile(core,rom)) return 4;
    struct GBACartridgeOverride ov={.id={'B','F','C','K'},.savetype=atoi(argv[3]),.hardware=atoi(argv[4]),.idleLoop=UINT32_MAX};
    if(ov.hardware!=UINT32_MAX) GBAOverrideApply(core->board,&ov);
    if(!mCoreLoadSaveFile(core,save,false)) return 5;
    core->reset(core);
    if(ov.hardware!=UINT32_MAX) GBAOverrideApply(core->board,&ov);
    core->rtc.override=RTC_FIXED;
    core->rtc.value=1797334445000LL;
#ifdef FLIP_RTC_MODEL
    model_init();
#endif
    for(int i=5;i<argc;i++) {
        char *token=argv[i];
        if(token[0]=='@')dump(token+1);
        else if(token[0]=='+')core->rtc.value+=atoll(token+1)*1000LL;
        else if(isdigit(token[0]))run(atoi(token),0);
        else {
            const char *keys="ABSTRLUDxy",*p=strchr(keys, token[0]);
            if(!p){fprintf(stderr,"bad token %s\n",token);return 6;}
            run(4,1<<(p-keys));
            run(atoi(token+1)?atoi(token+1):32,0);
        }
    }
    fprintf(stderr,"Frames %u, first 16 bytes: ",core->frameCounter(core));
    for(int i=0;i<16;i++)fprintf(stderr,"%02x",core->busRead8(core,0x0e000000+i));
    fprintf(stderr,"\n");
    core->deinit(core);
    return 0;
}
