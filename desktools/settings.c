#include <srvros/account_lock.h>
#include "app.h"
#include <pwd.h>
#include <stdio.h>
#include <srvros/desk_log.h>
#include <srvros/desk_paths.h>
#include <srvros/desk_wallpaper_draw.h>
#include <srvros/desktop_scale.h>
#include <string.h>
#include <unistd.h>
static struct desk_rect viewport(struct tool *t) { return (struct desk_rect){16,64,t->window.width-32,t->window.height-108}; }
enum { DEVICES_BRIGHTNESS=332, DEVICES_SOUND=456, DEVICES_DISPLAY=752 };
static void select_page(struct tool *t, enum settings_page page);
static void request(struct tool *t,const struct desk_preferences *value,unsigned mask);

static const char *const wallpaper_layout_names[DESK_WALLPAPER_LAYOUT_COUNT]={
    [DESK_WALLPAPER_FILL]="Fill",[DESK_WALLPAPER_FIT]="Fit",[DESK_WALLPAPER_STRETCH]="Stretch",
    [DESK_WALLPAPER_CENTER]="Center",[DESK_WALLPAPER_TILE]="Tile"
};
static const char *const wallpaper_mode_names[DESK_WALLPAPER_MODE_COUNT]={"Picture","Slideshow","Daylight"};
static const char *const slideshow_intervals[DESK_WALLPAPER_INTERVAL_COUNT]={
    "1 minute","5 minutes","15 minutes","30 minutes","1 hour","6 hours","24 hours"
};
static const char *const slideshow_intervals_short[DESK_WALLPAPER_INTERVAL_COUNT]={
    "1 min","5 min","15 min","30 min","1 hr","6 hr","24 hr"
};

static unsigned slideshow_interval_index(unsigned minutes) {
    for(unsigned i=0;i<DESK_WALLPAPER_INTERVAL_COUNT;i++) if(desk_wallpaper_intervals[i]==minutes) return i;
    return 3;
}
static void wallpaper_labels(struct tool *t) {
    const struct desk_font *font=t->body_size==20?&desk_font_20:&desk_font_16;
    int compact=t->window.width<455;
    strcpy(t->wallpaper_add_label,t->window.width<400?"Add…":"Add image…");
    snprintf(t->wallpaper_layout_label,sizeof(t->wallpaper_layout_label),compact?"%s…":"Layout: %s",
        wallpaper_layout_names[t->preferences.wallpaper_layout]);
    snprintf(t->wallpaper_mode_label,sizeof(t->wallpaper_mode_label),"Mode: %s",wallpaper_mode_names[t->wallpaper_editor]);
    if(desk_text_width(font,t->wallpaper_mode_label)+8>t->wallpaper_mode_picker.frame.w) strcpy(t->wallpaper_mode_label,"Mode");
    unsigned interval=slideshow_interval_index(t->preferences.slideshow_minutes);
    snprintf(t->slideshow_interval_label,sizeof(t->slideshow_interval_label),"Every %s",slideshow_intervals[interval]);
    if(desk_text_width(font,t->slideshow_interval_label)+8>t->slideshow_interval.frame.w)
        snprintf(t->slideshow_interval_label,sizeof(t->slideshow_interval_label),"Every %s",slideshow_intervals_short[interval]);
    if(desk_text_width(font,t->slideshow_interval_label)+8>t->slideshow_interval.frame.w)
        strcpy(t->slideshow_interval_label,slideshow_intervals_short[interval]);
    int running=t->preferences.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW;
    strcpy(t->slideshow_toggle_label,running?"Stop slideshow":"Start slideshow");
    if(desk_text_width(font,t->slideshow_toggle_label)+8>t->slideshow_toggle.frame.w)
        strcpy(t->slideshow_toggle_label,running?"Stop":"Start");
}

static unsigned gallery_image_id(unsigned card) {
    return desk_wallpaper_image_id(card-DESK_WALLPAPER_COUNT);
}

static int gallery_has(const struct tool *t,unsigned card) {
    return card<SETTINGS_WALLPAPER_BUILTINS || t->wallpaper_images[card].pixels;
}
static int gallery_visible(const struct tool *t,unsigned card) {
    if(t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT)
        return card>=DESK_WALLPAPER_COUNT && card<SETTINGS_WALLPAPER_BUILTINS;
    return gallery_has(t,card);
}

static int wallpaper_busy(const struct tool *t) {
    return t->wallpaper_remove_deadline || t->wallpaper_import_path[0] ||
        (t->wallpaper_job.busy && t->wallpaper_job.request.operation==DESK_IMAGE_IMPORT_WALLPAPER);
}

static void wallpaper_picker_open(struct tool *t,const struct desk_button *picker,const char *const *names,
    unsigned first,unsigned count,unsigned selected) {
    if(!picker->enabled) return;
    struct desk_menu_item items[DESK_WALLPAPER_INTERVAL_COUNT]={0};
    for(unsigned i=0;i<count;i++) {
        items[i].id=first+i;
        items[i].flags=i==selected?DESK_MENU_CHECKED:0;
        strcpy(items[i].label,names[i]);
    }
    struct desk_rect button=picker->frame;
    struct desk_rect bounds={0,0,t->window.width,t->window.height};
    if(!desk_popup_open(&t->context,items,count,button.x,button.y+button.h,
                       bounds,desk_app_theme(&t->window).body,1)) {
        t->context.selected=selected;
        t->window.dirty=1;
    }
}

static void store_thumbnail(struct tool *t,unsigned card,uint32_t *pixels) {
    struct wallpaper_thumbnail *thumb=&t->wallpaper_images[card];
    int added=!gallery_has(t,card);
    desk_image_pixels_release(thumb->pixels,thumb->width,thumb->height);
    const struct desk_image_response *r=&t->wallpaper_job.response;
    *thumb=(struct wallpaper_thumbnail){pixels,r->width,r->height,r->file};
    if(added && t->settings_page==SETTINGS_WALLPAPER) tool_layout(t);
    t->window.dirty=1;
}

void tool_settings_import_wallpaper(struct tool *t,const char *path,int apply,struct desk_file_identity identity) {
    if(path[0]!='/' || strlen(path)>=sizeof(t->wallpaper_import_path)) {
        tool_status(t,"The wallpaper path is too long or unavailable.");
        return;
    }
    if(wallpaper_busy(t)) return;
    t->wallpaper_import_identity=identity;
    t->wallpaper_import_apply=apply;
    strcpy(t->wallpaper_import_path,path);
    select_page(t,SETTINGS_WALLPAPER);
    tool_layout(t);
    tool_status(t,"Importing wallpaper…");
}

static void remove_wallpaper(struct tool *t,unsigned slot) {
    unsigned card=SETTINGS_WALLPAPER_BUILTINS+slot;
    const struct wallpaper_thumbnail *thumb=&t->wallpaper_images[card];
    if(wallpaper_busy(t) || !thumb->pixels || !thumb->file.device || !thumb->file.inode) return;
    struct desk_packet p=desk_packet_new(DESK_WALLPAPER_REMOVE);
    p.window=t->window.window;p.serial=++t->wallpaper_remove_serial;p.value=gallery_image_id(card);
    memcpy(p.text,&thumb->file,sizeof(thumb->file));
    if(desk_send(t->window.server,&p)) { tool_status(t,"The wallpaper could not be removed. Try again.");return; }
    t->wallpaper_remove_deadline=(uint64_t)srv_ticks()+7500;
    tool_status(t,"Removing wallpaper…");
    tool_layout(t);
}

