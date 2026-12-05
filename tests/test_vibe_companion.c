#include <assert.h>
#include <stdio.h>
#include "vibe_companion.h"
int main(void) {
    assert(vibe_pal_mood(false,false,2)==VIBE_PAL_SLEEPING);
    assert(vibe_pal_mood(true,true,2)==VIBE_PAL_LISTENING);
    assert(vibe_pal_mood(true,false,3)==VIBE_PAL_WAITING);
    assert(vibe_pal_mood(true,false,5)==VIBE_PAL_CONCERN);
    for(unsigned m=0;m<=VIBE_PAL_SLEEPING;m++)for(unsigned t=0;t<6000;t+=40) {
        vibe_pal_pose_t p=vibe_pal_pose(m,t,2000,100);
        assert(p.bob>=-4&&p.bob<=3);assert(p.eye_height>=3&&p.eye_height<=15);
        assert(p.arm_y>=49&&p.arm_y<=85);assert(p.mouth_height<=17);
    }
    assert(vibe_pal_pose(VIBE_PAL_LISTENING,100,100,0).mouth_height<vibe_pal_pose(VIBE_PAL_LISTENING,100,100,100).mouth_height);
    assert(vibe_pal_pose(VIBE_PAL_DONE,360,2000,0).bob>=0);
    puts("Little V state, measured voice response and motion bounds: PASS");
}
