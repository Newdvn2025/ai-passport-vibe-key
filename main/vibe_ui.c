// Original "Little V" companion. Geometry stays small; no raster frames or audio work in LVGL.
#include "vibe_ui.h"
#include "vibe_motion.h"
#include "vibe_companion.h"
#include "vibe_interaction.h"
#include <stdio.h>
#include <string.h>
LV_FONT_DECLARE(vibe_key_font_16);
LV_FONT_DECLARE(vibe_key_font_24);
#define BG 0x11151A
#define PANEL 0x1A2227
#define FG 0xE0EBE3
#define DIM 0x8C9D94
#define MINT 0xB7D6C4
#define PEACH 0xD6A58E
#define INK 0xB7D6C4
#define AMBER 0xD6C797
static lv_obj_t *pages[VIBE_PAGE_COUNT], *dots[VIBE_PAGE_COUNT], *keys[3], *battery_text, *battery_fill, *usb_icon, *bluetooth_icon, *microphone_icon;
static lv_obj_t *source, *title, *hint, *numbers[4], *connection_title, *history, *ble_title, *ble_device_name, *ble_help;
static lv_obj_t *recording, *duration, *record_title, *record_dot, *bars[15], *feedback, *feedback_text;
static lv_obj_t *pal,*eyes[2],*happy_eyes[2],*mouth,*round_mouth,*hand,*thoughts[3],*home_meta,*home_usage;
static lv_obj_t *voice_state_title,*voice_rows[2],*voice_hint,*agent_source,*agent_status,*agent_turns,*agent_hint;
static vibe_ui_state_t state;
static unsigned page;
static uint32_t feedback_until, state_changed;
static uint8_t levels[15];
static const lv_font_t *small=&vibe_key_font_16, *large=&vibe_key_font_24;
static const lv_point_precise_t smile_points[]={{20,24},{24,27},{29,27},{33,24}};
static const lv_point_precise_t worry_points[]={{20,28},{24,25},{29,25},{33,28}};
static const lv_point_precise_t happy_points[]={{0,3},{2,0},{5,3}};
static const lv_point_precise_t hand_points[]={{13,19},{8,14},{5,16},{10,22},{6,25},{10,30},{16,31}};
static lv_obj_t *box(lv_obj_t *parent,int x,int y,int w,int h,uint32_t color,int radius) {
    lv_obj_t *o=lv_obj_create(parent);lv_obj_remove_style_all(o);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);lv_obj_set_style_radius(o,radius,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);return o;
}
static lv_obj_t *label(lv_obj_t *p,int x,int y,int w,const char *text,const lv_font_t *font,uint32_t color) {
    lv_obj_t *o=lv_label_create(p);lv_obj_set_pos(o,x,y);lv_obj_set_width(o,w);lv_obj_set_style_text_font(o,font,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);lv_label_set_text(o,text);return o;
}
static void center(lv_obj_t *o) { lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0); }
static void hide(lv_obj_t *o,bool yes) { if(yes)lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN); }
static void tint(lv_obj_t *o,uint32_t color) { lv_obj_set_style_bg_color(o,lv_color_hex(color),0); }
static lv_obj_t *stroke(lv_obj_t *parent,int x,int y,const lv_point_precise_t *points,unsigned count,int width) {
    lv_obj_t *o=lv_line_create(parent);lv_obj_set_pos(o,x,y);lv_line_set_points(o,points,count);
    lv_obj_set_style_line_color(o,lv_color_hex(INK),0);lv_obj_set_style_line_width(o,width,0);lv_obj_set_style_line_rounded(o,false,0);return o;
}
// Original vector status icons: no dependency on symbol-font coverage.
static const lv_point_precise_t usb_stem[]={{8,18},{8,2},{5,5},{8,2},{11,5}};
static const lv_point_precise_t usb_branch[]={{8,13},{3,9},{3,6}};
static const lv_point_precise_t usb_right[]={{8,10},{13,7},{13,4}};
static const lv_point_precise_t bluetooth_points[]={{3,5},{13,14},{8,19},{8,1},{13,6},{3,15}};
static const lv_point_precise_t mic_cup[]={{2,9},{2,12},{4,15},{7,16},{10,15},{12,12},{12,9}};
static const lv_point_precise_t mic_stand[]={{7,16},{7,20},{3,20},{11,20}};
static lv_obj_t *icon_group(lv_obj_t *root,int x) {
    lv_obj_t *o=box(root,x,8,18,23,BG,0);
    lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);return o;
}
static void create_status_icons(lv_obj_t *root) {
    usb_icon=icon_group(root,148);
    stroke(usb_icon,0,0,usb_stem,5,2);stroke(usb_icon,0,0,usb_branch,3,2);
    stroke(usb_icon,0,0,usb_right,3,2);
    box(usb_icon,6,17,5,5,MINT,2);box(usb_icon,11,2,4,4,MINT,0);
    box(usb_icon,1,4,4,4,MINT,2);
    bluetooth_icon=icon_group(root,148);stroke(bluetooth_icon,0,0,bluetooth_points,6,2);
    microphone_icon=icon_group(root,120);
    lv_obj_t *capsule=box(microphone_icon,4,1,7,12,BG,3);
    lv_obj_set_style_border_width(capsule,2,0);lv_obj_set_style_border_color(capsule,lv_color_hex(MINT),0);
    stroke(microphone_icon,0,0,mic_cup,7,2);stroke(microphone_icon,0,0,mic_stand,4,2);
    hide(usb_icon,true);hide(bluetooth_icon,true);hide(microphone_icon,true);
}
static void create_pal(lv_obj_t *root) {
    pal=box(root,180,90,48,44,BG,0);lv_obj_set_style_bg_opa(pal,LV_OPA_TRANSP,0);
    hand=stroke(pal,0,0,hand_points,7,2);
    for(unsigned i=0;i<2;i++) {
        eyes[i]=box(pal,17+(int)i*15,11,5,5,MINT,1);
        happy_eyes[i]=stroke(pal,17+(int)i*15,11,happy_points,3,2);
    }
    mouth=stroke(pal,0,0,smile_points,4,2);
    round_mouth=box(pal,24,25,4,4,MINT,1);
    for(unsigned i=0;i<3;i++)thoughts[i]=box(pal,33+(int)i*5,3,2,2,MINT,0);
}
static const char *pal_title(vibe_pal_mood_t mood) {
    switch(mood) {
    case VIBE_PAL_WORKING:return "认真想一想";
    case VIBE_PAL_LISTENING:return "嗯，我在听";
    case VIBE_PAL_WAITING:return "需要你帮个忙";
    case VIBE_PAL_DONE:return "这一轮做好啦";
    case VIBE_PAL_CONCERN:return "一起看看问题";
    case VIBE_PAL_SLEEPING:return "等你连接我";
    default:return "随时听你说";
    }
}
static void animate_pal(uint32_t tick) {
    const vibe_pal_mood_t mood=vibe_pal_mood(state.connected,state.recording,state.agent);
    const vibe_pal_pose_t pose=vibe_pal_pose(mood,tick,tick-state_changed,state.level);
    lv_obj_set_pos(pal,180,(state.recording?92:90)+pose.bob/2);
    lv_obj_set_style_opa(pal,mood==VIBE_PAL_SLEEPING?LV_OPA_60:LV_OPA_COVER,0);
    lv_obj_set_y(hand,mood==VIBE_PAL_WAITING||mood==VIBE_PAL_DONE?-3:0);
    for(unsigned i=0;i<2;i++) {
        const int h=pose.eye_height<5?2:mood==VIBE_PAL_LISTENING?6:5;
        lv_obj_set_pos(eyes[i],17+(int)i*15+pose.look,11);lv_obj_set_height(eyes[i],h);
        hide(eyes[i],pose.happy);hide(happy_eyes[i],!pose.happy);
    }
    hide(round_mouth,mood!=VIBE_PAL_LISTENING);hide(mouth,mood==VIBE_PAL_LISTENING);
    lv_obj_set_height(round_mouth,2+state.level/25);
    lv_line_set_points(mouth,mood==VIBE_PAL_CONCERN?worry_points:smile_points,4);
    for(unsigned i=0;i<3;i++) { hide(thoughts[i],mood!=VIBE_PAL_WORKING);lv_obj_set_y(thoughts[i],3+(int)((tick/240+i)%2)); }
}
static void animate(lv_timer_t *timer) {
    (void)timer;uint32_t tick=lv_tick_get();
    if(page==0||state.recording)animate_pal(tick);
    if(state.recording) {
        memmove(levels,levels+1,sizeof(levels)-1);levels[14]=state.level;
        for(unsigned i=0;i<15;i++) {
            // Recent measured amplitudes move left; silence stays a quiet dotted line.
            int h=3+levels[i]*60/100;lv_obj_set_height(bars[i],h);lv_obj_set_y(bars[i],162-h/2);
        }
        lv_obj_set_style_opa(record_dot,tick%1600<800?LV_OPA_COVER:LV_OPA_50,0);
    }
    if(feedback_until&&(int32_t)(feedback_until-tick)<=0) {
        feedback_until=0;hide(feedback,true);for(unsigned i=0;i<3;i++)hide(keys[i],true);
    }
}
void vibe_ui_create(lv_obj_t *root) {
    lv_obj_remove_style_all(root);lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);
    label(root,14,12,110,"VIBE KEY",&lv_font_montserrat_14,FG);
    create_status_icons(root);
    battery_text=label(root,172,10,29,"--",small,DIM);lv_obj_set_style_text_align(battery_text,LV_TEXT_ALIGN_RIGHT,0);
    lv_obj_t *frame=box(root,207,13,21,12,BG,3);lv_obj_set_style_border_width(frame,1,0);lv_obj_set_style_border_color(frame,lv_color_hex(DIM),0);
    box(root,229,17,2,4,DIM,1);battery_fill=box(root,210,16,15,6,MINT,1);
    for(unsigned i=0;i<VIBE_PAGE_COUNT;i++) {
        pages[i]=box(root,0,38,240,246,BG,0);hide(pages[i],i!=0);
        dots[i]=box(root,78+(int)i*18,296,i==0?14:4,4,i==0?MINT:0x43584B,2);
    }
    for(unsigned i=0;i<3;i++) { keys[i]=box(root,236,66+(int)i*45,4,30,MINT,2);hide(keys[i],true); }
    source=label(pages[0],14,8,180,"",&lv_font_montserrat_14,MINT);
    title=label(pages[0],14,52,158,"等你连接我",large,FG);
    hint=label(pages[0],14,103,212,"打开电脑里的 Vibe Key",small,DIM);
    box(pages[0],14,147,212,80,PANEL,8);
    home_meta=label(pages[0],26,158,188,"等待设备连接",small,MINT);
    home_usage=label(pages[0],26,193,188,"按住录音键，记录灵感",small,DIM);
    label(pages[1],14,4,210,"今天的小积累",large,FG);
    const char *titles[]={"开口次数","录音分钟","结束轮数","按键次数"};
    for(unsigned i=0;i<4;i++) {
        lv_obj_t *tile=box(pages[1],14+(int)(i%2)*109,48+(int)(i/2)*88,103,79,PANEL,15);
        numbers[i]=label(tile,12,9,89,"--",&lv_font_montserrat_32,i==0?MINT:FG);label(tile,12,51,89,titles[i],small,DIM);
    }

    label(pages[2],14,4,210,"连接设备",large,FG);
    connection_title=label(pages[2],14,39,212,"等待电脑连接",small,MINT);
    ble_title=label(pages[2],14,77,212,"蓝牙正在准备",small,DIM);
    ble_device_name=label(pages[2],14,103,212,"",&lv_font_montserrat_20,MINT);
    ble_help=label(pages[2],14,143,212,"",small,FG);
    history=label(pages[2],14,222,212,"",small,DIM);lv_obj_set_height(history,22);lv_label_set_long_mode(history,LV_LABEL_LONG_DOT);
    label(pages[3],14,4,210,"语音状态",large,FG);
    voice_state_title=label(pages[3],14,48,212,"",large,MINT);
    box(pages[3],14,96,212,88,PANEL,8);
    for(unsigned i=0;i<2;i++)voice_rows[i]=label(pages[3],26,111+(int)i*34,188,"",small,FG);
    voice_hint=label(pages[3],14,204,212,"",small,DIM);
    label(pages[4],14,4,210,"AI 状态",large,FG);
    agent_source=label(pages[4],14,48,212,"",&lv_font_montserrat_14,MINT);
    agent_status=label(pages[4],14,81,212,"",large,FG);
    box(pages[4],14,132,212,58,PANEL,8);
    agent_turns=label(pages[4],26,150,188,"",small,MINT);
    agent_hint=label(pages[4],14,210,212,"",small,DIM);
    recording=box(root,0,38,240,246,BG,0);hide(recording,true);
    record_dot=box(recording,14,23,6,6,MINT,3);
    label(recording,30,12,190,"正在录音",large,FG);
    duration=label(recording,14,57,156,"00:00",&lv_font_montserrat_32,MINT);
    box(recording,14,107,212,1,PANEL,0);
    for(unsigned i=0;i<15;i++) {
        bars[i]=box(recording,26+(int)i*13,162,6,3,MINT,2);
        lv_obj_set_style_opa(bars[i],LV_OPA_40+(int)i*LV_OPA_60/14,0);
    }
    record_title=label(recording,14,208,212,"等待声音",small,MINT);center(record_title);
    lv_obj_t *mic_caption=label(recording,14,228,212,"设备麦克风",small,DIM);center(mic_caption);
    create_pal(root);
    feedback=box(root,34,266,172,29,0x293D33,12);feedback_text=label(feedback,0,5,172,"",small,MINT);center(feedback_text);hide(feedback,true);
    lv_timer_create(animate,40,NULL);
}
void vibe_ui_battery(int soc) {
    if(soc<0) { lv_label_set_text(battery_text,"--");hide(battery_fill,true);return; }
    if(soc>100)soc=100;
    hide(battery_fill,false);lv_label_set_text_fmt(battery_text,"%d",soc);lv_obj_set_width(battery_fill,1+soc*14/100);tint(battery_fill,soc<15?PEACH:MINT);
}
void vibe_ui_page(unsigned index) {
    page=index%VIBE_PAGE_COUNT;
    for(unsigned i=0;i<VIBE_PAGE_COUNT;i++) { hide(pages[i],page!=i);lv_obj_set_width(dots[i],page==i?14:4);tint(dots[i],page==i?MINT:0x43584B); }
    hide(pal,page!=0&&!state.recording);
}
void vibe_ui_feedback(unsigned key,bool held) {
    for(unsigned i=0;i<3;i++)hide(keys[i],i!=key);
    lv_label_set_text(feedback_text,key==2?"我准备听啦":held?"收到长按指令":key==0?"上键已按下":"下键已按下");
    feedback_until=lv_tick_get()+650;hide(feedback,false);
}
void vibe_ui_update(const vibe_ui_state_t *next) {
    if(vibe_pal_mood(state.connected,state.recording,state.agent)!=vibe_pal_mood(next->connected,next->recording,next->agent))state_changed=lv_tick_get();
    if(next->recording&&!state.recording)memset(levels,0,sizeof(levels));
    state=*next;const vibe_pal_mood_t mood=vibe_pal_mood(state.connected,state.recording,state.agent);
    hide(recording,!state.recording);hide(pal,page!=0&&!state.recording);
    for(unsigned i=0;i<VIBE_PAGE_COUNT;i++)hide(dots[i],state.recording);
    lv_label_set_text(source,state.agent==0||!state.connected?"":state.agent_kind==1?"WORKBUDDY":"CODEX");
    lv_label_set_text(title,pal_title(mood));
    const char *hint_text=!state.connected?"在电脑应用里寻找设备":!state.microphone_ready?"麦克风正在准备":!state.voice_ready?"去电脑完成语音设置":state.agent==2?"任务正在进行中":state.agent==3?"去电脑确认后继续":state.agent==5||state.agent==6?"到电脑看看提示":"按住最下方录音键";
    lv_label_set_text(hint,hint_text);
    lv_label_set_text(home_meta,state.connected?(state.link_kind==1?"蓝牙在身边":"USB 在身边"):"小 V 正在等你");
    if(!state.connected&&state.ble_state==1) { lv_label_set_text(home_meta,"蓝牙可被发现");lv_label_set_text(home_usage,state.ble_name); }
    else if(state.stats_ready)lv_label_set_text_fmt(home_usage,"今日开口 %ld 次",state.voices);
    else lv_label_set_text(home_usage,"按住录音键，记录灵感");
    hide(usb_icon,!state.connected||state.link_kind!=0);
    hide(bluetooth_icon,!state.connected||state.link_kind!=1);
    hide(microphone_icon,!state.recording);
    lv_label_set_text(connection_title,state.connected?"连上啦，我在这里":"还没找到电脑，等一等");
    const char *ble_status=state.ble_state==1?"蓝牙可被发现":state.ble_state==2?"蓝牙正在连接":state.ble_state==3?"蓝牙已连接":state.ble_state==4?"蓝牙暂时不可用":"蓝牙正在准备";
    lv_label_set_text(ble_title,ble_status);
    lv_label_set_text(ble_device_name,state.ble_name[0]?state.ble_name:"VibeKey");
    lv_label_set_text(ble_help,state.ble_state==3?"已连接这台电脑\n断开后可重新连接":state.ble_state==4?"可以先用 USB 连接\n在电脑里检查设备固件":"电脑 Vibe Key 内点寻找\n选择上方名称连接\n无需在系统蓝牙中配对");
    if(state.ble_state==4)lv_label_set_text_fmt(history,"BLE %d",state.ble_error);
    else if(state.crc_errors||state.dropped)lv_label_set_text_fmt(history,"历史校验 %lu · 丢包 %lu",(unsigned long)state.crc_errors,(unsigned long)state.dropped);
    else lv_label_set_text(history,state.latest_hint[0]?state.latest_hint:"有问题时，电脑会告诉你");
    if(state.stats_ready) {
        lv_label_set_text_fmt(numbers[0],"%ld",state.voices);lv_label_set_text_fmt(numbers[1],"%ld.%ld",state.seconds/60,state.seconds%60*10/60);
        lv_label_set_text_fmt(numbers[2],"%ld",state.turns);lv_label_set_text_fmt(numbers[3],"%ld",state.presses);
    }
    lv_label_set_text_fmt(duration,"%02lu:%02lu",(unsigned long)(state.recording_ms/60000),(unsigned long)(state.recording_ms/1000%60));
    lv_label_set_text(record_title,state.level>3?"嗯，我在听":"等待声音");
    if(state.recording) { hide(feedback,true);feedback_until=0;for(unsigned i=0;i<3;i++)hide(keys[i],true); }
    lv_label_set_text(voice_state_title,!state.connected?"等待电脑连接":state.recording?"嗯，我在听":state.microphone_ready&&state.voice_ready?"已准备":"去电脑设置");
    lv_label_set_text_fmt(voice_rows[0],"麦克风  %s",state.microphone_ready?"已准备":"准备中");
    lv_label_set_text_fmt(voice_rows[1],"语音  %s",state.connected&&state.voice_ready?"已配置":"去电脑设置");
    lv_label_set_text(voice_hint,!state.connected?"打开电脑里的 Vibe Key":!state.voice_ready?"去电脑完成语音设置":"按住最下方录音键");
    lv_label_set_text(agent_source,!state.connected||!state.agent?"":state.agent_kind==1?"WORKBUDDY":"CODEX");
    const char *agent_text=!state.connected?"等待电脑连接":state.agent==0?"等待 AI 连接":state.agent==1?"已准备":state.agent==2?"任务正在进行中":state.agent==3?"去电脑确认后继续":state.agent==4?"这一轮做好啦":state.agent==5?"一起看看问题":"任务已中止";
    lv_label_set_text(agent_status,agent_text);
    if(state.connected&&state.stats_ready)lv_label_set_text_fmt(agent_turns,"今日结束 %ld 轮",state.turns);
    else lv_label_set_text(agent_turns,"等待电脑连接");
    lv_label_set_text(agent_hint,!state.connected||!state.agent?"打开电脑里的 Vibe Key":state.latest_hint[0]?state.latest_hint:"连接状态已同步");
}