void tool_settings_wallpaper_result(struct tool *t,const struct desk_packet *p) {
    unsigned invalidated=p->width & ((1u<<DESK_WALLPAPER_CUSTOM_COUNT)-1);
    for(unsigned slot=0;slot<DESK_WALLPAPER_CUSTOM_COUNT;slot++) if(invalidated&(1u<<slot)) {
        unsigned card=SETTINGS_WALLPAPER_BUILTINS+slot;
        struct wallpaper_thumbnail *thumb=&t->wallpaper_images[card];
        desk_image_pixels_release(thumb->pixels,thumb->width,thumb->height);
        *thumb=(struct wallpaper_thumbnail){0};
        if(t->wallpaper_job.busy && t->wallpaper_job.request.operation==DESK_IMAGE_THUMBNAIL &&
           t->wallpaper_thumbnail_card==card) desk_image_job_cancel(&t->wallpaper_job);
        if(t->wallpaper_scan>card) t->wallpaper_scan=card;
    }
    int replied=t->wallpaper_remove_deadline && p->serial==t->wallpaper_remove_serial;
    if(replied) {
        t->wallpaper_remove_deadline=0;
        static const char *status[]={"Wallpaper removed.","The desktop is busy. Try removing the wallpaper again.",
            "The gallery changed. Choose a wallpaper to remove again.","The wallpaper selection could not be saved. The image was kept.",
            "The wallpaper could not be removed. Try again."};
        tool_status(t,status[p->value<=DESK_WALLPAPER_REMOVE_FAILED?p->value:DESK_WALLPAPER_REMOVE_FAILED]);
    }
    if((invalidated || replied) && t->settings_page==SETTINGS_WALLPAPER) tool_layout(t);
}

static void wallpaper_tick(struct tool *t,uint64_t now) {
    struct desk_image_job *job=&t->wallpaper_job;
    if(!t->window.server) return;
    if(t->wallpaper_remove_deadline && now>=t->wallpaper_remove_deadline) {
        t->wallpaper_remove_deadline=0;
        tool_status(t,"Wallpaper removal could not be confirmed.");
        tool_layout(t);
    }
    int result=desk_image_job_poll(job,now);
    if(result) {
        uint32_t *pixels=desk_image_job_take(job);
        if(job->request.operation==DESK_IMAGE_IMPORT_WALLPAPER) {
            if(pixels) {
                unsigned id=job->response.wallpaper;
                unsigned card=SETTINGS_WALLPAPER_BUILTINS+id-DESK_WALLPAPER_CUSTOM_FIRST;
                store_thumbnail(t,card,pixels);
                struct desk_preferences value=t->preferences;
                value.image_wallpaper=id;
                if(t->window.focused && t->wallpaper_import_apply) {
                    unsigned mask=DESK_PREF_IMAGE_WALLPAPER;
                    if(value.wallpaper_mode!=DESK_WALLPAPER_PICTURE) mask|=DESK_PREF_WALLPAPER_CYCLE;
                    value.wallpaper_mode=DESK_WALLPAPER_PICTURE;t->wallpaper_editor=DESK_WALLPAPER_PICTURE;
                    request(t,&value,mask);
                } else tool_status(t,"Image added to the gallery.");
                desk_log("desktools: wallpaper imported id=%u\n",id);
            } else if(job->response.status==DESK_IMAGE_GALLERY_FULL) tool_status(t,"The gallery holds up to eight custom images.");
            else if(job->response.status==DESK_IMAGE_FORMAT) tool_status(t,"Choose a valid PNG, JPEG, or BMP image.");
            else if(job->response.status==DESK_IMAGE_LIMIT) tool_status(t,"Image limit: 8 MiB and 4 million pixels.");
            else tool_status(t,"The wallpaper could not be imported.");
            if(!pixels) {
                desk_log("desktools: wallpaper import failed transport=%d status=%u\n",result,job->response.status);
                if(t->settings_page==SETTINGS_WALLPAPER)tool_layout(t);
            }
        } else if(pixels) {
            store_thumbnail(t,t->wallpaper_thumbnail_card,pixels);
        }
    }
    if(job->busy || job->retiring_pid) return;
    if(t->wallpaper_import_path[0]) {
        if(!t->window.focused) return;
        int failed=desk_image_job_start_operation(job,t->wallpaper_import_path,now,DESK_IMAGE_IMPORT_WALLPAPER);
        if(!failed) {
            job->request.file.device=t->wallpaper_import_identity.device;
            job->request.file.inode=t->wallpaper_import_identity.inode;
        }
        t->wallpaper_import_path[0]=0;
        if(failed) {
            desk_log("desktools: wallpaper import worker unavailable\n");
            tool_status(t,"The wallpaper could not be imported.");
            tool_layout(t);
        }
    } else if(t->settings_page==SETTINGS_WALLPAPER && t->wallpaper_scan<SETTINGS_WALLPAPER_COUNT) {
        unsigned card=t->wallpaper_scan++;
        char path[DESK_IMAGE_PATH];
        if(!t->wallpaper_images[card].pixels &&
           !desk_wallpaper_image_path(path,sizeof(path),desk_home(),gallery_image_id(card)) &&
           !desk_image_job_start_operation(job,path,now,DESK_IMAGE_THUMBNAIL)) t->wallpaper_thumbnail_card=card;
    }
}

