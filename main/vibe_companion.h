#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { VIBE_PAL_IDLE, VIBE_PAL_WORKING, VIBE_PAL_LISTENING, VIBE_PAL_WAITING,
               VIBE_PAL_DONE, VIBE_PAL_CONCERN, VIBE_PAL_SLEEPING } vibe_pal_mood_t;
typedef struct { int bob, look, eye_height, arm_y, mouth_height; bool happy; } vibe_pal_pose_t;
static inline vibe_pal_mood_t vibe_pal_mood(bool connected, bool recording, unsigned agent) {
    if (recording) return VIBE_PAL_LISTENING;
    if (!connected) return VIBE_PAL_SLEEPING;
    if (agent == 2) return VIBE_PAL_WORKING;
    if (agent == 3) return VIBE_PAL_WAITING;
    if (agent == 4) return VIBE_PAL_DONE;
    if (agent == 5 || agent == 6) return VIBE_PAL_CONCERN;
    return VIBE_PAL_IDLE;
}
static inline vibe_pal_pose_t vibe_pal_pose(vibe_pal_mood_t mood, uint32_t tick, uint32_t elapsed, int level) {
    if (level<0) level=0;
    if (level>100) level=100;
    const int phase=(int)(tick%2400);
    vibe_pal_pose_t p={.bob=phase<1200 ? phase/400 : (2400-phase)/400,.look=0,.eye_height=12,.arm_y=85,.mouth_height=4,.happy=false};
    if (tick%5400>5150) p.eye_height=3;
    if (mood==VIBE_PAL_SLEEPING) p.eye_height=3;
    if (mood==VIBE_PAL_WORKING) { p.look=(int)((tick/600)%3)-1;p.bob=(tick/220)%2; }
    if (mood==VIBE_PAL_WAITING) p.arm_y=49;
    if (mood==VIBE_PAL_DONE) { p.happy=true;p.arm_y=49;if (elapsed<1600) p.bob=-(int)((tick/180)%2)*4; }
    if (mood==VIBE_PAL_LISTENING) { p.eye_height=15;p.mouth_height=5+level/8;p.bob=level/35; }
    return p;
}
