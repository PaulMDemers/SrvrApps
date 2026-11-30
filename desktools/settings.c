#include "app.h"
#include <stdio.h>
#include <srvros/desk_log.h>
#include <srvros/desktop_scale.h>
#include <string.h>
static struct desk_rect viewport(struct tool *t) { return (struct desk_rect){16,64,t->window.width-32,t->window.height-108}; }
static int cursor_extra_rows(int width) { return width>=372?0:72; }
static int cursor_section_height(int width) { return 164+cursor_extra_rows(width); }
static int display_section(int width) { return (width>=372?1610:1682)+cursor_section_height(width); }
static void cursor_controls_sync(struct tool *t) {
    for(unsigned i=0;i<DESK_CURSOR_ICON_COUNT;i++) t->cursor_icons[i].checked=t->preferences.cursor_icon==i;
    desk_slider_set(&t->cursor_scale,t->preferences.cursor_scale);
}
struct appearance_metrics { int preview_height,radio_y,chrome_height,selection_y,selection_height,button_y,button_height; };
static struct appearance_metrics appearance_metrics(struct tool *t) {
    if(viewport(t).h<160) return (struct appearance_metrics){52,92,15,19,9,31,16};
    return (struct appearance_metrics){68,108,19,26,12,43,18};
}
static int display_selection_fits(const struct tool *t) {
    return desk_scale_valid(t->display_scale) &&
        desk_scale_logical(t->display_width,t->display_scale)>=640 &&
        desk_scale_logical(t->display_height,t->display_scale)>=480;
}
static int visible(struct tool *t,int y,int h) {
    struct desk_rect r=viewport(t);return y>=r.y && y+h<=r.y+r.h;
}
static void offset_text(struct tool *t) {
    int value=t->preferences.utc_offset_minutes,abs=value<0?-value:value;char text[16];
    snprintf(text,sizeof(text),"%c%02d:%02d",value<0?'-':'+',abs/60,abs%60);
    desk_text_buffer_set(&t->name_text,text,strlen(text));
}
static void brightness_request(struct tool *t,unsigned value) {
    struct desk_packet p=desk_packet_new(DESK_BRIGHTNESS);p.value=value;p.serial=++t->brightness_serial;
    t->brightness_pending=!desk_send(t->window.server,&p);t->brightness_at=srv_ticks();
    if(!t->brightness_pending) { t->brightness_percent=-1;tool_layout(t);tool_status(t,"Brightness request could not be sent."); }
}
static int audio_available(const struct tool *t) {
    return t->audio.state==SRV_AUDIO_READY || t->audio.state==SRV_AUDIO_PLAYING;
}
static void audio_request(struct tool *t,unsigned operation,unsigned value) {
    if(t->audio_pending) {
        if(operation && (operation==SRV_AUDIO_STOP || t->audio_queued_op!=SRV_AUDIO_STOP)) {
            t->audio_queued_op=operation;t->audio_queued_value=value;
        }
        return;
    }
    struct desk_packet p=desk_packet_new(DESK_AUDIO);p.serial=++t->audio_serial;p.value=operation;p.width=value;
    t->audio_pending=!desk_send(t->window.server,&p);t->audio_at=srv_ticks();t->audio_requested=operation;
    if(!t->audio_pending && operation) tool_status(t,"Sound request could not be sent.");
}
void tool_settings_audio(struct tool *t,const struct desk_packet *p) {
    if(!t->audio_pending || p->serial!=t->audio_serial) return;
    struct srv_audio_status next;memcpy(&next,p->text,sizeof(next));
    t->audio_pending=0;
    if(next.version!=SRV_AUDIO_VERSION || next.state>SRV_AUDIO_FAULT || next.volume>100 || next.output>1) {
        tool_status(t,"Sound controller returned an invalid reply.");return;
    }
    int old_available=audio_available(t),changed=memcmp(&next,&t->audio,sizeof(next))!=0;
    int route_changed=t->audio.output!=next.output;
    int ownership_changed=(t->audio.capabilities^next.capabilities)&SRV_AUDIO_CAP_PCM_BUSY;t->audio=next;
    if(t->audio_requested==SRV_AUDIO_QUERY && !t->audio_volume.dragging && t->audio_wanted_volume<0) desk_slider_set(&t->audio_volume,next.volume);
    if(old_available!=audio_available(t) || ownership_changed) tool_layout(t);
    t->checks[11].checked=next.output==SRV_AUDIO_SPEAKERS;t->checks[12].checked=next.output==SRV_AUDIO_HEADPHONES;
    if(changed || route_changed) t->window.dirty=1;
    if(!t->audio_requested && t->audio_watch_op && !next.pending) {
        if(next.state==SRV_AUDIO_FAULT || next.state==SRV_AUDIO_UNAVAILABLE) {
            tool_status(t,"Sound device error. Diagnostics have been recorded.");t->audio_watch_op=0;
        } else if(next.state==SRV_AUDIO_READY) {
            tool_status(t,t->audio_watch_op==SRV_AUDIO_TEST?"Test sound finished.":
                t->audio_watch_op==SRV_AUDIO_STOP?"Sound stopped.":"Sound setting applied for this session.");
            t->audio_watch_op=0;
        }
    }
    if(t->audio_requested) {
        desk_log("desktools: sound operation=%d accepted=%d state=%u volume=%u output=%u\n",t->audio_requested,!p->value,next.state,next.volume,next.output);
        if(p->value) tool_status(t,"Sound is busy or unavailable. Try again.");
        else {
            t->audio_watch_op=t->audio_requested;
            tool_status(t,t->audio_requested==SRV_AUDIO_TEST?"Starting test sound…":
                t->audio_requested==SRV_AUDIO_STOP?"Stopping sound…":"Applying sound setting…");
        }
    }
}
static void display_request(struct tool *t,unsigned operation) {
    /* Countdown queries are read-only. A confirmation can supersede one;
     * its serial makes a late query reply harmless. */
    if(t->display_pending && (t->display_operation!=DESK_DISPLAY_QUERY || operation==DESK_DISPLAY_QUERY)) return;
    struct desk_packet p=desk_packet_new(DESK_DISPLAY);
    p.serial=t->display_serial+1;p.value=operation;
    p.width=t->display_width;p.height=t->display_height;p.x=(int32_t)t->display_scale;
    p.generation=t->display_token;
    int sent=desk_send(t->window.server,&p)==0;
    if(sent || !t->display_pending) {
        t->display_serial=p.serial;t->display_operation=(int)operation;
        t->display_at=srv_ticks();t->display_pending=sent;
    }
    if(!sent)tool_status(t,"Display request could not be sent.");
}
void tool_settings_display(struct tool *t,const struct desk_packet *p) {
    if(p->serial && (!t->display_pending || p->serial!=t->display_serial)) return;
    struct desk_display_state next;memcpy(&next,p->text,sizeof(next));
    if(next.mode_count>DESK_DISPLAY_MODES || next.phase>DESK_DISPLAY_TRIAL ||
       !desk_scale_valid(next.scale) || !next.width || next.width>3840 || !next.height || next.height>2160 ||
       (next.capabilities&~(DESK_DISPLAY_CAP_MODE_SET|DESK_DISPLAY_CAP_SCALE|DESK_DISPLAY_CAP_FRACTIONAL_SCALE)) ||
       (desk_scale_fractional(next.scale) && !(next.capabilities&DESK_DISPLAY_CAP_FRACTIONAL_SCALE)) ||
       p->value>DESK_DISPLAY_FAILED || (next.phase==DESK_DISPLAY_TRIAL && !p->generation)) {
        if(p->serial) t->display_pending=0;
        tool_status(t,"Display state is unavailable.");return;
    }
    for(unsigned i=0;i<next.mode_count;i++) if(!next.modes[i].width || next.modes[i].width>3840 ||
        !next.modes[i].height || next.modes[i].height>2160) {
        if(p->serial) t->display_pending=0;
        tool_status(t,"Display state is unavailable.");return;
    }
    unsigned old_phase=t->display.phase;int was_ready=t->display_ready;
    int geometry_changed=next.width!=t->display.width || next.height!=t->display.height || next.scale!=t->display.scale || next.capabilities!=t->display.capabilities || next.mode_count!=t->display.mode_count;
    if(p->serial) t->display_pending=0;
    t->display=next;t->display_token=p->generation;t->display_ready=1;
    if(!was_ready || old_phase || next.phase || !t->display_selection_dirty) {
        t->display_width=next.width;t->display_height=next.height;t->display_scale=next.scale;
        t->display_selection_dirty=0;
    }
    if(p->value!=DESK_DISPLAY_OK) tool_status(t,p->value==DESK_DISPLAY_UNSUPPORTED?"Display change is unavailable.":p->value==DESK_DISPLAY_BUSY?"Display is busy. Try again.":"Display change failed.");
    else if(next.phase) tool_status(t,"Keep these display settings?");
    else if(old_phase) tool_status(t,"Display trial ended.");
    /* Reveal the confirmation once; subsequent countdown updates must not
     * pull the user away if they scroll elsewhere during the trial. */
    if(old_phase!=DESK_DISPLAY_TRIAL && next.phase==DESK_DISPLAY_TRIAL) {
        /* If the viewport is exceptionally short, prioritize the buttons. */
        int section=display_section(t->window.width);
        int height=viewport(t).h;
        int target=section+(height<144?144-height:0);
        desk_scrollbar_scroll(&t->settings_scroll,target-t->settings_scroll.offset);
    }
    if(!was_ready || old_phase!=next.phase || geometry_changed || (p->serial && t->display_operation!=DESK_DISPLAY_QUERY)) tool_layout(t);
    else t->window.dirty=1;
}
void tool_settings_tick(struct tool *t) {
    if(t->display_pending && (uint64_t)srv_ticks()-t->display_at>500) {
        t->display_pending=0;t->display_ready=0;tool_status(t,"Display request was not confirmed.");
    }
    if(t->window.server && !t->display_pending && (!t->display_serial || (!t->display_ready && (uint64_t)srv_ticks()-t->display_at>=500) ||
       (t->display.phase==DESK_DISPLAY_TRIAL && (uint64_t)srv_ticks()-t->display_at>=100)))
        display_request(t,DESK_DISPLAY_QUERY);
    if(t->appearance_pending && (uint64_t)srv_ticks()-t->appearance_at>500) {
        t->appearance_pending=0;tool_status(t,"Appearance request was not confirmed. Try again.");
    }
    if(t->window.server && !t->audio_pending) {
        if(t->audio_queued_op) {
            unsigned op=t->audio_queued_op,value=t->audio_queued_value;t->audio_queued_op=0;audio_request(t,op,value);
        } else if(t->audio_wanted_volume>=0) {
            unsigned volume=(unsigned)t->audio_wanted_volume;t->audio_wanted_volume=-1;audio_request(t,SRV_AUDIO_VOLUME,volume);
        } else if(!t->audio_serial || (uint64_t)srv_ticks()-t->audio_at>=100) audio_request(t,SRV_AUDIO_QUERY,0);
    }
    if(t->audio_pending && (uint64_t)srv_ticks()-t->audio_at>500) {
        t->audio_pending=0;t->audio.state=SRV_AUDIO_UNAVAILABLE;tool_layout(t);tool_status(t,"Sound controller did not respond.");
    }
    if(t->window.server && (!t->brightness_serial || t->brightness_refresh) && !t->brightness_pending) {
        t->brightness_refresh=0;brightness_request(t,0);
    }
    if(t->brightness_pending && (uint64_t)srv_ticks()-t->brightness_at>500) {
        t->brightness_pending=0;t->brightness_percent=-1;tool_layout(t);tool_status(t,"Brightness controller did not respond.");
    }
}
void tool_settings_brightness(struct tool *t,const struct desk_packet *p) {
    if(!t->brightness_pending || p->serial!=t->brightness_serial) return;
    t->brightness_pending=0;
    int old=t->brightness_percent;t->brightness_percent=p->value<=100?(int)p->value:-1;
    if(t->brightness_percent>=0) desk_slider_set(&t->brightness,t->brightness_percent);
    if((old<0)!=(t->brightness_percent<0)) tool_layout(t);
    t->window.dirty=1;
    desk_log("desktools: brightness percent=%d\n",t->brightness_percent);
    if(t->brightness_percent<0) tool_status(t,"Brightness is unavailable on this system.");
    else if(t->brightness_serial>1) tool_status(t,"Brightness applied for this session.");
}
void tool_settings_init(struct tool *t) {
    t->audio_wanted_volume=-1;
    desk_slider_init(&t->audio_volume);desk_slider_range(&t->audio_volume,0,100,1);
    t->brightness_percent=-1;desk_slider_init(&t->brightness);desk_slider_range(&t->brightness,5,100,1);
    t->preferences=desk_preferences_default();t->preferences_status=DESK_PREF_LOADING;offset_text(t);
    for(unsigned i=0;i<3;i++) desk_ui_add(&t->ui,SETTINGS_STYLE_SILVER+i,DESK_CONTROL_CHECK,&t->checks[19+i],"");
    static const char *appearance[]={"Blue","Graphite","Teal","Solid","Subtle","Clear"};
    for(unsigned i=0;i<6;i++) desk_ui_add(&t->ui,SETTINGS_ACCENT_BLUE+i,DESK_CONTROL_CHECK,&t->checks[13+i],appearance[i]);
    static const char *labels[]={"Standard","Larger","24-hour clock","Show date","Blue","Sand","Slate"};
    for(unsigned i=0;i<7;i++) desk_ui_add(&t->ui,i+1,DESK_CONTROL_CHECK,&t->checks[i],labels[i]);
    desk_slider_init(&t->pointer_speed);desk_slider_range(&t->pointer_speed,1,5,1);
    desk_ui_add(&t->ui,TOOL_NAME,DESK_CONTROL_EDIT,&t->name,NULL);
    desk_ui_add(&t->ui,8,DESK_CONTROL_BUTTON,&t->buttons[0],"Apply");
    desk_ui_add(&t->ui,9,DESK_CONTROL_BUTTON,&t->buttons[1],"UTC");
    desk_ui_add(&t->ui,SETTINGS_POINTER_SPEED,DESK_CONTROL_SLIDER,&t->pointer_speed,NULL);
    desk_ui_add(&t->ui,SETTINGS_POINTER_ACCELERATION,DESK_CONTROL_CHECK,&t->checks[7],"Accelerate fast swipes");
    desk_ui_add(&t->ui,SETTINGS_DISABLE_WHILE_TYPING,DESK_CONTROL_CHECK,&t->checks[8],"Disable while typing");
    desk_ui_add(&t->ui,SETTINGS_TAP_CLICK,DESK_CONTROL_CHECK,&t->checks[9],"Tap to click");
    desk_ui_add(&t->ui,SETTINGS_TWO_FINGER_TAP,DESK_CONTROL_CHECK,&t->checks[10],"Two-finger tap to right-click");
    static const char *icons[]={"Arrow","Triangle","Crosshair"};
    for(unsigned i=0;i<DESK_CURSOR_ICON_COUNT;i++)
        desk_ui_add(&t->ui,SETTINGS_CURSOR_ICON+i,DESK_CONTROL_CHECK,&t->cursor_icons[i],icons[i]);
    desk_slider_init(&t->cursor_scale);
    desk_slider_range(&t->cursor_scale,DESK_CURSOR_SCALE_MIN,DESK_CURSOR_SCALE_MAX,DESK_CURSOR_SCALE_STEP);
    desk_ui_add(&t->ui,SETTINGS_CURSOR_SCALE,DESK_CONTROL_SLIDER,&t->cursor_scale,NULL);
    desk_ui_add(&t->ui,SETTINGS_BRIGHTNESS,DESK_CONTROL_SLIDER,&t->brightness,NULL);
    desk_ui_add(&t->ui,SETTINGS_AUDIO_VOLUME,DESK_CONTROL_SLIDER,&t->audio_volume,NULL);
    desk_ui_add(&t->ui,SETTINGS_AUDIO_SPEAKERS,DESK_CONTROL_CHECK,&t->checks[11],"Speakers");
    desk_ui_add(&t->ui,SETTINGS_AUDIO_HEADPHONES,DESK_CONTROL_CHECK,&t->checks[12],"Headphones");
    desk_ui_add(&t->ui,SETTINGS_AUDIO_TEST,DESK_CONTROL_BUTTON,&t->buttons[16],"Test sound");
    desk_ui_add(&t->ui,SETTINGS_AUDIO_STOP,DESK_CONTROL_BUTTON,&t->buttons[17],"Stop");
    desk_ui_add(&t->ui,SETTINGS_DISPLAY_MODE,DESK_CONTROL_BUTTON,&t->buttons[18],"Next resolution");
    desk_ui_add(&t->ui,SETTINGS_DISPLAY_SCALE,DESK_CONTROL_BUTTON,&t->buttons[19],"Change scale");
    desk_ui_add(&t->ui,SETTINGS_DISPLAY_APPLY,DESK_CONTROL_BUTTON,&t->buttons[20],"Apply");
    desk_ui_add(&t->ui,SETTINGS_DISPLAY_KEEP,DESK_CONTROL_BUTTON,&t->buttons[21],"Keep");
    desk_ui_add(&t->ui,SETTINGS_DISPLAY_REVERT,DESK_CONTROL_BUTTON,&t->buttons[22],"Revert");
    desk_ui_add(&t->ui,SETTINGS_WIFI,DESK_CONTROL_BUTTON,&t->buttons[23],"Wi-Fi");
    tool_status(t,"Loading saved preferences…");
}
void tool_settings_layout(struct tool *t) {
    struct desk_rect view=viewport(t);
    int old_limit=desk_scrollbar_limit(&t->settings_scroll);
    int at_bottom=old_limit>0 && t->settings_scroll.offset==old_limit;
    int w=t->window.width;
    desk_scrollbar_configure(&t->settings_scroll,(struct desk_rect){w-28,view.y,12,view.h},
        (w>=372?1912:1984)+cursor_section_height(w),view.h);
    if(at_bottom) desk_scrollbar_scroll(&t->settings_scroll,desk_scrollbar_limit(&t->settings_scroll));
    int top=64-t->settings_scroll.offset;
    int column=(w-64)/3;struct appearance_metrics metrics=appearance_metrics(t);
    for(int i=0;i<3;i++)
        desk_check_configure(&t->checks[19+i],(struct desk_rect){24+i*column,top+metrics.radio_y,column,32},
            visible(t,top+metrics.radio_y,32),t->preferences.theme_style==(unsigned)i,1);
    for(int i=0;i<6;i++) {
        int row=top+180+i*36+(i>=3?32:0);
        desk_check_configure(&t->checks[13+i],(struct desk_rect){24,row,w-64,32},visible(t,row,32),
            i<3?t->preferences.theme_accent==(unsigned)i:t->preferences.glass_level==(unsigned)(i-3),1);
    }
    int y=top+440;
    desk_check_configure(&t->checks[0],(struct desk_rect){24,y+52,112,32},visible(t,y+52,32),t->preferences.text_size==16,1);
    desk_check_configure(&t->checks[1],(struct desk_rect){148,y+52,96,32},visible(t,y+52,32),t->preferences.text_size==20,1);
    desk_check_configure(&t->checks[2],(struct desk_rect){24,y+172,w-64,30},visible(t,y+172,30),(t->preferences.clock_flags&DESK_CLOCK_24H)!=0,0);
    desk_check_configure(&t->checks[3],(struct desk_rect){24,y+208,w-64,30},visible(t,y+208,30),(t->preferences.clock_flags&DESK_CLOCK_DATE)!=0,0);
    desk_edit_configure(&t->name,(struct desk_rect){24,y+284,112,34},&desk_font_16,visible(t,y+284,34));
    desk_button_configure(&t->buttons[23],(struct desk_rect){w-112,16,88,30},1);
    desk_button_configure(&t->buttons[0],(struct desk_rect){148,y+285,w>=372?112:w-184,32},visible(t,y+285,32));
    desk_button_configure(&t->buttons[1],(struct desk_rect){272,y+285,64,32},visible(t,y+285,32) && w>=372);
    for(int i=0;i<3;i++) {
        int row=y+394+(w>=372?0:i*36);
        desk_check_configure(&t->checks[i+4],(struct desk_rect){24+(w>=372?i*100:0),row,92,32},
            visible(t,row,32),t->preferences.wallpaper==(unsigned)i,1);
    }
    int py=y+(w>=372?460:532);
    int below=py+cursor_section_height(w);
    int display=top+display_section(w),ready=t->display_ready && (!t->display_pending || t->display_operation==DESK_DISPLAY_QUERY);
    int trial=t->display.phase==DESK_DISPLAY_TRIAL;
    desk_button_configure(&t->buttons[18],(struct desk_rect){24,display+72,140,32},ready && !trial && (t->display.capabilities&DESK_DISPLAY_CAP_MODE_SET) && t->display.mode_count>1 && visible(t,display+72,32));
    desk_button_configure(&t->buttons[19],(struct desk_rect){172,display+72,w-208<140?w-208:140,32},ready && !trial && (t->display.capabilities&DESK_DISPLAY_CAP_SCALE) && visible(t,display+72,32));
    desk_button_configure(&t->buttons[20],trial?(struct desk_rect){0}:(struct desk_rect){24,display+112,88,32},ready && !trial && t->display_selection_dirty && display_selection_fits(t) && visible(t,display+112,32));
    desk_button_configure(&t->buttons[21],!trial?(struct desk_rect){0}:(struct desk_rect){24,display+112,88,32},ready && trial && visible(t,display+112,32));
    desk_button_configure(&t->buttons[22],!trial?(struct desk_rect){0}:(struct desk_rect){120,display+112,88,32},ready && trial && visible(t,display+112,32));
    int sound=below+420,available=audio_available(t),controls=available && !(t->audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY);
    desk_slider_configure(&t->audio_volume,(struct desk_rect){24,sound+76,w-72,32},controls && visible(t,sound+76,32));
    desk_check_configure(&t->checks[11],(struct desk_rect){24,sound+120,120,32},controls && visible(t,sound+120,32),t->audio.output==0,1);
    desk_check_configure(&t->checks[12],(struct desk_rect){156,sound+120,w-200,32},controls && (t->audio.capabilities&SRV_AUDIO_CAP_HEADPHONES) && visible(t,sound+120,32),t->audio.output==1,1);
    desk_button_configure(&t->buttons[16],(struct desk_rect){24,sound+164,128,32},controls && visible(t,sound+164,32));
    desk_button_configure(&t->buttons[17],(struct desk_rect){164,sound+164,80,32},available && visible(t,sound+164,32));
    desk_slider_configure(&t->pointer_speed,(struct desk_rect){24,py+40,w-72,32},visible(t,py+40,32));
    desk_slider_set(&t->pointer_speed,t->preferences.pointer_speed);
    desk_slider_configure(&t->brightness,(struct desk_rect){24,below+332,w-72,32},t->brightness_percent>=0 && visible(t,below+332,32));
    desk_check_configure(&t->checks[9],(struct desk_rect){24,py+208,w-64,32},visible(t,py+208,32),t->preferences.tap_to_click,0);
    desk_check_configure(&t->checks[10],(struct desk_rect){24,py+248,w-64,32},visible(t,py+248,32),t->preferences.two_finger_tap,0);
    desk_check_configure(&t->checks[8],(struct desk_rect){24,py+128,w-64,32},visible(t,py+128,32),t->preferences.disable_while_typing,0);
    desk_check_configure(&t->checks[7],(struct desk_rect){24,py+88,w-64,32},visible(t,py+88,32),t->preferences.pointer_acceleration,0);
    int stacked=cursor_extra_rows(w)!=0;
    for(int i=0;i<DESK_CURSOR_ICON_COUNT;i++) {
        int row=py+328+(stacked?i*36:0);
        struct desk_rect frame={24+(stacked?0:i*column),row,stacked?w-64:column,32};
        desk_check_configure(&t->cursor_icons[i],frame,visible(t,row,32),t->preferences.cursor_icon==(unsigned)i,1);
    }
    int scale_row=py+412+cursor_extra_rows(w);
    desk_slider_configure(&t->cursor_scale,(struct desk_rect){24,scale_row,w-72,32},visible(t,scale_row,32));
    desk_slider_set(&t->cursor_scale,t->preferences.cursor_scale);
}
void tool_settings_draw(struct tool *t,struct desk_canvas *c) {
    struct desk_theme resolved=desk_app_theme(&t->window);const struct desk_theme *theme=&resolved;struct desk_rect old=c->clip,view=viewport(t);
    desk_text(c,theme->heading,24,20,"Desktop settings",theme->text);
    desk_clip(c,desk_intersect(old,(struct desk_rect){view.x,view.y,view.w-16,view.h}));
    int top=64-t->settings_scroll.offset;
    desk_label_draw(c,(struct desk_rect){24,top+4,c->width-64,28},theme->body,"Appearance",theme->text);
    int column=(t->window.width-64)/3;struct appearance_metrics metrics=appearance_metrics(t);
    static const char *styles[]={"Silver","Aero","Aqua"};
    for(int i=0;i<3;i++) {
        desk_label_draw(c,(struct desk_rect){24+i*column+22,top+metrics.radio_y+(32-theme->body->line_height)/2,column-22,theme->body->line_height},theme->body,styles[i],theme->text);
        struct desk_theme preview;
        if(desk_theme_configure_style(&preview,(unsigned)i,t->preferences.theme_accent,t->preferences.glass_level,16)) continue;
        int x=24+i*column;
        struct desk_rect window={x+2,top+36,column-8,metrics.preview_height};
        desk_theme_panel(c,window,&preview,0,0);
        desk_theme_glass(c,(struct desk_rect){window.x+1,window.y+1,window.w-2,metrics.chrome_height},preview.chrome_top,preview.chrome_bottom,preview.glass_alpha,preview.corner_radius);
        desk_theme_selection(c,(struct desk_rect){window.x+7,window.y+metrics.selection_y,window.w-14,metrics.selection_height},&preview);
        struct desk_button sample={0};
        desk_button_configure(&sample,(struct desk_rect){window.x+7,window.y+metrics.button_y,window.w-14,metrics.button_height},1);
        desk_button_draw(c,&sample,"",&preview);
    }
    desk_label_draw(c,(struct desk_rect){24,top+148,c->width-64,28},theme->body,"Accent color",theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+292,c->width-64,28},theme->body,"Window glass",theme->text);
    int y=top+440;
    desk_label_draw(c,(struct desk_rect){24,y+4,c->width-64,28},theme->body,"Document text size",theme->text);
    desk_label_draw(c,(struct desk_rect){24,y+98,c->width-64,32},t->body_size==20?theme->heading:theme->body,
        "The quick brown fox jumps over the lazy dog.",theme->text);
    desk_label_draw(c,(struct desk_rect){24,y+140,c->width-64,28},theme->body,"Menu-bar clock",theme->text);
    desk_label_draw(c,(struct desk_rect){24,y+250,c->width-64,28},theme->body,"Fixed UTC offset (±HH:MM)",theme->text);
    desk_label_draw(c,(struct desk_rect){24,y+326,c->width-64,28},theme->body,"Daylight-saving changes are manual.",theme->muted);
    desk_label_draw(c,(struct desk_rect){24,y+360,c->width-64,28},theme->body,"Desktop color",theme->text);
    int py=y+(t->window.width>=372?460:532);char label[64];
    snprintf(label,sizeof(label),"Trackpad speed: %u of 5",t->preferences.pointer_speed);
    desk_label_draw(c,(struct desk_rect){24,py,c->width-64,28},theme->body,label,theme->text);
    desk_label_draw(c,(struct desk_rect){24,py+168,c->width-64,28},theme->body,"Off: type and move together.",theme->muted);
    desk_label_draw(c,(struct desk_rect){24,py+292,c->width-64,28},theme->body,"Cursor shape",theme->text);
    snprintf(label,sizeof(label),"Cursor scale: %u%%",t->preferences.cursor_scale);
    desk_label_draw(c,(struct desk_rect){24,py+376+cursor_extra_rows(t->window.width),c->width-64,28},theme->body,label,theme->text);
    int below=py+cursor_section_height(t->window.width);
    if(t->brightness_percent>=0) snprintf(label,sizeof(label),"Display brightness: %d%%",t->brightness_percent);
    else snprintf(label,sizeof(label),"Display brightness: unavailable");
    desk_label_draw(c,(struct desk_rect){24,below+296,c->width-64,28},theme->body,label,theme->text);
    desk_label_draw(c,(struct desk_rect){24,below+372,c->width-64,28},theme->body,"5–100% · applies to this session",theme->muted);
    int sound=below+420;
    static const char *states[]={"Sound · not enabled","Sound · unavailable","Sound · ready","Sound · playing","Sound · device error"};
    desk_label_draw(c,(struct desk_rect){24,sound,c->width-64,28},theme->body,states[t->audio.state<=SRV_AUDIO_FAULT?t->audio.state:SRV_AUDIO_FAULT],theme->text);
    snprintf(label,sizeof(label),"Output volume: %d%%",t->audio_volume.value);
    desk_label_draw(c,(struct desk_rect){24,sound+40,c->width-64,28},theme->body,label,theme->text);
    desk_label_draw(c,(struct desk_rect){24,sound+212,c->width-64,28},theme->body,(t->audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY)?"Stop playback to change sound settings.":"A short, quiet test tone",theme->muted);
    desk_label_draw(c,(struct desk_rect){24,sound+248,c->width-64,28},theme->body,(t->audio.capabilities&SRV_AUDIO_CAP_JACK_SENSE)?(t->audio.headphone_present?"Headphones connected.":"No headphones detected."):(t->audio.capabilities&SRV_AUDIO_CAP_HEADPHONES)?"Choose headphones after plugging them in.":audio_available(t)?"Speaker output only.":"Sound output is unavailable in this session.",theme->muted);
    int display=top+display_section(t->window.width);
    desk_label_draw(c,(struct desk_rect){24,display,c->width-64,28},theme->body,"Display",theme->text);
    if(t->display_ready) snprintf(label,sizeof(label),"Current: %u x %u · %s",t->display.width,t->display.height,desk_scale_label(t->display.scale));
    else snprintf(label,sizeof(label),"Display information unavailable");
    desk_label_draw(c,(struct desk_rect){24,display+32,c->width-64,28},theme->body,label,theme->text);
    if(t->display.phase) snprintf(label,sizeof(label),"Reverts in %u seconds",t->display.remaining_seconds);
    else if(t->display_selection_dirty) snprintf(label,sizeof(label),"Selected: %u x %u · %s",t->display_width,t->display_height,desk_scale_label(t->display_scale));
    else snprintf(label,sizeof(label),"%s",(t->display.capabilities&DESK_DISPLAY_CAP_MODE_SET)?"Choose display settings.":"Resolution switching unavailable.");
    desk_label_draw(c,(struct desk_rect){24,display+152,c->width-64,28},theme->body,label,theme->muted);
    if(t->display_ready && t->display_selection_dirty && !display_selection_fits(t))
        desk_label_draw(c,(struct desk_rect){24,display+184,c->width-64,28},theme->body,"This scale needs a higher resolution.",theme->muted);
    desk_ui_draw(c,&t->ui,theme);c->clip=old;
    desk_button_draw(c,&t->buttons[23],"Wi-Fi",theme);
    if(desk_scrollbar_limit(&t->settings_scroll)>0) desk_scrollbar_draw(c,&t->settings_scroll,theme);
}
static void request(struct tool *t,const struct desk_preferences *value,unsigned mask) {
    if(desk_app_preferences(&t->window,value,mask)) {
        tool_status(t,"The setting could not be applied. Try again.");tool_layout(t);return;
    }
    desk_preferences_merge(&t->preferences,value,mask);t->body_size=t->preferences.text_size;
    if(mask&DESK_PREF_CURSOR) cursor_controls_sync(t);
    else if(mask&~DESK_PREF_POINTER) tool_layout(t);
    else { desk_slider_set(&t->pointer_speed,t->preferences.pointer_speed);t->checks[7].checked=t->preferences.pointer_acceleration;t->checks[8].checked=t->preferences.disable_while_typing;
        t->checks[9].checked=t->preferences.tap_to_click;t->checks[10].checked=t->preferences.two_finger_tap; }
    tool_status(t,"Applying preference…");
}
void tool_settings_action(struct tool *t,struct desk_action a) {
    int activated=(a.flags&DESK_WIDGET_ACTIVATED)!=0;
    struct desk_preferences value=t->preferences;
    if(activated && a.id==SETTINGS_WIFI) tool_launch(t,DESK_APP_SETTINGS,"--wifi");
    else if(activated && a.id==SETTINGS_DISPLAY_MODE && t->buttons[18].enabled) {
        unsigned i=0;while(i<t->display.mode_count && (t->display.modes[i].width!=t->display_width || t->display.modes[i].height!=t->display_height)) i++;
        i=i<t->display.mode_count?(i+1)%t->display.mode_count:0;t->display_width=t->display.modes[i].width;t->display_height=t->display.modes[i].height;
        t->display_selection_dirty=t->display_width!=t->display.width || t->display_height!=t->display.height || t->display_scale!=t->display.scale;tool_layout(t);
    } else if(activated && a.id==SETTINGS_DISPLAY_SCALE && t->buttons[19].enabled) {
        if(t->display.capabilities&DESK_DISPLAY_CAP_FRACTIONAL_SCALE) {
            static const unsigned choices[]={1,DESK_SCALE_125,DESK_SCALE_150,DESK_SCALE_175,2};
            unsigned i=0;while(i<4 && choices[i]!=t->display_scale)i++;
            t->display_scale=choices[(i+1)%5];
        } else t->display_scale=t->display_scale==1?2:1;
        t->display_selection_dirty=t->display_width!=t->display.width || t->display_height!=t->display.height || t->display_scale!=t->display.scale;tool_layout(t);
    } else if(activated && a.id==SETTINGS_DISPLAY_APPLY && t->buttons[20].enabled) { display_request(t,DESK_DISPLAY_APPLY);tool_layout(t);
    } else if(activated && a.id==SETTINGS_DISPLAY_KEEP && t->buttons[21].enabled) { display_request(t,DESK_DISPLAY_KEEP);tool_layout(t);
    } else if(activated && a.id==SETTINGS_DISPLAY_REVERT && t->buttons[22].enabled) { display_request(t,DESK_DISPLAY_REVERT);tool_layout(t);
    } else if(activated && a.id>=SETTINGS_ACCENT_BLUE && a.id<=SETTINGS_STYLE_AQUA) {
        unsigned mask=a.id<=SETTINGS_ACCENT_TEAL?DESK_PREF_ACCENT:a.id<=SETTINGS_GLASS_CLEAR?DESK_PREF_GLASS:DESK_PREF_STYLE;
        value=t->preferences;
        if(mask==DESK_PREF_ACCENT) value.theme_accent=a.id-SETTINGS_ACCENT_BLUE;
        else if(mask==DESK_PREF_GLASS) value.glass_level=a.id-SETTINGS_GLASS_SOLID;
        else value.theme_style=a.id-SETTINGS_STYLE_SILVER;
        if(desk_app_preferences(&t->window,&value,mask)) tool_status(t,"Appearance request could not be sent.");
        else { t->appearance_requested=value;t->appearance_pending=mask;t->appearance_at=srv_ticks();tool_status(t,"Applying appearance…"); }
        for(int i=0;i<6;i++) t->checks[13+i].checked=i<3?t->preferences.theme_accent==(unsigned)i:t->preferences.glass_level==(unsigned)(i-3);
        for(int i=0;i<3;i++) t->checks[19+i].checked=t->preferences.theme_style==(unsigned)i;
        t->window.dirty=1;
    } else if(a.id==SETTINGS_AUDIO_VOLUME && (a.flags&DESK_WIDGET_CHANGED) && audio_available(t)) {
        t->audio_wanted_volume=t->audio_volume.value;
    } else if(activated && (a.id==SETTINGS_AUDIO_TEST || a.id==SETTINGS_AUDIO_STOP)) {
        audio_request(t,a.id==SETTINGS_AUDIO_TEST?SRV_AUDIO_TEST:SRV_AUDIO_STOP,0);
    } else if(activated && (a.id==SETTINGS_AUDIO_SPEAKERS || a.id==SETTINGS_AUDIO_HEADPHONES)) {
        audio_request(t,SRV_AUDIO_OUTPUT,a.id==SETTINGS_AUDIO_HEADPHONES);
    } else if(a.id==SETTINGS_BRIGHTNESS && (a.flags&DESK_WIDGET_CHANGED) && t->brightness_percent>=0) {
        brightness_request(t,t->brightness.value);
    } else if(activated && a.id>=SETTINGS_CURSOR_ICON && a.id<SETTINGS_CURSOR_SCALE) {
        value.cursor_icon=a.id-SETTINGS_CURSOR_ICON;request(t,&value,DESK_PREF_CURSOR_ICON);
    } else if(a.id==SETTINGS_CURSOR_SCALE && (a.flags&DESK_WIDGET_CHANGED)) {
        value.cursor_scale=t->cursor_scale.value;request(t,&value,DESK_PREF_CURSOR_SCALE);
    } else if(a.id==SETTINGS_POINTER_SPEED && (a.flags&DESK_WIDGET_CHANGED)) {
        value.pointer_speed=t->pointer_speed.value;request(t,&value,DESK_PREF_POINTER_SPEED);
    } else if(activated && a.id==SETTINGS_POINTER_ACCELERATION) {
        value.pointer_acceleration=t->checks[7].checked;request(t,&value,DESK_PREF_POINTER_ACCELERATION);
    } else if(activated && a.id==SETTINGS_DISABLE_WHILE_TYPING) {
        value.disable_while_typing=t->checks[8].checked;request(t,&value,DESK_PREF_DISABLE_WHILE_TYPING);
    } else if(activated && a.id==SETTINGS_TAP_CLICK) {
        value.tap_to_click=t->checks[9].checked;request(t,&value,DESK_PREF_TAP_CLICK);
    } else if(activated && a.id==SETTINGS_TWO_FINGER_TAP) {
        value.two_finger_tap=t->checks[10].checked;request(t,&value,DESK_PREF_TWO_FINGER_TAP);
    } else if(activated && (a.id==1 || a.id==2)) { value.text_size=a.id==1?16:20;request(t,&value,DESK_PREF_TEXT); }
    else if(activated && (a.id==3 || a.id==4)) {
        unsigned bit=a.id==3?DESK_CLOCK_24H:DESK_CLOCK_DATE;
        value.clock_flags=(value.clock_flags&~bit)|(t->checks[a.id-1].checked?bit:0);
        request(t,&value,a.id==3?DESK_PREF_FORMAT:DESK_PREF_DATE);
    } else if(activated && a.id>=5 && a.id<=7) { value.wallpaper=a.id-5;request(t,&value,DESK_PREF_WALLPAPER); }
    else if((activated && a.id==8) || (a.id==TOOL_NAME && (a.flags&DESK_EDIT_SUBMIT))) {
        const char *text=t->name_text.data;
        if(t->name_text.length!=6 || (text[0]!='+' && text[0]!='-') || text[3]!=':' ||
            text[1]<'0' || text[1]>'9' || text[2]<'0' || text[2]>'9' ||
            text[4]<'0' || text[4]>'5' || text[5]<'0' || text[5]>'9') {
            tool_status(t,"Use a signed offset such as -04:00 or +05:30.");return;
        }
        int minutes=((text[1]-'0')*10+text[2]-'0')*60+(text[4]-'0')*10+text[5]-'0';
        value.utc_offset_minutes=text[0]=='-'?-minutes:minutes;
        if(!desk_preferences_valid(&value)) { tool_status(t,"Offset must be -12:00 to +14:00, in 15-minute steps.");return; }
        request(t,&value,DESK_PREF_OFFSET);
    } else if(activated && a.id==9) { value.utc_offset_minutes=0;request(t,&value,DESK_PREF_OFFSET);offset_text(t); }
}
void tool_settings_receive(struct tool *t,const struct desk_packet *packet) {
    struct desk_preferences value;memcpy(&value,packet->text,sizeof(value));
    if(!desk_preferences_valid(&value) || packet->value>DESK_PREF_CONFLICT) return;
    int size_changed=value.text_size!=t->preferences.text_size;
    if(t->appearance_pending &&
       (!(t->appearance_pending&DESK_PREF_ACCENT) || value.theme_accent==t->appearance_requested.theme_accent) &&
       (!(t->appearance_pending&DESK_PREF_GLASS) || value.glass_level==t->appearance_requested.glass_level) &&
       (!(t->appearance_pending&DESK_PREF_STYLE) || value.theme_style==t->appearance_requested.theme_style)) t->appearance_pending=0;
    int offset_changed=value.utc_offset_minutes!=t->preferences.utc_offset_minutes;
    t->preferences=value;t->body_size=value.text_size;t->preferences_status=packet->value;
    if(offset_changed) offset_text(t);
    static const char *status[]={"Loading saved preferences…","Preferences ready · changes are saved automatically.",
        "Applied · saving preferences…","Applied for this session · preferences could not be saved.",
        "Applied for this session · the settings file changed elsewhere."};
    tool_status(t,status[packet->value]);
    /* A save acknowledgement changes status, not geometry or interaction.
     * Relayout here would disarm a click held while the worker finishes. */
    if(size_changed) tool_layout(t);
    else {
        t->checks[0].checked=value.text_size==16;t->checks[1].checked=value.text_size==20;
        t->checks[2].checked=(value.clock_flags&DESK_CLOCK_24H)!=0;t->checks[3].checked=(value.clock_flags&DESK_CLOCK_DATE)!=0;
        for(int i=0;i<3;i++) t->checks[4+i].checked=value.wallpaper==(unsigned)i;
        t->checks[7].checked=value.pointer_acceleration;t->checks[8].checked=value.disable_while_typing;
        t->checks[9].checked=value.tap_to_click;t->checks[10].checked=value.two_finger_tap;
        desk_slider_set(&t->pointer_speed,value.pointer_speed);
        cursor_controls_sync(t);
        for(int i=0;i<6;i++) t->checks[13+i].checked=i<3?value.theme_accent==(unsigned)i:value.glass_level==(unsigned)(i-3);
        for(int i=0;i<3;i++) t->checks[19+i].checked=value.theme_style==(unsigned)i;
        t->window.dirty=1;
    }
    if(t->appearance_pending) tool_status(t,"Applying appearance…");
}
int tool_settings_pointer(struct tool *t,struct desk_widget_event e) {
    if(e.type==DESK_WIDGET_CANCEL) {
        t->settings_capture=0;desk_scrollbar_event(&t->settings_scroll,e);return 0;
    }
    if(e.pressed && e.down && desk_widget_contains(t->settings_scroll.track,e.x,e.y)) {
        t->settings_capture=1;desk_ui_pointer(&t->ui,(struct desk_widget_event){.type=DESK_WIDGET_CANCEL},0);
    }
    if(!t->settings_capture) return 0;
    unsigned flags=desk_scrollbar_event(&t->settings_scroll,e);
    if(flags&DESK_WIDGET_CHANGED) { tool_settings_layout(t);desk_ui_layout_changed(&t->ui); }
    if(flags&DESK_WIDGET_REDRAW) t->window.dirty=1;
    if(!e.down) t->settings_capture=0;
    return 1;
}
void tool_settings_scroll(struct tool *t,int delta) {
    if(t->settings_capture) return;
    if(desk_scrollbar_scroll(&t->settings_scroll,delta)&DESK_WIDGET_CHANGED) {
        tool_settings_layout(t);desk_ui_layout_changed(&t->ui);t->window.dirty=1;
    }
}