void tool_settings_close(struct tool *t) {
    desk_image_job_close(&t->wallpaper_job);
    for(unsigned i=DESK_WALLPAPER_COUNT;i<SETTINGS_WALLPAPER_COUNT;i++) {
        struct wallpaper_thumbnail *thumb=&t->wallpaper_images[i];
        desk_image_pixels_release(thumb->pixels,thumb->width,thumb->height);
    }
}
static void cursor_controls_sync(struct tool *t) {
    for(unsigned i=0;i<DESK_CURSOR_ICON_COUNT;i++) t->cursor_icons[i].checked=t->preferences.cursor_icon==i;
    desk_slider_set(&t->cursor_scale,t->preferences.cursor_scale);
}
enum { SETTINGS_STYLE_ROW=SETTINGS_STYLE_AQUA+1,SETTINGS_ACCENT_ROW,SETTINGS_GLASS_ROW };
static const char *const appearance_labels[]={"Style","Accent","Glass"};
static const struct desk_tab appearance_choices[][3]={
    {{SETTINGS_STYLE_SILVER,"Silver",0},{SETTINGS_STYLE_AERO,"Aero",0},{SETTINGS_STYLE_AQUA,"Aqua",0}},
    {{SETTINGS_ACCENT_BLUE,"Blue",0},{SETTINGS_ACCENT_GRAPHITE,"Graphite",0},{SETTINGS_ACCENT_TEAL,"Teal",0}},
    {{SETTINGS_GLASS_SOLID,"Solid",0},{SETTINGS_GLASS_SUBTLE,"Subtle",0},{SETTINGS_GLASS_CLEAR,"Clear",0}}
};
static void appearance_sync(struct tool *t) {
    desk_tabs_select(&t->appearance_tabs[0],SETTINGS_STYLE_SILVER+t->preferences.theme_style);
    desk_tabs_select(&t->appearance_tabs[1],SETTINGS_ACCENT_BLUE+t->preferences.theme_accent);
    desk_tabs_select(&t->appearance_tabs[2],SETTINGS_GLASS_SOLID+t->preferences.glass_level);
}
struct appearance_metrics {
    int stacked,preview,cursor,scale;
};
static struct appearance_metrics appearance_metrics(struct tool *t) {
    struct appearance_metrics m={.stacked=t->window.width<420};
    m.preview=m.stacked?244:190;
    m.cursor=m.preview+110;
    m.scale=m.cursor+76+(m.stacked?72:0);
    return m;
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
static void brightness_request(struct tool *t,unsigned value,unsigned keyboard) {
    struct desk_packet p=desk_packet_new(DESK_BRIGHTNESS);p.value=value;p.serial=++t->brightness_serial;
    /* DESK_BRIGHTNESS.width carries level + 1 so that zero stays a query. */
    p.width=keyboard;t->light_change=keyboard?2:value?1:0;
    t->brightness_pending=!desk_send(t->window.server,&p);t->brightness_at=srv_ticks();
    if(!t->brightness_pending) { t->brightness_percent=-1;t->key_light_state=0;tool_layout(t);tool_status(t,"Brightness request could not be sent."); }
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
        if(t->settings_page==SETTINGS_DEVICES || t->audio_requested!=SRV_AUDIO_QUERY)
            tool_status(t,"Sound controller returned an invalid reply.");
        return;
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
        int height=viewport(t).h;
        select_page(t,SETTINGS_DEVICES);
        int target=(DEVICES_DISPLAY+(t->key_light_state?40:0))+(height<144?144-height:0);
        desk_scrollbar_scroll(&t->settings_scroll,target-t->settings_scroll.offset);
    }
    if(!was_ready || old_phase!=next.phase || geometry_changed || (p->serial && t->display_operation!=DESK_DISPLAY_QUERY)) tool_layout(t);
    else t->window.dirty=1;
}
void tool_settings_tick(struct tool *t) {
    wallpaper_tick(t,srv_ticks());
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
        t->audio_pending=0;t->audio.state=SRV_AUDIO_UNAVAILABLE;tool_layout(t);
        if(t->settings_page==SETTINGS_DEVICES || t->audio_requested!=SRV_AUDIO_QUERY)
            tool_status(t,"Sound controller did not respond.");
    }
    if(t->window.server && (!t->brightness_serial || t->brightness_refresh ||
       (t->key_light_state && t->settings_page==SETTINGS_DEVICES && !t->key_light.dragging &&
        !t->brightness.dragging && (uint64_t)srv_ticks()-t->brightness_at>=50)) && !t->brightness_pending) {
        t->brightness_refresh=0;brightness_request(t,0,0);
    }
    if(t->brightness_pending && (uint64_t)srv_ticks()-t->brightness_at>500) {
        t->brightness_pending=0;t->brightness_percent=-1;t->key_light_state=0;tool_layout(t);
        if(t->settings_page==SETTINGS_DEVICES) tool_status(t,"Brightness controller did not respond.");
    }
}
void tool_settings_brightness(struct tool *t,const struct desk_packet *p) {
    if(!t->brightness_pending || p->serial!=t->brightness_serial) return;
    t->brightness_pending=0;
    int old=t->brightness_percent;t->brightness_percent=p->value<=100?(int)p->value:-1;
    if(t->brightness_percent>=0) desk_slider_set(&t->brightness,t->brightness_percent);
    int previous=t->key_light_state;
    t->key_light_state=p->height<=3 && p->width<=256?(int)p->height:0;
    t->key_light_level=(int)p->width-1;
    if(t->key_light_state && !t->key_light.dragging)
        desk_slider_set(&t->key_light,t->key_light_level<0?0:t->key_light_level);
    if(previous!=t->key_light_state || (old<0)!=(t->brightness_percent<0)) tool_layout(t);
    t->window.dirty=1;
    if(!t->key_light_state || t->brightness_serial==1 || t->light_change) desk_log("desktools: brightness percent=%d\n",t->brightness_percent);
    if(t->settings_page==SETTINGS_DEVICES) {
        if(t->light_change==2) tool_status(t,t->key_light_state==1?"Keyboard brightness requested.":"Keyboard brightness unavailable.");
        else if(t->brightness_percent<0 && !t->key_light_state) tool_status(t,"Brightness is unavailable on this system.");
        else if(t->light_change==1) tool_status(t,"Brightness applied for this session.");
    }
}
static void settings_controls(struct tool *t) {
    desk_ui_add(&t->ui,SETTINGS_TABS,DESK_CONTROL_TABS,&t->settings_tabs,NULL);
    switch(t->settings_page) {
    case SETTINGS_APPEARANCE: {
        static const char *icons[]={"Arrow","Triangle","Crosshair"};
        for(unsigned i=0;i<3;i++)
            desk_ui_add(&t->ui,SETTINGS_STYLE_ROW+i,DESK_CONTROL_TABS,&t->appearance_tabs[i],appearance_labels[i]);
        for(unsigned i=0;i<DESK_CURSOR_ICON_COUNT;i++)
            desk_ui_add(&t->ui,SETTINGS_CURSOR_ICON+i,DESK_CONTROL_CHECK,&t->cursor_icons[i],icons[i]);
        desk_ui_add(&t->ui,SETTINGS_CURSOR_SCALE,DESK_CONTROL_SLIDER,&t->cursor_scale,NULL);
        break;
    }
    case SETTINGS_WALLPAPER:
        desk_ui_add(&t->ui,SETTINGS_WALLPAPER_ADD,DESK_CONTROL_BUTTON,&t->wallpaper_add,t->wallpaper_add_label);
        desk_ui_add(&t->ui,SETTINGS_WALLPAPER_LAYOUT,DESK_CONTROL_BUTTON,&t->wallpaper_layout_picker,t->wallpaper_layout_label);
        desk_ui_add(&t->ui,SETTINGS_WALLPAPER_MODE,DESK_CONTROL_BUTTON,&t->wallpaper_mode_picker,t->wallpaper_mode_label);
        desk_ui_add(&t->ui,SETTINGS_SLIDESHOW_INTERVAL,DESK_CONTROL_BUTTON,&t->slideshow_interval,t->slideshow_interval_label);
        desk_ui_add(&t->ui,SETTINGS_SLIDESHOW_TOGGLE,DESK_CONTROL_BUTTON,&t->slideshow_toggle,t->slideshow_toggle_label);
        for(unsigned i=0;i<SETTINGS_WALLPAPER_COUNT;i++) {
            desk_ui_add(&t->ui,SETTINGS_WALLPAPER_FIRST+i,DESK_CONTROL_BUTTON,&t->wallpapers[i],NULL);
            if(i>=SETTINGS_WALLPAPER_BUILTINS) {
                unsigned slot=i-SETTINGS_WALLPAPER_BUILTINS;
                desk_ui_add(&t->ui,SETTINGS_WALLPAPER_REMOVE_FIRST+slot,DESK_CONTROL_BUTTON,&t->wallpaper_remove[slot],"Remove");
            }
        }
        break;
    case SETTINGS_GENERAL: {
        static const char *labels[]={"Standard","Larger","24-hour clock","Show date"};
        for(unsigned i=0;i<4;i++) desk_ui_add(&t->ui,i+1,DESK_CONTROL_CHECK,&t->checks[i],labels[i]);
        desk_ui_add(&t->ui,TOOL_NAME,DESK_CONTROL_EDIT,&t->name,NULL);
        desk_ui_add(&t->ui,8,DESK_CONTROL_BUTTON,&t->buttons[0],"Apply");
        desk_ui_add(&t->ui,9,DESK_CONTROL_BUTTON,&t->buttons[1],"UTC");
        break;
    }
    case SETTINGS_DEVICES:
        desk_ui_add(&t->ui,SETTINGS_POINTER_SPEED,DESK_CONTROL_SLIDER,&t->pointer_speed,NULL);
        desk_ui_add(&t->ui,SETTINGS_POINTER_ACCELERATION,DESK_CONTROL_CHECK,&t->checks[7],"Accelerate fast swipes");
        desk_ui_add(&t->ui,SETTINGS_DISABLE_WHILE_TYPING,DESK_CONTROL_CHECK,&t->checks[8],"Disable while typing");
        desk_ui_add(&t->ui,SETTINGS_TAP_CLICK,DESK_CONTROL_CHECK,&t->checks[9],"Tap to click");
        desk_ui_add(&t->ui,SETTINGS_TWO_FINGER_TAP,DESK_CONTROL_CHECK,&t->checks[10],"Two-finger tap to right-click");
        desk_ui_add(&t->ui,SETTINGS_WIFI,DESK_CONTROL_BUTTON,&t->buttons[23],"Wi-Fi");
        desk_ui_add(&t->ui,SETTINGS_BRIGHTNESS,DESK_CONTROL_SLIDER,&t->brightness,NULL);
        desk_ui_add(&t->ui,SETTINGS_KEY_LIGHT,DESK_CONTROL_SLIDER,&t->key_light,NULL);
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
        break;
    case SETTINGS_USERS:
        if(t->settings_user[0]) {
            desk_ui_add(&t->ui,SETTINGS_MANAGE_USERS,DESK_CONTROL_BUTTON,&t->manage_users,"Manage Accounts…");
            const struct passwd *account=getpwuid(geteuid());
            unsigned minutes=account?srv_account_lock_minutes(account->pw_dir):5;
            snprintf(t->idle_lock_label,sizeof(t->idle_lock_label),"Lock after %u min",minutes);
            desk_ui_add(&t->ui,SETTINGS_IDLE_LOCK,DESK_CONTROL_BUTTON,&t->idle_lock,t->idle_lock_label);
            desk_ui_add(&t->ui,SETTINGS_CHANGE_PASSWORD,DESK_CONTROL_BUTTON,&t->change_password,"Change Password…");
        }
        break;
    case SETTINGS_PAGE_COUNT:
        break;
    }
}

