"""Build and test the real spectrum algorithm with synthetic audio, without Windows."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "nowplaying.c").read_text()
fft = source[source.index("static void fft("):source.index("/* ---------- web requests")]
prefix = r'''#include <assert.h>
#include <stdio.h>
#include "np_core.h"
#define FFT_N 4096
typedef unsigned int DWORD;
typedef int BOOL;
typedef int HRESULT;
#define TRUE 1
#define FALSE 0
#define FAILED(x) ((x)<0)
static DWORD tick=1000, g_lastAudio=1000, g_audioCheckTick;
static DWORD GetTickCount(void){return tick;}
static float g_ring[FFT_N], g_bands[NP_BARS],g_rate=48000,g_agc=0.35f;
static int g_ringPos, g_haveAudio=1,g_newAudio=1;
static void *g_cc=(void*)1;
static HRESULT capture_read(void){return 0;}
static void capture_check(void){}
static void capture_close(void){}
#define logf_(...) ((void)0)
'''
suffix = r'''static int tone(float frequency,float amplitude){
    tick+=40;g_lastAudio=tick;g_newAudio=1;g_haveAudio=1;
    memset(g_bands,0,sizeof(g_bands));g_agc=0.35f;
    for(int i=0;i<FFT_N;++i)g_ring[i]=amplitude*sinf(6.2831853f*frequency*i/g_rate);
    const float *v=spectrum();int best=0;for(int i=1;i<NP_BARS;++i)if(v[i]>v[best])best=i;
    assert(v[best]>0.05f);return best;
}
int main(void){
    int bass=tone(80,0.3f),mid=tone(1000,0.3f),treble=tone(8000,0.3f);
    printf("Peak bands: bass %d, mid %d, treble %d\n",bass,mid,treble);
    assert(bass<mid && mid<treble);
    tone(1000,0.05f);float low=g_bands[mid];tone(1000,0.3f);assert(g_bands[mid]>low);
    tick+=300;const float* v=spectrum();for(int i=0;i<NP_BARS;++i)assert(v[i]==0);
    NP a; assert(np_init(&a,80,80));float input[NP_BARS]={0};input[5]=0.9f;
    np_step(&a,0.5f,input);assert(a.bar[5]>0.6f && a.bar[6]==0);
    for(int j=0;j<120;++j)np_step(&a,0,NULL);
    for(int i=0;i<NP_BARS;++i)assert(a.bar[i]==0 && a.cap[i]==0);
    np_free(&a);puts("PASS: true frequency separation, volume response, silence and no synthetic motion");return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    test = Path(tmp) / "test.c"
    test.write_text(prefix + fft + suffix)
    binary = Path(tmp) / "test"
    subprocess.run(["gcc", "-std=c99", "-O2", "-I", str(root), str(test), "-lm", "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
