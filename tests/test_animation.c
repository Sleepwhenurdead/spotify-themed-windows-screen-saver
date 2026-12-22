#include <assert.h>
#include <stdio.h>
#include "../np_core.h"
int main(void) {
    NP a;
    assert(np_init(&a, 80, 80));
    float live[NP_BARS], idle[NP_BARS], prev[NP_BARS];
    float variation=0, high=0, activeSum=0, idleSum=0;
    np_animated_bands(&a,0,1,prev);
    for(int frame=1;frame<360;frame++) {
        np_animated_bands(&a,frame/60.0f,1,live);
        np_animated_bands(&a,frame/60.0f,0,idle);
        for(int i=0;i<NP_BARS;i++) {
            assert(live[i]>=0.035f && live[i]<=0.98f);
            variation += fabsf(live[i]-prev[i]);
            if(live[i]>high) high=live[i];
            activeSum+=live[i];idleSum+=idle[i];prev[i]=live[i];
        }
        np_step(&a,0,live);
        for (int i=0;i<NP_BARS;i++) assert(a.bar[i]>0.0f && a.bar[i]<=1.0f);
    }
    assert(variation>50 && high>0.70f && activeSum>idleSum*1.5f);
    printf("PASS: animated remote EQ, variation=%.2f, max=%.2f, active/idle=%.2f\n",variation,high,activeSum/idleSum);
    np_free(&a);return 0;
}