static void select_page(struct tool *t, enum settings_page page) {
    if(page==t->settings_page) return;
    int active=t->ui.active;
    desk_ui_focus(&t->ui,0);
    tool_settings_pointer(t,(struct desk_widget_event){.type=DESK_WIDGET_CANCEL});
    t->settings_offsets[t->settings_page]=t->settings_scroll.offset;
    t->settings_page=page;
    if(page==SETTINGS_WALLPAPER && !t->wallpaper_job.busy && t->wallpaper_scan==SETTINGS_WALLPAPER_COUNT)
        t->wallpaper_scan=SETTINGS_WALLPAPER_BUILTINS;
    desk_tabs_select(&t->settings_tabs,(unsigned)page+1);
    desk_ui_init(&t->ui);
    desk_ui_window_focus(&t->ui,active);
    t->settings_scroll=(struct desk_scrollbar){.offset=t->settings_offsets[page]};
    settings_controls(t);
    tool_layout(t);
    desk_ui_focus(&t->ui,SETTINGS_TABS);
}

void tool_settings_init(struct tool *t) {
    t->audio_wanted_volume=-1;
    desk_slider_init(&t->audio_volume);desk_slider_range(&t->audio_volume,0,100,1);
    desk_slider_init(&t->key_light);desk_slider_range(&t->key_light,0,255,1);
    t->brightness_percent=-1;desk_slider_init(&t->brightness);desk_slider_range(&t->brightness,5,100,1);
    t->preferences=desk_preferences_default();t->preferences_status=DESK_PREF_LOADING;offset_text(t);
    desk_slider_init(&t->pointer_speed);desk_slider_range(&t->pointer_speed,1,5,1);
    desk_slider_init(&t->cursor_scale);
    desk_slider_range(&t->cursor_scale,DESK_CURSOR_SCALE_MIN,DESK_CURSOR_SCALE_MAX,DESK_CURSOR_SCALE_STEP);
    desk_tabs_init(&t->settings_tabs);
    for(unsigned i=0;i<3;i++) {
        desk_tabs_init(&t->appearance_tabs[i]);
        desk_tabs_items(&t->appearance_tabs[i],appearance_choices[i],3);
    }
    const struct passwd *account=getpwuid(geteuid());
    if(account && account->pw_uid && !strncmp(account->pw_dir,"/fat/home/local-",16))
        snprintf(t->settings_user,sizeof(t->settings_user),"%s",account->pw_name);
    desk_image_job_init(&t->wallpaper_job);
    t->wallpaper_scan=DESK_WALLPAPER_COUNT;
    t->settings_page=SETTINGS_APPEARANCE;
    settings_controls(t);
    desk_log("desktools: settings pages=%u\n",(unsigned)(t->settings_user[0]?SETTINGS_PAGE_COUNT:SETTINGS_USERS));
    tool_status(t,"Loading saved preferences…");
}

static void appearance_layout(struct tool *t,int top,struct appearance_metrics m) {
    int width=t->window.width-64,column=width/3;
    appearance_sync(t);
    for(int i=0;i<3;i++) {
        int y=top+(m.stacked?66+i*66:42+i*48);
        struct desk_rect frame=m.stacked?(struct desk_rect){16,y,width+16,32}:(struct desk_rect){110,y,width-86,36};
        desk_tabs_configure(&t->appearance_tabs[i],frame,visible(t,y,frame.h));
        int x=24+(m.stacked?0:i*column),w=m.stacked?width:column;
        int row=top+m.cursor+36+(m.stacked?i*36:0);
        desk_check_configure(&t->cursor_icons[i],(struct desk_rect){x,row,w,32},
            visible(t,row,32),t->preferences.cursor_icon==(unsigned)i,1);
    }
    int row=top+m.scale+36;
    desk_slider_configure(&t->cursor_scale,(struct desk_rect){24,row,width-8,32},visible(t,row,32));
    desk_slider_set(&t->cursor_scale,t->preferences.cursor_scale);
}

enum { WALLPAPER_GAP=12, WALLPAPER_GRID_TOP=52, WALLPAPER_REMOVE_ROW=28 };
static int wallpaper_columns(int width) { return width<380?2:3; }
static int wallpaper_card_height(struct tool *t) { return viewport(t).h<160?76:104; }
static int wallpaper_toolbar_height(const struct tool *t) { return t->window.width<333?92:WALLPAPER_GRID_TOP; }
static int wallpaper_grid_top(const struct tool *t) {
    int top=wallpaper_toolbar_height(t);
    if(t->wallpaper_editor==DESK_WALLPAPER_SLIDESHOW) return top+64;
    if(t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT) return top+28;
    return top;
}

static void wallpaper_layout(struct tool *t,int top,int columns) {
    int width=(t->window.width-64-(columns-1)*WALLPAPER_GAP)/columns;
    int busy=wallpaper_busy(t);
    int add_width=t->window.width<400?90:140;
    int picker_x=24+add_width+WALLPAPER_GAP,picker_width=t->window.width-24-picker_x;
    int stacked=t->window.width<333;
    if(!stacked) picker_width-=80;
    if(picker_width>168) picker_width=168;
    int toolbar_enabled=visible(t,top+8,32) && !busy;
    int show_daylight=t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT;
    desk_button_configure(&t->wallpaper_add,show_daylight?(struct desk_rect){0}:(struct desk_rect){24,top+8,add_width,32},
        toolbar_enabled && !show_daylight);
    desk_button_configure(&t->wallpaper_layout_picker,(struct desk_rect){show_daylight?24:picker_x,top+8,picker_width,32},toolbar_enabled);
    int mode_x=stacked?24:picker_x+picker_width+WALLPAPER_GAP,mode_y=top+(stacked?48:8);
    desk_button_configure(&t->wallpaper_mode_picker,(struct desk_rect){mode_x,mode_y,t->window.width-24-mode_x,32},
        visible(t,mode_y,32) && !busy);
    int row_y=top+wallpaper_toolbar_height(t),interval_width=t->window.width<320?112:t->window.width<455?148:196;
    int show_slides=t->wallpaper_editor==DESK_WALLPAPER_SLIDESHOW;
    int cycle_ready=show_slides && !busy && visible(t,row_y,32);
    int can_run=desk_wallpaper_slideshow_ready(t->preferences.slideshow_mask);
    desk_button_configure(&t->slideshow_interval,show_slides?(struct desk_rect){24,row_y,interval_width,32}:(struct desk_rect){0},cycle_ready);
    desk_button_configure(&t->slideshow_toggle,show_slides?(struct desk_rect){36+interval_width,row_y,t->window.width-60-interval_width,32}:
        (struct desk_rect){0},cycle_ready && can_run);
    wallpaper_labels(t);
    int slot=0,height=wallpaper_card_height(t);
    for(unsigned i=0;i<SETTINGS_WALLPAPER_COUNT;i++) {
        struct desk_button *remove=i>=SETTINGS_WALLPAPER_BUILTINS? &t->wallpaper_remove[i-SETTINGS_WALLPAPER_BUILTINS]:NULL;
        if(!gallery_visible(t,i)) {
            desk_button_configure(&t->wallpapers[i],(struct desk_rect){0},0);
            if(remove) desk_button_configure(remove,(struct desk_rect){0},0);
            continue;
        }
        int row=slot/columns,custom_rows=row-SETTINGS_WALLPAPER_BUILTINS/columns;
        struct desk_rect card={24+(slot%columns)*(width+WALLPAPER_GAP),
            top+wallpaper_grid_top(t)+row*(height+WALLPAPER_GAP),width,height};
        if(custom_rows>0) card.y+=custom_rows*WALLPAPER_REMOVE_ROW;
        slot++;
        desk_button_configure(&t->wallpapers[i],card,visible(t,card.y,card.h) && !busy &&
            (!show_slides || i>=DESK_WALLPAPER_COUNT));
        if(remove) {
            struct desk_rect button={card.x,card.y+height+4,width,WALLPAPER_REMOVE_ROW-4};
            desk_button_configure(remove,button,!busy && visible(t,button.y,button.h) && t->wallpaper_images[i].file.device && t->wallpaper_images[i].file.inode);
        }
    }
}

static void general_layout(struct tool *t,int top) {
    int w=t->window.width;
    desk_check_configure(&t->checks[0],(struct desk_rect){24,top+52,112,32},visible(t,top+52,32),t->preferences.text_size==16,1);
    desk_check_configure(&t->checks[1],(struct desk_rect){148,top+52,96,32},visible(t,top+52,32),t->preferences.text_size==20,1);
    desk_check_configure(&t->checks[2],(struct desk_rect){24,top+172,w-64,30},visible(t,top+172,30),(t->preferences.clock_flags&DESK_CLOCK_24H)!=0,0);
    desk_check_configure(&t->checks[3],(struct desk_rect){24,top+208,w-64,30},visible(t,top+208,30),(t->preferences.clock_flags&DESK_CLOCK_DATE)!=0,0);
    desk_edit_configure(&t->name,(struct desk_rect){24,top+284,112,34},&desk_font_16,visible(t,top+284,34));
    desk_button_configure(&t->buttons[0],(struct desk_rect){148,top+285,w>=372?112:w-184,32},visible(t,top+285,32));
    desk_button_configure(&t->buttons[1],w>=372?(struct desk_rect){272,top+285,64,32}:(struct desk_rect){0},visible(t,top+285,32) && w>=372);
}

static void devices_layout(struct tool *t,int top) {
    int w=t->window.width,display=top+(DEVICES_DISPLAY+(t->key_light_state?40:0)),sound=top+(DEVICES_SOUND+(t->key_light_state?40:0)),brightness=top+DEVICES_BRIGHTNESS;
    int ready=t->display_ready && (!t->display_pending || t->display_operation==DESK_DISPLAY_QUERY);
    int trial=t->display.phase==DESK_DISPLAY_TRIAL;
    desk_button_configure(&t->buttons[18],(struct desk_rect){24,display+72,140,32},ready && !trial && (t->display.capabilities&DESK_DISPLAY_CAP_MODE_SET) && t->display.mode_count>1 && visible(t,display+72,32));
    desk_button_configure(&t->buttons[19],(struct desk_rect){172,display+72,w-208<140?w-208:140,32},ready && !trial && (t->display.capabilities&DESK_DISPLAY_CAP_SCALE) && visible(t,display+72,32));
    desk_button_configure(&t->buttons[20],trial?(struct desk_rect){0}:(struct desk_rect){24,display+112,88,32},ready && !trial && t->display_selection_dirty && display_selection_fits(t) && visible(t,display+112,32));
    desk_button_configure(&t->buttons[21],!trial?(struct desk_rect){0}:(struct desk_rect){24,display+112,88,32},ready && trial && visible(t,display+112,32));
    desk_button_configure(&t->buttons[22],!trial?(struct desk_rect){0}:(struct desk_rect){120,display+112,88,32},ready && trial && visible(t,display+112,32));
    int available=audio_available(t),controls=available && !(t->audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY);
    desk_slider_configure(&t->audio_volume,(struct desk_rect){24,sound+76,w-72,32},controls && visible(t,sound+76,32));
    desk_check_configure(&t->checks[11],(struct desk_rect){24,sound+120,120,32},controls && visible(t,sound+120,32),t->audio.output==0,1);
    desk_check_configure(&t->checks[12],(struct desk_rect){156,sound+120,w-200,32},controls && (t->audio.capabilities&SRV_AUDIO_CAP_HEADPHONES) && visible(t,sound+120,32),t->audio.output==1,1);
    desk_button_configure(&t->buttons[16],(struct desk_rect){24,sound+164,128,32},controls && visible(t,sound+164,32));
    desk_button_configure(&t->buttons[17],(struct desk_rect){164,sound+164,80,32},available && visible(t,sound+164,32));
    desk_slider_configure(&t->pointer_speed,(struct desk_rect){24,top+40,w-72,32},visible(t,top+40,32));
    desk_slider_set(&t->pointer_speed,t->preferences.pointer_speed);
    desk_slider_configure(&t->key_light,t->key_light_state?(struct desk_rect){24,brightness+108,w-72,32}:(struct desk_rect){0},
        t->key_light_state==1 && visible(t,brightness+108,32));
    desk_slider_configure(&t->brightness,(struct desk_rect){24,brightness+36,w-72,32},t->brightness_percent>=0 && visible(t,brightness+36,32));
    desk_check_configure(&t->checks[7],(struct desk_rect){24,top+88,w-64,32},visible(t,top+88,32),t->preferences.pointer_acceleration,0);
    desk_check_configure(&t->checks[8],(struct desk_rect){24,top+128,w-64,32},visible(t,top+128,32),t->preferences.disable_while_typing,0);
    desk_check_configure(&t->checks[9],(struct desk_rect){24,top+208,w-64,32},visible(t,top+208,32),t->preferences.tap_to_click,0);
    desk_check_configure(&t->checks[10],(struct desk_rect){24,top+248,w-64,32},visible(t,top+248,32),t->preferences.two_finger_tap,0);
    desk_button_configure(&t->buttons[23],(struct desk_rect){24,top+288,88,32},visible(t,top+288,32));
}

void tool_settings_layout(struct tool *t) {
    static const struct desk_tab tabs[]={
        {SETTINGS_APPEARANCE+1,"Appearance",0},{SETTINGS_WALLPAPER+1,"Wallpaper",0},
        {SETTINGS_GENERAL+1,"General",0},{SETTINGS_DEVICES+1,"Devices",0},{SETTINGS_USERS+1,"Users",0}
    };
    static const struct desk_tab compact[]={
        {SETTINGS_APPEARANCE+1,"Look",0},{SETTINGS_WALLPAPER+1,"Walls",0},
        {SETTINGS_GENERAL+1,"Prefs",0},{SETTINGS_DEVICES+1,"Gear",0},{SETTINGS_USERS+1,"Users",0}
    };
    static const struct desk_tab narrow[]={
        {SETTINGS_APPEARANCE+1,"Look",0},{SETTINGS_WALLPAPER+1,"Wall",0},
        {SETTINGS_GENERAL+1,"Gen",0},{SETTINGS_DEVICES+1,"Gear",0},{SETTINGS_USERS+1,"User",0}
    };
    struct desk_rect view=viewport(t);
    int w=t->window.width,columns=wallpaper_columns(w);
    unsigned tab_count=t->settings_user[0]?SETTINGS_PAGE_COUNT:SETTINGS_USERS;
    int narrow_window=tab_count==SETTINGS_PAGE_COUNT && w<335;
    int inset=narrow_window?2:16;
    int tab_space=(w-2*inset)/(int)tab_count-16;
    const struct desk_tab *items=narrow_window?narrow:
        tab_space<desk_text_width(&desk_font_16,tabs[0].label)?compact:tabs;
    if(t->settings_tabs.count!=tab_count || strcmp(t->settings_tabs.items[1].label,items[1].label)) {
        desk_tabs_items(&t->settings_tabs,items,tab_count);
        /* Opening an image from Files can select Wallpaper before the first layout. */
        desk_tabs_select(&t->settings_tabs,(unsigned)t->settings_page+1);
    }
    desk_tabs_configure(&t->settings_tabs,(struct desk_rect){inset,16,w-2*inset,32},1);
    struct appearance_metrics appearance=appearance_metrics(t);
    int wallpapers=0,custom=0;
    for(unsigned i=0;i<SETTINGS_WALLPAPER_COUNT;i++) if(gallery_visible(t,i)) {
        wallpapers++;custom+=i>=SETTINGS_WALLPAPER_BUILTINS;
    }
    int custom_rows=(custom+columns-1)/columns;
    const int heights[]={
        [SETTINGS_APPEARANCE]=appearance.scale+76,
        [SETTINGS_WALLPAPER]=wallpaper_grid_top(t)+((wallpapers+columns-1)/columns)*(wallpaper_card_height(t)+WALLPAPER_GAP)+custom_rows*WALLPAPER_REMOVE_ROW,
        [SETTINGS_GENERAL]=366,
        [SETTINGS_DEVICES]=(DEVICES_DISPLAY+(t->key_light_state?40:0))+218+(t->device_sensors?176:0),
        [SETTINGS_USERS]=214
    };
    int old_limit=desk_scrollbar_limit(&t->settings_scroll);
    int at_bottom=old_limit>0 && t->settings_scroll.offset==old_limit;
    desk_scrollbar_configure(&t->settings_scroll,(struct desk_rect){w-28,view.y,12,view.h},heights[t->settings_page],view.h);
    if(at_bottom) desk_scrollbar_scroll(&t->settings_scroll,desk_scrollbar_limit(&t->settings_scroll));
    int top=view.y-t->settings_scroll.offset;
    switch(t->settings_page) {
    case SETTINGS_APPEARANCE: appearance_layout(t,top,appearance); break;
    case SETTINGS_WALLPAPER: wallpaper_layout(t,top,columns); break;
    case SETTINGS_GENERAL: general_layout(t,top); break;
    case SETTINGS_DEVICES: devices_layout(t,top); break;
    case SETTINGS_USERS:
        desk_button_configure(&t->manage_users,(struct desk_rect){24,top+80,192,32},
            t->settings_user[0] && visible(t,top+80,32));
        desk_button_configure(&t->change_password,(struct desk_rect){24,top+122,192,32},
            t->settings_user[0] && visible(t,top+122,32));
        desk_button_configure(&t->idle_lock,(struct desk_rect){24,top+164,192,32},
            t->settings_user[0] && visible(t,top+164,32));
        break;
    case SETTINGS_PAGE_COUNT: break;
    }
}
static void appearance_draw(struct tool *t,struct desk_canvas *c,const struct desk_theme *theme,int top) {
    struct appearance_metrics m=appearance_metrics(t);
    desk_label_draw(c,(struct desk_rect){24,top,c->width-64,32},theme->heading,"Appearance",theme->text);
    for(unsigned i=0;i<3;i++) {
        struct desk_rect tab=t->appearance_tabs[i].frame;
        struct desk_rect row=m.stacked?(struct desk_rect){24,tab.y-26,c->width-64,24}:
            (struct desk_rect){24,tab.y,82,tab.h};
        row.y+=(row.h-theme->body->line_height)/2;
        desk_label_draw(c,row,theme->body,appearance_labels[i],theme->text);
    }
    struct desk_theme preview;
    if(!desk_theme_configure_style(&preview,t->preferences.theme_style,t->preferences.theme_accent,t->preferences.glass_level,16)) {
        struct desk_rect panel={24,top+m.preview,c->width-64,96};
        desk_theme_field_draw(c,panel,&preview,0);
        struct desk_rect bar={panel.x+1,panel.y+1,panel.w-2,36};
        desk_theme_glass(c,bar,preview.chrome_top,preview.chrome_bottom,preview.glass_alpha,preview.corner_radius);
        desk_label_draw(c,(struct desk_rect){bar.x+12,bar.y+8,bar.w-24,bar.h-8},preview.body,"Window preview",preview.text);
        struct desk_rect selection={panel.x+10,panel.y+49,panel.w-20,34};
        desk_theme_selection(c,selection,&preview);
        desk_fill(c,(struct desk_rect){selection.x+9,selection.y+9,16,16},preview.accent);
        char caption[3*DESK_TAB_LABEL+8];
        snprintf(caption,sizeof(caption),c->width<340?"%s/%s/%s":"%s / %s / %s",appearance_choices[0][t->preferences.theme_style].label,
            appearance_choices[1][t->preferences.theme_accent].label,appearance_choices[2][t->preferences.glass_level].label);
        desk_label_ellipsis(c,(struct desk_rect){selection.x+34,selection.y+7,selection.w-40,selection.h-7},preview.body,caption,preview.text);
    }
    desk_label_draw(c,(struct desk_rect){24,top+m.cursor,c->width-64,28},theme->body,"Cursor shape",theme->text);
    char label[32];
    snprintf(label,sizeof(label),"Cursor scale: %u%%",t->preferences.cursor_scale);
    desk_label_draw(c,(struct desk_rect){24,top+m.scale,c->width-64,28},theme->body,label,theme->text);
}

static void wallpaper_draw(struct tool *t,struct desk_canvas *c,const struct desk_theme *theme) {
    int slides=t->wallpaper_editor==DESK_WALLPAPER_SLIDESHOW,daylight=t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT;
    int y=viewport(t).y-t->settings_scroll.offset+wallpaper_toolbar_height(t);
    if(slides || daylight) desk_label_ellipsis(c,(struct desk_rect){24,y+(slides?32:0),c->width-64,28},theme->body,
        slides?"Pick 2+ images":"Follows local time",theme->muted);
    for(unsigned i=0;i<SETTINGS_WALLPAPER_COUNT;i++) {
        if(!gallery_visible(t,i)) continue;
        struct desk_rect card=t->wallpapers[i].frame;
        struct desk_rect preview={card.x+6,card.y+6,card.w-12,card.h-36};
        int selected;
        const char *label;
        char custom[24];
        if(i<DESK_WALLPAPER_COUNT) {
            const struct desk_wallpaper *wallpaper=desk_wallpaper_preset(i);
            desk_theme_gradient(c,preview,wallpaper->top,wallpaper->bottom);
            label=wallpaper->name;
            selected=!slides && !t->preferences.image_wallpaper && t->preferences.wallpaper==i;
        } else {
            unsigned id=gallery_image_id(i);
            const struct desk_wallpaper_image *generated=desk_wallpaper_generated(id);
            struct wallpaper_thumbnail *thumb=&t->wallpaper_images[i];
            if(thumb->pixels) desk_wallpaper_draw(c,preview,thumb->pixels,thumb->width,thumb->height);
            else desk_fill(c,preview,theme->track);
            if(generated) label=generated->name;
            else {
                snprintf(custom,sizeof(custom),"Custom %u",id-DESK_WALLPAPER_CUSTOM_FIRST+1);
                label=custom;
            }
            if(slides) selected=(t->preferences.slideshow_mask & desk_wallpaper_image_bit(id))!=0;
            else selected=(daylight?t->preferences.daylight_wallpaper:t->preferences.image_wallpaper)==id;
        }
        int label_y=card.y+card.h-25;
        if(slides && i>=DESK_WALLPAPER_COUNT) {
            struct desk_check check={0};
            desk_check_configure(&check,(struct desk_rect){card.x+3,label_y-5,30,30},1,selected,0);
            desk_check_draw(c,&check,"",theme);
        } else if(selected) {
            desk_fill(c,(struct desk_rect){preview.x,preview.y+preview.h,preview.w,2},theme->accent);
            desk_checkmark_draw(c,card.x+9,label_y+8,theme->accent);
        }
        desk_label_ellipsis(c,(struct desk_rect){card.x+28,label_y,card.w-34,22},theme->body,label,theme->text);
    }
}

static void general_draw(struct tool *t,struct desk_canvas *c,const struct desk_theme *theme,int top) {
    desk_label_draw(c,(struct desk_rect){24,top+4,c->width-64,28},theme->body,"Document text size",theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+98,c->width-64,32},t->body_size==20?theme->heading:theme->body,
        "The quick brown fox jumps over the lazy dog.",theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+140,c->width-64,28},theme->body,"Menu-bar clock",theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+250,c->width-64,28},theme->body,"Fixed UTC offset (±HH:MM)",theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+326,c->width-64,28},theme->body,"Daylight-saving changes are manual.",theme->muted);
}

static void devices_draw(struct tool *t,struct desk_canvas *c,const struct desk_theme *theme,int top) {
    char label[64];
    snprintf(label,sizeof(label),"Trackpad speed: %u of 5",t->preferences.pointer_speed);
    desk_label_draw(c,(struct desk_rect){24,top,c->width-64,28},theme->body,label,theme->text);
    desk_label_draw(c,(struct desk_rect){24,top+168,c->width-64,28},theme->body,"Off: type and move together.",theme->muted);
    int brightness=top+DEVICES_BRIGHTNESS;
    if(t->brightness_percent>=0) snprintf(label,sizeof(label),"Display brightness: %d%%",t->brightness_percent);
    else snprintf(label,sizeof(label),"Display brightness: unavailable");
    desk_label_draw(c,(struct desk_rect){24,brightness,c->width-64,28},theme->body,label,theme->text);
    if(t->key_light_state) {
        if(t->key_light_state==3) snprintf(label,sizeof(label),"Keyboard light unavailable");
        else if(t->key_light_state==2) snprintf(label,sizeof(label),"Keyboard light · press F5");
        else if(t->key_light_level<0) snprintf(label,sizeof(label),"Keyboard brightness");
        else snprintf(label,sizeof(label),"Keyboard brightness %d%%",(t->key_light_level*100+127)/255);
        desk_label_draw(c,(struct desk_rect){24,brightness+76,c->width-64,28},theme->body,label,theme->text);
    } else desk_label_draw(c,(struct desk_rect){24,brightness+76,c->width-64,28},theme->body,"5–100% · applies to this session",theme->muted);
    int sound=top+(DEVICES_SOUND+(t->key_light_state?40:0));
    static const char *states[]={"Sound · not enabled","Sound · unavailable","Sound · ready","Sound · playing","Sound · device error"};
    desk_label_draw(c,(struct desk_rect){24,sound,c->width-64,28},theme->body,states[t->audio.state<=SRV_AUDIO_FAULT?t->audio.state:SRV_AUDIO_FAULT],theme->text);
    snprintf(label,sizeof(label),"Output volume: %d%%",t->audio_volume.value);
    desk_label_draw(c,(struct desk_rect){24,sound+40,c->width-64,28},theme->body,label,theme->text);
    desk_label_draw(c,(struct desk_rect){24,sound+212,c->width-64,28},theme->body,(t->audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY)?"Stop playback to change sound settings.":"A short, quiet test tone",theme->muted);
    desk_label_draw(c,(struct desk_rect){24,sound+248,c->width-64,28},theme->body,(t->audio.capabilities&SRV_AUDIO_CAP_JACK_SENSE)?(t->audio.headphone_present?"Headphones connected.":"No headphones detected."):(t->audio.capabilities&SRV_AUDIO_CAP_HEADPHONES)?"Choose headphones after plugging them in.":audio_available(t)?"Speaker output only.":"Sound output is unavailable in this session.",theme->muted);
    int display=top+(DEVICES_DISPLAY+(t->key_light_state?40:0));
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
    if(t->device_sensors) {
        static const char *labels[]={"CPU core","Package","Fan","Battery"};
        static const unsigned rows[]={0,1,7,6};
        int y=display+218,width=c->width-64,col=width*2/5;
        desk_label_draw(c,(struct desk_rect){24,y,width,28},theme->body,"Power and sensors",theme->text);
        for(int i=0;i<4;i++) {
            y+=32;
            desk_label_ellipsis(c,(struct desk_rect){24,y,col-4,28},theme->body,labels[i],theme->muted);
            desk_label_ellipsis(c,(struct desk_rect){24+col,y,width-col,28},theme->body,t->sensor_values[rows[i]],theme->text);
        }
    }
}

static void users_draw(const struct tool *t,struct desk_canvas *c,const struct desk_theme *theme,int top) {
    const int width=c->width-64;
    char label[60];
    snprintf(label,sizeof(label),"Signed in as %s",t->settings_user);
    desk_label_ellipsis(c,(struct desk_rect){24,top+4,width,24},theme->body,label,theme->text);
    snprintf(label,sizeof(label),"UID %u · GID %u",(unsigned)geteuid(),(unsigned)getegid());
    desk_label_ellipsis(c,(struct desk_rect){24,top+30,width,24},theme->body,label,theme->muted);
}

void tool_settings_draw(struct tool *t,struct desk_canvas *c) {
    struct desk_theme theme=desk_app_theme(&t->window);
    struct desk_rect old=c->clip,view=viewport(t);
    desk_clip(c,desk_intersect(old,(struct desk_rect){view.x,view.y,view.w-16,view.h}));
    int top=view.y-t->settings_scroll.offset;
    switch(t->settings_page) {
    case SETTINGS_APPEARANCE: appearance_draw(t,c,&theme,top); break;
    case SETTINGS_GENERAL: general_draw(t,c,&theme,top); break;
    case SETTINGS_DEVICES: devices_draw(t,c,&theme,top); break;
    case SETTINGS_USERS: users_draw(t,c,&theme,top); break;
    case SETTINGS_WALLPAPER: case SETTINGS_PAGE_COUNT: break;
    }
    desk_ui_draw(c,&t->ui,&theme);
    if(t->settings_page==SETTINGS_WALLPAPER) wallpaper_draw(t,c,&theme);
    c->clip=old;
    desk_tabs_draw(c,&t->settings_tabs,&theme);
    if(desk_scrollbar_limit(&t->settings_scroll)>0) desk_scrollbar_draw(c,&t->settings_scroll,&theme);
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
    if(a.id==SETTINGS_TABS) {
        unsigned selected=desk_tabs_selected(&t->settings_tabs);
        if((a.flags&DESK_WIDGET_CHANGED) && selected) select_page(t,selected-1);
        return;
    }
    if(a.id>=SETTINGS_STYLE_ROW && a.id<=SETTINGS_GLASS_ROW) {
        if(!(a.flags&DESK_WIDGET_CHANGED)) return;
        a.id=(unsigned)desk_tabs_selected(&t->appearance_tabs[a.id-SETTINGS_STYLE_ROW]);
    }
    int activated=(a.flags&DESK_WIDGET_ACTIVATED)!=0;
    struct desk_preferences value=t->preferences;
    if(activated && a.id==SETTINGS_MANAGE_USERS && t->manage_users.enabled)
        tool_launch(t,DESK_APP_SETTINGS,"--manage-users");
    else if(activated && a.id==SETTINGS_IDLE_LOCK && t->idle_lock.enabled) {
        const struct passwd *account=getpwuid(geteuid());
        if(!account)return;
        unsigned current=srv_account_lock_minutes(account->pw_dir);
        unsigned next=current==1?5:current==5?15:current==15?30:1;
        if(srv_account_save_lock(account->pw_dir,next)) {
            snprintf(t->idle_lock_label,sizeof(t->idle_lock_label),"Lock after %u min",next);
            tool_launch(t,DESK_APP_SETTINGS,"--reload-idle-lock");
        } else tool_status(t,"Could not save the idle lock time.");
    }
    else if(activated && a.id==SETTINGS_CHANGE_PASSWORD && t->change_password.enabled)
        tool_launch(t,DESK_APP_SETTINGS,"--change-password");
    else if(activated && a.id==SETTINGS_WIFI) tool_launch(t,DESK_APP_SETTINGS,"--wifi");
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
        appearance_sync(t);
        t->window.dirty=1;
    } else if(a.id==SETTINGS_AUDIO_VOLUME && (a.flags&DESK_WIDGET_CHANGED) && audio_available(t)) {
        t->audio_wanted_volume=t->audio_volume.value;
    } else if(activated && (a.id==SETTINGS_AUDIO_TEST || a.id==SETTINGS_AUDIO_STOP)) {
        audio_request(t,a.id==SETTINGS_AUDIO_TEST?SRV_AUDIO_TEST:SRV_AUDIO_STOP,0);
    } else if(activated && (a.id==SETTINGS_AUDIO_SPEAKERS || a.id==SETTINGS_AUDIO_HEADPHONES)) {
        audio_request(t,SRV_AUDIO_OUTPUT,a.id==SETTINGS_AUDIO_HEADPHONES);
    } else if(a.id==SETTINGS_BRIGHTNESS && (a.flags&DESK_WIDGET_CHANGED) && t->brightness_percent>=0) {
        brightness_request(t,t->brightness.value,0);
    } else if(a.id==SETTINGS_KEY_LIGHT && (a.flags&DESK_WIDGET_CHANGED) && t->key_light_state==1) {
        t->key_light_level=t->key_light.value;
        brightness_request(t,0,(unsigned)t->key_light.value+1);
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
    } else if(activated && a.id==SETTINGS_WALLPAPER_LAYOUT) {
        wallpaper_picker_open(t,&t->wallpaper_layout_picker,wallpaper_layout_names,SETTINGS_WALLPAPER_LAYOUT_FIRST,
            DESK_WALLPAPER_LAYOUT_COUNT,t->preferences.wallpaper_layout);
    } else if(activated && a.id>=SETTINGS_WALLPAPER_LAYOUT_FIRST && a.id<SETTINGS_WALLPAPER_LAYOUT_FIRST+DESK_WALLPAPER_LAYOUT_COUNT) {
        value.wallpaper_layout=a.id-SETTINGS_WALLPAPER_LAYOUT_FIRST;
        if(t->settings_page==SETTINGS_WALLPAPER && !wallpaper_busy(t) && value.wallpaper_layout!=t->preferences.wallpaper_layout)
            request(t,&value,DESK_PREF_WALLPAPER_LAYOUT);
    } else if(activated && a.id==SETTINGS_WALLPAPER_MODE) {
        wallpaper_picker_open(t,&t->wallpaper_mode_picker,wallpaper_mode_names,SETTINGS_WALLPAPER_MODE_FIRST,
            DESK_WALLPAPER_MODE_COUNT,t->wallpaper_editor);
    } else if(activated && a.id>=SETTINGS_WALLPAPER_MODE_FIRST && a.id<SETTINGS_WALLPAPER_MODE_FIRST+DESK_WALLPAPER_MODE_COUNT) {
        unsigned mode=a.id-SETTINGS_WALLPAPER_MODE_FIRST;
        t->wallpaper_editor=mode;
        if(mode==DESK_WALLPAPER_DAYLIGHT && !value.daylight_wallpaper) value.daylight_wallpaper=1;
        if(mode!=DESK_WALLPAPER_SLIDESHOW && value.wallpaper_mode!=mode) {
            value.wallpaper_mode=mode;request(t,&value,DESK_PREF_WALLPAPER_CYCLE);
        } else tool_layout(t);
    } else if(activated && a.id==SETTINGS_SLIDESHOW_INTERVAL) {
        wallpaper_picker_open(t,&t->slideshow_interval,slideshow_intervals,SETTINGS_SLIDESHOW_INTERVAL_FIRST,
            DESK_WALLPAPER_INTERVAL_COUNT,slideshow_interval_index(value.slideshow_minutes));
    } else if(activated && a.id>=SETTINGS_SLIDESHOW_INTERVAL_FIRST && a.id<SETTINGS_SLIDESHOW_INTERVAL_FIRST+DESK_WALLPAPER_INTERVAL_COUNT) {
        unsigned minutes=desk_wallpaper_intervals[a.id-SETTINGS_SLIDESHOW_INTERVAL_FIRST];
        if(t->wallpaper_editor==DESK_WALLPAPER_SLIDESHOW && minutes!=value.slideshow_minutes) {
            value.slideshow_minutes=minutes;request(t,&value,DESK_PREF_WALLPAPER_CYCLE);
        }
    } else if(activated && a.id==SETTINGS_SLIDESHOW_TOGGLE && t->slideshow_toggle.enabled) {
        value.wallpaper_mode=value.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW?DESK_WALLPAPER_PICTURE:DESK_WALLPAPER_SLIDESHOW;
        request(t,&value,DESK_PREF_WALLPAPER_CYCLE);
    } else if(activated && a.id>=SETTINGS_WALLPAPER_REMOVE_FIRST && a.id<SETTINGS_WALLPAPER_REMOVE_FIRST+DESK_WALLPAPER_CUSTOM_COUNT) {
        remove_wallpaper(t,a.id-SETTINGS_WALLPAPER_REMOVE_FIRST);
    } else if(activated && a.id==SETTINGS_WALLPAPER_ADD) {
        tool_picker_open(t,DESK_PICKER_OPEN);
    } else if(activated && a.id>=SETTINGS_WALLPAPER_FIRST && a.id<SETTINGS_WALLPAPER_ADD) {
        unsigned card=a.id-SETTINGS_WALLPAPER_FIRST;
        if(t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT) {
            if(!gallery_visible(t,card)) return;
            value.wallpaper_mode=DESK_WALLPAPER_DAYLIGHT;value.daylight_wallpaper=gallery_image_id(card);
            request(t,&value,DESK_PREF_WALLPAPER_CYCLE);
        } else if(t->wallpaper_editor==DESK_WALLPAPER_SLIDESHOW) {
            if(card<DESK_WALLPAPER_COUNT || !gallery_has(t,card)) return;
            value.slideshow_mask^=desk_wallpaper_image_bit(gallery_image_id(card));
            unsigned mask=DESK_PREF_WALLPAPER_CYCLE;
            if(value.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW && !desk_wallpaper_slideshow_ready(value.slideshow_mask)) {
                value.wallpaper_mode=DESK_WALLPAPER_PICTURE;
                value.image_wallpaper=desk_wallpaper_slideshow_next(value.slideshow_mask,0);
                mask|=DESK_PREF_IMAGE_WALLPAPER;
            }
            request(t,&value,mask);
        } else if(card<DESK_WALLPAPER_COUNT) {
            value.wallpaper=card;value.image_wallpaper=0;
            if(card!=t->preferences.wallpaper || t->preferences.image_wallpaper)
                request(t,&value,DESK_PREF_WALLPAPER|DESK_PREF_IMAGE_WALLPAPER);
        } else if(gallery_has(t,card)) {
            value.image_wallpaper=gallery_image_id(card);
            if(value.image_wallpaper!=t->preferences.image_wallpaper)
                request(t,&value,DESK_PREF_IMAGE_WALLPAPER);
        }
    }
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
    int editor_changed=value.wallpaper_mode!=t->preferences.wallpaper_mode && value.wallpaper_mode!=t->wallpaper_editor &&
        (value.wallpaper_mode!=DESK_WALLPAPER_PICTURE || t->wallpaper_editor==DESK_WALLPAPER_DAYLIGHT);
    if(editor_changed) t->wallpaper_editor=value.wallpaper_mode;
    int slideshow_changed=value.slideshow_mask!=t->preferences.slideshow_mask;
    t->preferences=value;t->body_size=value.text_size;t->preferences_status=packet->value;
    wallpaper_labels(t);
    if(offset_changed) offset_text(t);
    static const char *status[]={"Loading saved preferences…","Changes save automatically.",
        "Applied · saving preferences…","Applied for this session · preferences could not be saved.",
        "Applied for this session · the settings file changed elsewhere."};
    if(!t->settings_wifi && !t->wallpaper_remove_deadline) tool_status(t,status[packet->value]);
    /* A save acknowledgement changes status, not geometry or interaction.
     * Relayout here would disarm a click held while the worker finishes. */
    if(size_changed || ((editor_changed || slideshow_changed) && t->settings_page==SETTINGS_WALLPAPER)) tool_layout(t);
    else {
        t->checks[0].checked=value.text_size==16;t->checks[1].checked=value.text_size==20;
        t->checks[2].checked=(value.clock_flags&DESK_CLOCK_24H)!=0;t->checks[3].checked=(value.clock_flags&DESK_CLOCK_DATE)!=0;
        t->checks[7].checked=value.pointer_acceleration;t->checks[8].checked=value.disable_while_typing;
        t->checks[9].checked=value.tap_to_click;t->checks[10].checked=value.two_finger_tap;
        desk_slider_set(&t->pointer_speed,value.pointer_speed);
        cursor_controls_sync(t);
        appearance_sync(t);
        t->window.dirty=1;
    }
    if(t->appearance_pending) tool_status(t,"Applying appearance…");
}
int tool_settings_pointer(struct tool *t,struct desk_widget_event e) {
    if(e.type==DESK_WIDGET_CANCEL) {
        t->settings_capture=0;desk_scrollbar_event(&t->settings_scroll,e);return 0;
    }
    if(e.pressed && e.down && desk_scrollbar_limit(&t->settings_scroll)>0 &&
       desk_widget_contains(t->settings_scroll.track,e.x,e.y)) {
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
