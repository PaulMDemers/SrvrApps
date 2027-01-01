#define _POSIX_C_SOURCE 200809L
#include <srvros/account_store_session.h>
#include <srvros/desk_paths.h>
#include "app.h"
#include <srvros/desktop_apps.h>
#include <srvros/desk_listing.h>
#include <srvros/sys.h>
#include <srvros/desk_path.h>
#include <srvros/sdxc.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <srvros/desk_log.h>
#include <srvros/profile_session.h>
#include <srvros/desktop_drop.h>
#include "files_grid.h"

static const struct desk_table_column file_columns[]={
    {"Name",0,0,1},{"Kind",80,0,1},{"Size",108,1,1},{"Modified UTC",176,0,1}
};
static int file_compare(const struct desk_file_entry *a,const struct desk_file_entry *b,int col,int descending) {
    if(a->directory!=b->directory) return a->directory?-1:1;
    int order=0;
    if(col==2) order=a->size>b->size?1:a->size<b->size?-1:0;
    else if(col==3) order=a->modified>b->modified?1:a->modified<b->modified?-1:0;
    if(!order) order=strcasecmp(a->name,b->name);
    if(!order) order=strcmp(a->name,b->name);
    return descending?-order:order;
}
static void file_rows(struct tool *t) {
    /* Marks belong to this exact directory page and row order. */
    memset(t->marked,0,sizeof(t->marked));t->mark_count=0;
    for(int i=1;i<t->file_count;i++) {
        struct desk_file_entry value=t->entries[i];int j=i;
        while(j>0 && file_compare(&t->entries[j-1],&value,t->table.sort_column,t->table.descending)>0) { t->entries[j]=t->entries[j-1];j--; }
        t->entries[j]=value;
    }
    uint64_t ids[DESK_FILE_ENTRIES];
    if(desk_listing_row_ids(t->entries,t->file_count,ids)) return;
    for(int i=0;i<t->file_count;i++) {
        struct desk_file_entry *e=&t->entries[i];
        if(e->directory) strcpy(t->details[i],"—");
        else if(e->size<1024) snprintf(t->details[i],32,"%llu B",(unsigned long long)e->size);
        else if(e->size<1048576) snprintf(t->details[i],32,"%llu KiB",(unsigned long long)((e->size+1023)/1024));
        else snprintf(t->details[i],32,"%llu MiB",(unsigned long long)(e->size/1048576));
        time_t stamp=(time_t)e->modified;struct tm utc;
        if(stamp>0 && stamp<=253402300799LL && gmtime_r(&stamp,&utc) && utc.tm_year>=70 && utc.tm_year<=8099)
            { if(!strftime(t->file_dates[i],24,"%Y-%m-%d %H:%M",&utc)) strcpy(t->file_dates[i],"—"); }
        else strcpy(t->file_dates[i],"—");
        const char *kind=e->directory?(srv_bundle_named(e->name)?"App":"Folder"):"File";
        t->table_rows[i]=(struct desk_table_row){.id=ids[i],.cells={e->name,kind,t->details[i],t->file_dates[i]}};
    }
    desk_table_rows(&t->table,t->table_rows,t->file_count);t->window.dirty=1;
}
/* Keep navigation state separate from in-flight folder requests. A failed request
 * never consumes history or changes the authoritative displayed folder. */
static int normalize_path(const char *path,char target[DESK_FILE_PATH]) {
    return desk_path_normalize(target,DESK_FILE_PATH,path);
}
static void remember_selection(struct tool *t) {
    if(t->location_index<0 || t->location_index>=t->location_count) return;
    struct tool_location *location=&t->locations[t->location_index];
    int selected=t->table.body.selected;
    location->selected=selected>=0 && selected<t->file_count?t->table_rows[selected].id:0;
    location->view=t->grid_mode;
    location->scroll=t->grid_mode?t->grid.collection.offset:t->table.body.scroll.offset;
}
static int list_page(struct tool *t,const char *path,unsigned offset) {
    char target[DESK_FILE_PATH];
    if(normalize_path(path,target) || !t->worker_ready || desk_file_job_start(&t->job,DESK_FILE_LIST,target,NULL,0,offset?DESK_FILE_LIST_PAGE:0,offset)) {
        tool_status(t,"Enter an absolute folder path and try again.");return -1;
    }
    remember_selection(t);t->location_pending=-1;t->file_pending_offset=offset;
    tool_status(t,"Opening folder…");tool_layout(t);return 0;
}
static int list_directory(struct tool *t,const char *path) {
    return list_page(t,path,0);
}
static void location_commit(struct tool *t) {
    int index=t->location_pending;t->location_pending=-1;
    if(index>=0 && index<t->location_count && !strcmp(t->locations[index].path,t->job.request.path)) {
        t->location_index=index;return;
    }
    if(t->location_index>=0 && !strcmp(t->locations[t->location_index].path,t->job.request.path)) return;
    t->location_count=t->location_index+1;
    if(t->location_count==TOOL_HISTORY) {
        memmove(t->locations,t->locations+1,(TOOL_HISTORY-1)*sizeof(*t->locations));t->location_count--;
    }
    t->location_index=t->location_count++;
    struct tool_location *location=&t->locations[t->location_index];*location=(struct tool_location){0};strcpy(location->path,t->job.request.path);
}
static bool files_on_sdxc(const struct tool *t) {
    size_t length=sizeof(SRV_SDXC_PATH)-1;
    return !strncmp(t->saved_path,SRV_SDXC_PATH,length) &&
        (!t->saved_path[length] || t->saved_path[length]=='/');
}

static int usb_browsable(unsigned state) {
    return state==SRV_USB_RW || state==SRV_USB_RO || state==SRV_USB_BUSY || state==SRV_USB_ERROR;
}
static void usb_select(struct tool *t,unsigned index) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        unsigned slot=(i+index)%SRV_USB_VOLUMES;
        if(!t->usb_volumes[slot]) continue;
        t->usb_index=slot;
        long v=t->usb_volumes[slot];
        unsigned state=SRV_USB_STATE(v);
        const char *label=state==SRV_USB_SAFE?"Safe to remove":state==SRV_USB_BUSY?"Drive in use":
            state==SRV_USB_EJECTING?"Ejecting…":state==SRV_USB_ERROR?"Eject failed":
            state==SRV_USB_UNSUPPORTED?"Unsupported":NULL;
        if(label)snprintf(t->usb_label,sizeof(t->usb_label),"%s",label);
        else snprintf(t->usb_label,sizeof(t->usb_label),"USB %u%s",SRV_USB_GENERATION(v),
                      state==SRV_USB_RO?" (read only)":"");
        break;
    }
    tool_layout(t);
    t->window.dirty=1;
}

static void usb_tick(struct tool *t) {
    int changed=0;
    t->usb_count=0;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        long value=srv_usb_volume(i,0);
        if(value<0)value=0;
        if(value!=t->usb_volumes[i]) {
            t->usb_volumes[i]=value;
            desk_log("desktools: usb slot=%u generation=%u state=%u\n",i,SRV_USB_GENERATION(value),SRV_USB_STATE(value));
            changed=1;
        }
        if(value)t->usb_count++;
    }
    if(changed)usb_select(t,t->usb_index);
}

static int usb_departed(const struct tool *t) {
    if(strncmp(t->saved_path,"/usb",4))return 0;
    const char *s=t->saved_path+4;
    if(*s<'1' || *s>'9')return 0;
    uint64_t n=0;
    while(*s>='0' && *s<='9') {
        n=n*10+(*s++-'0');
        if(n>UINT32_MAX)return 0;
    }
    if(*s && *s!='/')return 0;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        long v=t->usb_volumes[i];
        if(SRV_USB_GENERATION(v)==n && SRV_USB_STATE(v)!=SRV_USB_SAFE)return 0;
    }
    return 1;
}

void tool_files_media_tick(struct tool *t) {
    uint64_t now=srv_ticks();
    if(now-t->sdxc_poll_tick<10) return;
    t->sdxc_poll_tick=now;
    usb_tick(t);
    long status=srv_sdxc_control(SRV_SDXC_STATUS);
    int state=status>SRV_SDXC_UNAVAILABLE && status<=SRV_SDXC_REMOVED ? (int)status : SRV_SDXC_UNAVAILABLE;
    if(state!=t->sdxc_state) {
        t->sdxc_state=state;
        tool_layout(t);
        t->window.dirty=1;
    }
    if(t->job.busy || t->closing || t->picker_mode || t->modal || t->prompt_mode || t->info_mode) return;
    if(usb_departed(t)) { list_directory(t,desk_home());return; }
    if(t->sdxc_open_pending && state!=SRV_SDXC_MOUNTING) {
        t->sdxc_open_pending=0;
        if(state==SRV_SDXC_MOUNTED) list_directory(t,SRV_SDXC_PATH);
    }
    if(files_on_sdxc(t) && (state==SRV_SDXC_EMPTY || state==SRV_SDXC_EJECTED || state==SRV_SDXC_REMOVED))
        list_directory(t,desk_home());
}

static const char *sdxc_status_label(int state) {
    switch(state) {
    case SRV_SDXC_EMPTY: return "No SD card";
    case SRV_SDXC_READY: return "SD card";
    case SRV_SDXC_MOUNTING: return "Mounting…";
    case SRV_SDXC_MOUNTED: return "SD read-only";
    case SRV_SDXC_EJECTING: return "Ejecting…";
    case SRV_SDXC_EJECTED: return "Safe to remove";
    case SRV_SDXC_BUSY: return "SD card in use";
    case SRV_SDXC_ERROR: return "SD card error";
    case SRV_SDXC_REMOVED: return "Card removed";
    default: return "";
    }
}

void tool_files_layout(struct tool *t) {
    int w=t->window.width,h=t->window.height,busy=t->job.busy || t->picker_mode,sidebar=w>=640,left=sidebar?164:16;
    int tabs=w<480?186:w>=640?264:210,nav=w-tabs-24;
    desk_tabs_configure(&t->file_views,(struct desk_rect){w-tabs-16,14,tabs,32},!busy);
    desk_button_configure(&t->buttons[7],nav>=70?(struct desk_rect){16,16,54,28}:(struct desk_rect){0},!busy && nav>=70 && t->location_index>0);
    desk_button_configure(&t->buttons[8],nav>=150?(struct desk_rect){74,16,76,28}:(struct desk_rect){0},!busy && nav>=150 && t->location_index+1<t->location_count);
    desk_button_configure(&t->buttons[0],nav>=194?(struct desk_rect){154,16,40,28}:(struct desk_rect){0},!busy && nav>=194 && t->saved_path[0] && strcmp(t->saved_path,"/"));
    desk_button_configure(&t->buttons[1],nav>=252?(struct desk_rect){198,16,54,28}:(struct desk_rect){0},!busy && nav>=252);
    desk_button_configure(&t->buttons[2],(struct desk_rect){w-100,59,84,28},!busy);
    int find=w>=640?172:w>=480?120:w>=360?88:0;
    desk_edit_configure(&t->filter,find?(struct desk_rect){w-108-find,56,find,34}:(struct desk_rect){0},&desk_font_16,!busy && find);
    desk_edit_configure(&t->path,(struct desk_rect){16,56,w-124-(find?find+52:0),34},&desk_font_16,!busy);
    for(int i=0;i<3;i++) desk_button_configure(&t->buttons[9+i],sidebar?(struct desk_rect){24,134+i*40,116,30}:(struct desk_rect){0},!busy && sidebar);
    int show_ssd=sidebar && t->ssd_present;
    desk_button_configure(&t->buttons[18],show_ssd?(struct desk_rect){24,250,116,30}:(struct desk_rect){0},show_ssd && !busy);
    int sdxc=t->sdxc_state!=SRV_SDXC_UNAVAILABLE;
    int open=t->sdxc_state==SRV_SDXC_MOUNTED || t->sdxc_state==SRV_SDXC_BUSY;
    int mount=t->sdxc_state==SRV_SDXC_READY || t->sdxc_state==SRV_SDXC_EJECTED ||
        t->sdxc_state==SRV_SDXC_ERROR;
    struct desk_rect card=sidebar?(struct desk_rect){24,show_ssd?310:274,116,30}:(struct desk_rect){16,106,116,28};
    struct desk_rect eject=sidebar?(struct desk_rect){24,show_ssd?346:310,116,30}:(struct desk_rect){140,106,116,28};
    desk_button_configure(&t->buttons[12],mount?card:(struct desk_rect){0},!busy && mount);
    desk_button_configure(&t->buttons[13],open?card:(struct desk_rect){0},!busy && open);
    desk_button_configure(&t->buttons[14],open?eject:(struct desk_rect){0},!busy && open);
    int table_top=sdxc && !sidebar?142:102;
    unsigned usb=SRV_USB_STATE(t->usb_volumes[t->usb_index]);
    int visible=t->usb_count>0,more=t->usb_count>1;
    int width=w-left-16-92-(more?76:0);
    if(width>204)width=204;
    desk_button_configure(&t->buttons[15],visible?(struct desk_rect){left,table_top,width,28}:(struct desk_rect){0},
        visible && !busy && usb_browsable(usb));
    desk_button_configure(&t->buttons[16],visible?(struct desk_rect){left+width+8,table_top,84,28}:(struct desk_rect){0},
        visible && !busy && usb_browsable(usb));
    desk_button_configure(&t->buttons[17],more?(struct desk_rect){left+width+100,table_top,68,28}:(struct desk_rect){0},more && !busy);
    if(visible)table_top+=36;
    int paged=t->file_offset || t->file_more;
    desk_button_configure(&t->buttons[19],paged?(struct desk_rect){left,table_top,110,28}:(struct desk_rect){0},
                          !busy && t->file_offset);
    desk_button_configure(&t->buttons[20],paged?(struct desk_rect){left+118,table_top,100,28}:(struct desk_rect){0},
                          !busy && t->file_more);
    if(paged)table_top+=36;
    desk_table_configure(&t->table,(struct desk_rect){left,table_top,w-left-16,h-88-table_top},!busy);
    grid_layout(t,t->table.frame,!busy);
    int writable=!busy && !tool_files_on_ssd(t),rename=w>=480;
    int create=w-202-(rename?88:0);
    desk_edit_configure(&t->name,(struct desk_rect){left,h-76,create-left-8,34},&desk_font_16,writable);
    desk_button_configure(&t->buttons[3],(struct desk_rect){create,h-73,112,28},writable);
    desk_button_configure(&t->buttons[4],rename?(struct desk_rect){w-170,h-73,80,28}:(struct desk_rect){0},writable && rename && t->table.body.selected>=0);
    desk_button_configure(&t->more_button,(struct desk_rect){w-82,h-73,66,28},!busy);
}

/* Lay out the trailing components first. Reuse the same geometry for input
 * and drawing, and leave the last component editable on click. */
static int path_parts(struct tool *t,struct desk_canvas *canvas,int x,int y) {
    if(t->path.focused || !t->saved_path[0] || strcmp(t->path_text.data,t->saved_path))return 0;
    struct desk_rect r=desk_widget_inset(t->path.frame,4);
    struct desk_theme theme=desk_app_theme(&t->window);
    if(canvas)desk_fill(canvas,r,theme.surface);
    char path[DESK_FILE_PATH];
    strcpy(path,t->saved_path);
    int last=strlen(path),width_needed=desk_text_width(theme.body,path)+18;
    if(last>1) {
        width_needed+=18;
        for(int i=1;i<last;i++)
            if(path[i]=='/')width_needed+=18-desk_text_width(theme.body,"/");
    }
    int right=r.x+(width_needed>r.w?r.w:width_needed);
    while(last && right-r.x>24) {
        int start=last;
        while(start && path[start-1]!='/')start--;
        if(last==1)start=0;
        int width=desk_text_width(theme.body,path+start)+18;
        if(width>right-r.x)width=right-r.x;
        struct desk_rect part={right-width,r.y,width,r.h};
        int parent=t->saved_path[last]!=0;
        if(canvas) {
            desk_label_ellipsis(canvas,(struct desk_rect){part.x+3,r.y+3,width-8,r.h-3},theme.body,path+start,parent?theme.accent:theme.text);
            if(parent)desk_text(canvas,theme.body,right-12,r.y+3,">",theme.muted);
        } else if(parent && desk_widget_contains(part,x,y)) {
            list_directory(t,path);return 1;
        }
        if(!start)break;
        last=start==1?1:start-1;
        path[last]=0;right-=width;
    }
    return 0;
}
int tool_files_path_click(struct tool *t,int x,int y) {
    return t->path.enabled && desk_widget_contains(t->path.frame,x,y) && path_parts(t,NULL,x,y);
}
void tool_files_draw(struct tool *t,struct desk_canvas *c) {
    struct desk_theme resolved=desk_app_theme(&t->window);
    if(t->window.width>=640) {
        desk_fill(c,(struct desk_rect){16,102,132,t->window.height-190},resolved.track);
        desk_label_draw(c,(struct desk_rect){24,106,116,24},resolved.body,"Places",resolved.muted);
    }
    if(t->sdxc_state!=SRV_SDXC_UNAVAILABLE) {
        int narrow_label_x=t->buttons[14].frame.w?264:t->buttons[12].frame.w?140:16;
        struct desk_rect label=t->window.width>=640?(struct desk_rect){24,t->ssd_present?286:250,116,24}:
            (struct desk_rect){narrow_label_x,106,t->window.width-narrow_label_x-16,28};
        desk_label_draw(c,label,resolved.body,sdxc_status_label(t->sdxc_state),resolved.muted);
    }
    if(t->filter.frame.w) desk_label_draw(c,(struct desk_rect){t->filter.frame.x-44,62,40,24},resolved.body,"Find",resolved.muted);
    desk_ui_draw(c,&t->ui,&resolved);
    path_parts(t,c,0,0);
}
void tool_files_init(struct tool *t,const char *path) {
    t->location_index=t->location_pending=-1;
    t->ssd_present=access("/ssd",R_OK)==0;
    if(path && !strcmp(path,"--ssd-navigation")) {
        t->ssd_navigation=1;
        path="/ssd/usr/share/doc";
    }
    static const struct desk_tab views[]={{FILE_ICONS,"Icons",0},{FILE_LIST,"List",0},{FILE_DETAILS,"Details",0}};
    desk_tabs_init(&t->file_views);desk_tabs_items(&t->file_views,views,3);desk_tabs_select(&t->file_views,FILE_ICONS);
    desk_collection_init(&t->grid.collection,t->tiles,DESK_FILE_ENTRIES,&t->grid_selected,1,grid_item,NULL,t);
    t->grid.draw=grid_draw;
    desk_text_buffer_init(&t->filter_text,t->filter_store[0],t->filter_store[1],sizeof(t->filter_store[0]));
    desk_edit_init(&t->filter,&t->filter_text,0);
    for(int i=0;i<=8;i++)desk_button_centered(&t->buttons[i],1);
    desk_button_centered(&t->more_button,1);
    desk_table_init(&t->table);desk_table_columns(&t->table,file_columns,4);desk_table_sort_indicator(&t->table,0,0);
    desk_ui_add(&t->ui,TOOL_BACK,DESK_CONTROL_BUTTON,&t->buttons[7],"Back");
    desk_ui_add(&t->ui,TOOL_FORWARD,DESK_CONTROL_BUTTON,&t->buttons[8],"Forward");
    desk_ui_add(&t->ui,TOOL_UP,DESK_CONTROL_BUTTON,&t->buttons[0],"Up");
    desk_ui_add(&t->ui,TOOL_OPEN,DESK_CONTROL_BUTTON,&t->buttons[1],"Open");
    desk_ui_add(&t->ui,TOOL_FILE_VIEW,DESK_CONTROL_TABS,&t->file_views,"View");
    desk_ui_add(&t->ui,TOOL_PATH,DESK_CONTROL_EDIT,&t->path,NULL);
    desk_ui_add(&t->ui,TOOL_FILTER,DESK_CONTROL_EDIT,&t->filter,NULL);
    desk_ui_add(&t->ui,TOOL_REFRESH,DESK_CONTROL_BUTTON,&t->buttons[2],"Refresh");
    desk_ui_add(&t->ui,TOOL_HOME,DESK_CONTROL_BUTTON,&t->buttons[9],"Home");
    desk_ui_add(&t->ui,TOOL_VOLUME,DESK_CONTROL_BUTTON,&t->buttons[10],"Startup disk");
    desk_ui_add(&t->ui,TOOL_ROOT,DESK_CONTROL_BUTTON,&t->buttons[11],"System root");
    desk_ui_add(&t->ui,TOOL_SSD,DESK_CONTROL_BUTTON,&t->buttons[18],"Internal SSD");
    desk_ui_add(&t->ui,TOOL_PAGE_BACK,DESK_CONTROL_BUTTON,&t->buttons[19],"Prev page");
    desk_ui_add(&t->ui,TOOL_PAGE_NEXT,DESK_CONTROL_BUTTON,&t->buttons[20],"Next page");
    desk_ui_add(&t->ui,TOOL_SD_MOUNT,DESK_CONTROL_BUTTON,&t->buttons[12],"Mount SD");
    desk_ui_add(&t->ui,TOOL_SD_OPEN,DESK_CONTROL_BUTTON,&t->buttons[13],"Open SD");
    desk_ui_add(&t->ui,TOOL_SD_EJECT,DESK_CONTROL_BUTTON,&t->buttons[14],"Eject SD");
    desk_ui_add(&t->ui,TOOL_USB_OPEN,DESK_CONTROL_BUTTON,&t->buttons[15],t->usb_label);
    desk_ui_add(&t->ui,TOOL_USB_EJECT,DESK_CONTROL_BUTTON,&t->buttons[16],"Eject");
    desk_ui_add(&t->ui,TOOL_USB_NEXT,DESK_CONTROL_BUTTON,&t->buttons[17],"Next");
    desk_ui_add(&t->ui,TOOL_LIST,DESK_CONTROL_TABLE,&t->table,NULL);
    desk_ui_add(&t->ui,TOOL_NAME,DESK_CONTROL_EDIT,&t->name,NULL);
    desk_ui_add(&t->ui,TOOL_MKDIR,DESK_CONTROL_BUTTON,&t->buttons[3],"New folder");
    desk_ui_add(&t->ui,TOOL_RENAME,DESK_CONTROL_BUTTON,&t->buttons[4],"Rename");
    desk_ui_add(&t->ui,TOOL_FILE_MORE,DESK_CONTROL_BUTTON,&t->more_button,"More");
    desk_text_buffer_set(&t->path_text,path && path[0]?path:desk_home(),strlen(path && path[0]?path:desk_home()));
    desk_text_buffer_set(&t->name_text,"New folder",10);
    t->sdxc_poll_tick=srv_ticks()-10;
    tool_files_media_tick(t);
    if(path && !strcmp(path,"--ssd-places")) {
        t->ssd_navigation=5;
        tool_files_action(t,(struct desk_action){TOOL_SSD,DESK_WIDGET_ACTIVATED});
    } else list_directory(t,t->path_text.data);
}
static int child_path(struct tool *t,const char *name,char path[DESK_FILE_PATH]) {
    return desk_path_join(path,DESK_FILE_PATH,t->saved_path,name);
}
static int basename_valid(const char *name) {
    size_t n=strlen(name);if(!n || n>=96 || !strcmp(name,".") || !strcmp(name,"..")) return 0;
    for(const unsigned char *p=(const unsigned char *)name;*p;p++)
        if(*p<32 || *p>=127 || strchr("/\\:*?\"<>|",*p)) return 0;
    return 1;
}
static void close_change(struct tool *t) {
    t->prompt_mode=t->modal=0;desk_prompt_focus(&t->prompt,0);desk_dialog_focus(&t->dialog,0);
    desk_ui_window_focus(&t->ui,t->window.focused);desk_ui_focus(&t->ui,TOOL_LIST);t->window.dirty=1;
}
static int start_change(struct tool *t,unsigned operation,const char *destination) {
    struct desk_file_change change={.device=t->file_selected.device,.inode=t->file_selected.inode,.size=t->file_selected.size,
        .modified=t->file_selected.modified,.directory=t->file_selected.directory};
    if(destination) snprintf(change.destination,sizeof(change.destination),"%s",destination);
    if(!t->worker_ready || desk_file_job_start(&t->job,operation,t->file_source,&change,sizeof(change),0,0)) {
        tool_status(t,"The file worker is unavailable. Close and reopen Files to retry.");return -1;
    }
    t->file_select_name[0]=0;
    if(destination) snprintf(t->file_select_name,sizeof(t->file_select_name),"%s",strrchr(destination,'/')+1);
    close_change(t);tool_status(t,t->transfer_action==TOOL_COPY_TO?"Copying file…":t->transfer_action==TOOL_MOVE_TO?"Moving file…":operation==DESK_FILE_DELETE?"Deleting selected item…":operation==DESK_FILE_COPY?"Duplicating file…":"Renaming selected item…");
    tool_layout(t);return 0;
}
static void open_change(struct tool *t,unsigned action) {
    int index=t->table.body.selected;if(index<0 || index>=t->file_count) { tool_status(t,"Select a file or folder first.");return; }
    t->file_selected=t->entries[index];
    t->transfer_action=0;t->transfer_folder[0]=0;
    if(child_path(t,t->file_selected.name,t->file_source)) { tool_status(t,"This path is too long.");return; }
    if(action==TOOL_DELETE) {
        char message[384];snprintf(message,sizeof(message),"Permanently delete “%s”? There is no Trash or undo yet. Folders must be empty.",t->file_selected.name);
        struct desk_dialog_choice choices[]={{1003,"Cancel",1},{1004,"Delete",1}};
        if(desk_dialog_open(&t->dialog,"Delete selected item?",message,choices,2,1003,1003)) return;
        t->modal=3;desk_ui_window_focus(&t->ui,0);tool_layout(t);desk_dialog_focus(&t->dialog,t->window.focused);
        desk_log("desktools: files-delete-confirm name=%s\n",t->file_selected.name);return;
    }
    if((action==TOOL_DUPLICATE || action==TOOL_COPY_TO || action==TOOL_MOVE_TO) && (t->file_selected.directory || t->file_selected.size>DESK_FILE_COPY_BYTES)) {
        tool_status(t,"This action supports individual files up to 16 MiB.");return;
    }
    if(action==TOOL_COPY_TO || action==TOOL_MOVE_TO) {
        t->transfer_action=action;
        tool_picker_open(t,DESK_PICKER_FOLDER);
        if(!t->picker_mode) t->transfer_action=0;
        else desk_log("desktools: files-transfer-picker action=%s source=%s\n",action==TOOL_COPY_TO?"copy":"move",t->file_source);
        return;
    }
    char name[128];snprintf(name,sizeof(name),"%s",t->file_selected.name);
    if(action==TOOL_DUPLICATE) {
        const char *dot=strrchr(t->file_selected.name,'.');
        if(dot && dot!=t->file_selected.name) snprintf(name,sizeof(name),"%.*s copy%s",(int)(dot-t->file_selected.name),t->file_selected.name,dot);
        else snprintf(name,sizeof(name),"%s copy",t->file_selected.name);
    }
    if(desk_prompt_open(&t->prompt,action==TOOL_DUPLICATE?"Duplicate file":"Rename selected item",
        action==TOOL_DUPLICATE?"Choose a name for the new copy. Existing items will not be replaced.":
        "Choose a new name. Existing items will not be replaced; folders must be empty.",name,action==TOOL_DUPLICATE?"Duplicate":"Rename")) return;
    t->prompt_mode=action==TOOL_DUPLICATE?DESK_FILE_COPY:DESK_FILE_RENAME;
    desk_ui_window_focus(&t->ui,0);tool_layout(t);desk_prompt_focus(&t->prompt,t->window.focused);
    desk_log("desktools: files-prompt operation=%d name=%s\n",t->prompt_mode,t->file_selected.name);
}
void tool_files_prompt(struct tool *t,struct desk_action a) {
    if(a.flags&DESK_WIDGET_REDRAW) t->window.dirty=1;
    if(a.id==DESK_PROMPT_FIELD) tool_clipboard_action(t,(struct desk_action){TOOL_PROMPT,a.flags});
    if(!(a.flags&DESK_WIDGET_ACTIVATED)) return;
    if(a.id==DESK_PROMPT_CANCEL) { t->transfer_action=0;t->transfer_folder[0]=0;close_change(t);tool_status(t,"File action canceled.");return; }
    if(a.id!=DESK_PROMPT_ACCEPT || !t->prompt_mode) return;
    char path[DESK_FILE_PATH];
    if(!basename_valid(t->prompt.text.data) || child_path(t,t->prompt.text.data,path)) {
        tool_status(t,"Use a name under 96 ASCII characters, without slashes or reserved punctuation.");return;
    }
    if(!strcmp(path,t->file_source)) { close_change(t);tool_status(t,"The name was unchanged.");return; }
    start_change(t,t->prompt_mode,path);
}
void tool_files_transfer_accept(struct tool *t,const char *folder) {
    char path[DESK_FILE_PATH],normalized[DESK_FILE_PATH];
    if(!t->transfer_action || normalize_path(folder,normalized) ||
       desk_path_join(path,sizeof(path),normalized,t->file_selected.name)) {
        t->transfer_action=0;tool_status(t,"The destination path is too long or invalid.");return;
    }
    if(!strcmp(path,t->file_source)) {
        t->transfer_action=0;tool_status(t,"Choose a different destination folder.");return;
    }
    strcpy(t->transfer_folder,normalized);
    if(start_change(t,t->transfer_action==TOOL_COPY_TO?DESK_FILE_COPY:DESK_FILE_RENAME,path)) {
        t->transfer_action=0;t->transfer_folder[0]=0;
    }
}
void tool_files_mark(struct tool *t,int clear) {
    int selected=t->table.body.selected;
    if(clear) {
        for(int i=0;i<t->file_count;i++)if(t->marked[i]) {
            t->marked[i]=0;t->table_rows[i].cells[1]="File";
        }
        t->mark_count=0;
    } else {
        if(!tool_files_open_with_enabled(t))return;
        if(!t->marked[selected] && t->mark_count==DESK_DROP_MAX) {
            tool_status(t,"Drag up to four files together.");return;
        }
        if(t->marked[selected])t->mark_count--;else t->mark_count++;
        t->marked[selected]^=1;
        t->table_rows[selected].cells[1]=t->marked[selected]?"Marked":"File";
    }
    t->window.dirty=1;
    if(!t->mark_count)tool_status(t,"Drag selection cleared.");
    else {
        char status[96];
        snprintf(status,sizeof(status),"%u marked for dragging. Esc clears the marks.",t->mark_count);
        tool_status(t,status);
    }
}

static struct desk_file_identity file_identity(const struct desk_file_entry *entry) {
    return (struct desk_file_identity){entry->device,entry->inode};
}
static void launch_file(struct tool *t,int application,const char *path,const struct desk_file_entry *entry) {
    if(desk_app_launch_file(&t->window,application,path,file_identity(entry)))
        tool_status(t,"The application could not be opened. Try again.");
}
/* Capture the dragged row first, then the other marks in display order.
 * Ordinary file commands continue to use only the current row. */
void tool_files_drop(struct tool *t,unsigned serial) {
    int pressed=t->grid_mode?t->grid_pressed:t->table.body.pressed;
    if(!serial || !tool_files_open_with_enabled(t) || pressed!=t->table.body.selected)return;
    t->grid_pressed=t->grid_last=-1;
    unsigned count=1;
    int row=pressed,indices[DESK_DROP_MAX]={row};
    if(t->marked[row])for(int i=0;i<t->file_count && count<DESK_DROP_MAX;i++)
        if(t->marked[i] && i!=row && !t->entries[i].directory)indices[count++]=i;
    char paths[DESK_DROP_MAX][DESK_FILE_PATH];
    for(unsigned i=0;i<count;i++)if(child_path(t,t->entries[indices[i]].name,paths[i])) {
        tool_status(t,"A file path is too long to drop.");return;
    }
    for(unsigned i=0;i<count;i++)
        if(desk_app_drop_selection(&t->window,paths[i],serial|((count-i-1)<<DESK_DROP_SHIFT),file_identity(&t->entries[indices[i]]))) {
            tool_status(t,"Could not send the files to the application.");return;
        }
}
static int profile_document_request(struct tool *t,const char *path,int choose,const struct desk_file_entry *entry) {
    struct srv_profile_session profile;
    if(!srv_profile_session_from_env(&profile) || !srv_profile_has_store(&profile))return 0;
    if(desk_app_open_selection(&t->window,path,choose,file_identity(entry)))tool_status(t,"The desktop could not accept this file. Try again.");
    return 1;
}
/* The desktop advertises optional system handlers to legacy sessions in
 * CONFIGURE.text. Only deskd resolves the actual bundles and opens them. */
#define FILES_MORE_APPS 1005u
static int more_apps(struct tool *t,const char *path) {
    char extension[SRV_BUNDLE_EXTENSION],word[SRV_BUNDLE_EXTENSION+2];
    const char *types=t->window.configure.text;
    if(!*types || !memchr(types,0,sizeof(t->window.configure.text)) ||
       !srv_bundle_document_extension(path,extension))return 0;
    snprintf(word,sizeof(word)," %s ",extension);
    return strstr(types,word)!=NULL;
}
static int current_selection(struct tool *t,const char *path,const struct desk_file_entry *entry) {
    struct srv_stat st;
    if(!srv_stat(path,&st) && st.device==entry->device && st.inode==entry->inode &&
       st.type==entry->directory) return 1;
    desk_log("desktools: refused stale file selection\n");
    tool_status(t,"This item changed. Refresh Files before opening it.");
    return 0;
}
static void open_with(struct tool *t) {
    if(!tool_files_open_with_enabled(t)) {tool_status(t,"Select a file first.");return;}
    char path[DESK_FILE_PATH];
    if(child_path(t,t->entries[t->table.body.selected].name,path)) {tool_status(t,"This path is too long to open.");return;}
    t->file_selected=t->entries[t->table.body.selected];
    if(!current_selection(t,path,&t->file_selected) || profile_document_request(t,path,1,&t->file_selected))return;
    unsigned apps[DESK_DIALOG_CHOICES-1];
    unsigned count=desk_application_handlers(path,apps,DESK_DIALOG_CHOICES-1);
    /* Keep every native choice when Cancel and the built-ins already
     * fill the small dialog. The desktop resolves optional apps afresh. */
    int extra=more_apps(t,path);
    if(extra && count>=DESK_DIALOG_CHOICES-1) {
        if(desk_app_open_selection(&t->window,path,1,file_identity(&t->file_selected)))tool_status(t,"The desktop could not accept this file. Try again.");
        return;
    }
    if(!count || count>=DESK_DIALOG_CHOICES) {tool_status(t,"No application chooser is available for this file.");return;}
    struct desk_dialog_choice choices[DESK_DIALOG_CHOICES]={{1003,"Cancel",1}};
    for(unsigned i=0;i<count;i++) {
        choices[i+1].id=TOOL_OPEN_WITH_CHOICE_BASE+apps[i];choices[i+1].enabled=1;
        snprintf(choices[i+1].label,sizeof(choices[i+1].label),"%s",desk_application_info(apps[i])->title);
    }
    if(extra)
        choices[++count]=(struct desk_dialog_choice){FILES_MORE_APPS,"More apps…",1};
    char message[384];snprintf(message,sizeof(message),"Open %s with an application. %s is the default; this choice applies to this opening only.",t->entries[t->table.body.selected].name,desk_application_info(apps[0])->title);
    if(desk_dialog_open(&t->dialog,"Open With",message,choices,count+1,1003,choices[1].id))return;
    strcpy(t->file_source,path);t->modal=4;desk_popup_cancel(&t->context);
    desk_ui_window_focus(&t->ui,0);tool_layout(t);desk_dialog_focus(&t->dialog,t->window.focused);
    desk_log("desktools: open-with shown path=%s candidates=%u default=%u\n",path,count,apps[0]);
}
void tool_files_dialog(struct tool *t,unsigned id) {
    if(t->modal==4) {
        if(id==1003) {desk_log("desktools: open-with canceled path=%s\n",t->file_source);close_change(t);tool_status(t,"Opening canceled.");return;}
        if(!current_selection(t,t->file_source,&t->file_selected)) { close_change(t);return; }
        if(id==FILES_MORE_APPS && more_apps(t,t->file_source)) {
            char path[DESK_FILE_PATH];strcpy(path,t->file_source);close_change(t);
            if(desk_app_open_selection(&t->window,path,1,file_identity(&t->file_selected)))tool_status(t,"The desktop could not accept this file. Try again.");
            return;
        }
        if(id<TOOL_OPEN_WITH_CHOICE_BASE)return;
        unsigned app=id-TOOL_OPEN_WITH_CHOICE_BASE;
        if(!desk_application_document_rank(app,t->file_source))return;
        char path[DESK_FILE_PATH];strcpy(path,t->file_source);close_change(t);
        desk_log("desktools: open-with selected app=%u key=%s path=%s\n",app,desk_application_info(app)->key,path);
        launch_file(t,app,path,&t->file_selected);return;
    }
    if(t->modal!=3) return;
    if(id==1003) { close_change(t);tool_status(t,"Delete canceled. The item was kept.");desk_log("desktools: files-delete-canceled\n"); }
    else if(id==1004) start_change(t,DESK_FILE_DELETE,NULL);
}
void tool_files_action(struct tool *t,struct desk_action a) {
    if(t->job.busy || t->prompt_mode || t->modal || t->info_mode || t->picker_mode) return;
    if(a.id==TOOL_LIST && (a.flags&DESK_WIDGET_CHANGED)) {
        desk_button_configure(&t->buttons[4],t->buttons[4].frame,!tool_files_on_ssd(t) && t->window.width>=480 && t->table.body.selected>=0);
    }
    if(a.id==TOOL_FILE_VIEW && (a.flags&DESK_WIDGET_CHANGED)) {
        tool_layout(t);desk_ui_focus(&t->ui,TOOL_LIST);
        desk_log("desktools: files-view %d\n",(int)desk_tabs_selected(&t->file_views));return;
    }
    if(a.id==TOOL_FILE_MORE && (a.flags&DESK_WIDGET_ACTIVATED)) {
        desk_ui_focus(&t->ui,TOOL_LIST);tool_context_open(t,0,0,1);return;
    }
    if(a.id==TOOL_LIST && (a.flags&DESK_TABLE_SORT)) {
        file_rows(t);desk_log("desktools: files-sort column=%d descending=%d\n",t->table.sort_column,t->table.descending);return;
    }
    if(a.id==TOOL_FILTER && (a.flags&DESK_EDIT_SUBMIT)) a=(struct desk_action){TOOL_REFRESH,DESK_WIDGET_ACTIVATED};
    if(a.id==TOOL_PATH && (a.flags&DESK_EDIT_SUBMIT)) { list_directory(t,t->path_text.data);return; }
    if(!(a.flags&DESK_WIDGET_ACTIVATED) && !(a.id==TOOL_NAME && (a.flags&DESK_EDIT_SUBMIT))) return;
    if(tool_files_on_ssd(t) && (a.id==TOOL_RENAME || a.id==TOOL_DUPLICATE || a.id==TOOL_DELETE ||
        a.id==TOOL_MOVE_TO || a.id==TOOL_MKDIR || a.id==TOOL_NAME)) {
        tool_status(t,"Internal SSD is read-only. Use Copy to for a writable location.");return;
    }
    if(a.id==TOOL_SSD && t->ssd_present) {list_directory(t,"/ssd");return;}
    if(a.id==TOOL_PAGE_BACK || a.id==TOOL_PAGE_NEXT) {
        unsigned offset=t->file_offset;
        if(a.id==TOOL_PAGE_BACK && offset>=DESK_FILE_ENTRIES)offset-=DESK_FILE_ENTRIES;
        else if(a.id==TOOL_PAGE_NEXT && t->file_more && offset<=UINT32_MAX-DESK_FILE_ENTRIES)offset+=DESK_FILE_ENTRIES;
        else return;
        list_page(t,t->saved_path,offset);
        return;
    }
    if(a.id==TOOL_USB_NEXT) { usb_select(t,t->usb_index+1);return; }
    if(a.id==TOOL_USB_OPEN || a.id==TOOL_USB_EJECT) {
        long v=t->usb_volumes[t->usb_index];
        if(!usb_browsable(SRV_USB_STATE(v)))return;
        if(a.id==TOOL_USB_OPEN) {
            char path[24];
            snprintf(path,sizeof(path),"/usb%u",SRV_USB_GENERATION(v));
            list_directory(t,path);
        } else if(srv_usb_volume(t->usb_index,SRV_USB_GENERATION(v))<0)tool_status(t,"USB drive changed.");
        return;
    }
    if(a.id==TOOL_SD_MOUNT) {
        if(srv_sdxc_control(SRV_SDXC_MOUNT)==SRV_SDXC_MOUNTING) t->sdxc_open_pending=1;
        return;
    }
    if(a.id==TOOL_SD_OPEN) { list_directory(t,SRV_SDXC_PATH);return; }
    if(a.id==TOOL_SD_EJECT) { (void)srv_sdxc_control(SRV_SDXC_EJECT);return; }
    if(a.id==TOOL_FIND) { tool_launch(t,DESK_APP_FIND,t->saved_path);return; }
    if(a.id==TOOL_OPEN_WITH) {open_with(t);return;}
    if(a.id==TOOL_SET_WALLPAPER) {
        char path[DESK_FILE_PATH];
        if(tool_files_wallpaper_enabled(t)) {
            if(child_path(t,t->entries[t->table.body.selected].name,path)) tool_status(t,"The wallpaper path is too long.");
            else if(current_selection(t,path,&t->entries[t->table.body.selected])) launch_file(t,DESK_APP_SETTINGS,path,&t->entries[t->table.body.selected]);
        }
        return;
    }
    if(a.id==TOOL_INFO) { tool_files_info_open(t);return; }
    if(a.id==TOOL_COPY_PATH) { tool_files_copy_path(t);return; }
    if(a.id==TOOL_BACK || a.id==TOOL_FORWARD) {
        int index=t->location_index+(a.id==TOOL_BACK?-1:1);
        if(index>=0 && index<t->location_count && !list_page(t,t->locations[index].path,t->locations[index].offset)) t->location_pending=index;
        return;
    }
    if(a.id==TOOL_HOME || a.id==TOOL_VOLUME || a.id==TOOL_ROOT) {
        list_directory(t,a.id==TOOL_HOME?desk_home():a.id==TOOL_VOLUME?"/fat":"/");return;
    }
    if(a.id==TOOL_RENAME || a.id==TOOL_DUPLICATE || a.id==TOOL_DELETE || a.id==TOOL_COPY_TO || a.id==TOOL_MOVE_TO) { open_change(t,a.id);return; }
    if(a.id==TOOL_UP) {
        char path[DESK_FILE_PATH];
        if(!desk_path_parent(path,sizeof(path),t->saved_path[0]?t->saved_path:"/")) list_directory(t,path);
    } else if(a.id==TOOL_REFRESH) list_page(t,t->saved_path[0]?t->saved_path:t->path_text.data,t->file_offset);
    else if(a.id==TOOL_OPEN || a.id==TOOL_LIST || a.id==TOOL_SHOW_CONTENTS) {
        if(t->table.body.selected<0) { tool_status(t,"Select a file or folder first.");return; }
        struct desk_file_entry *entry=&t->entries[t->table.body.selected];char path[DESK_FILE_PATH];
        if(child_path(t,entry->name,path)) { tool_status(t,"This path is too long to open.");return; }
        if(!current_selection(t,path,entry)) return;
        const char *suffix=strrchr(entry->name,'.');
        if(!entry->directory && a.id!=TOOL_SHOW_CONTENTS && suffix && !strcasecmp(suffix,".srvpkg")) {
            launch_file(t,DESK_APP_PACKAGES,path,entry);
        } else if(entry->directory && a.id!=TOOL_SHOW_CONTENTS && srv_bundle_named(entry->name)) {
            if(desk_app_launch_bundle(&t->window,path)) tool_status(t,"The application could not be opened.");
        } else if(entry->directory) list_directory(t,path);
        else if(a.id!=TOOL_SHOW_CONTENTS && !profile_document_request(t,path,0,entry))
            launch_file(t,desk_application_for_path(path),path,entry);
    } else if(a.id==TOOL_MKDIR || a.id==TOOL_NAME) {
        char path[DESK_FILE_PATH];
        if(!basename_valid(t->name_text.data) || child_path(t,t->name_text.data,path) || desk_file_job_start(&t->job,DESK_FILE_MKDIR,path,NULL,0,0,0)) {
            tool_status(t,"Choose an ASCII folder name under 96 characters, without reserved punctuation.");return;
        }
        tool_status(t,"Creating folder…");tool_layout(t);
    }
}
int tool_listing_decode(struct tool *t) {
    return desk_listing_decode(t->entries,t->items,t->details,t->job.incoming,t->job.response.length,t->job.response.count);
}

static void file_request_failed(struct tool *t,const char *message) {
    /* Selection and success feedback belong only to the mutation's immediate
     * refresh. Once that request fails, neither may affect later navigation. */
    char status[sizeof(t->status)];
    if(t->file_notice[0]) {
        snprintf(status,sizeof(status),"%s, but the folder refresh failed. %s",t->file_notice,message);
        message=status;
    }
    t->file_select_name[0]=t->file_notice[0]=0;t->transfer_action=0;t->transfer_folder[0]=0;t->location_pending=-1;
    tool_status(t,message);
    if(t->closing) {
        t->closing=0;desk_app_cancel_close(&t->window);
        desk_log("window-lifecycle: close-canceled role=%d window=%llu operation=%u\n",
            t->role,(unsigned long long)t->window.window,t->job.request.operation);
    }
    if(t->saved_path[0]) desk_text_buffer_set(&t->path_text,t->saved_path,strlen(t->saved_path));
    tool_layout(t);
}

void tool_files_finish(struct tool *t,int result) {
    if(t->job.request.operation==DESK_FILE_STAT) {
        if(t->closing && (result<0 || t->job.response.status))
            file_request_failed(t,"Could not read file information. Check the volume and try again.");
        else tool_files_info_finish(t,result);
        return;
    }
    if(result<0 || t->job.response.status) {
        const char *message="Could not open or change this folder. Check the path and volume.";
        if(result<0) message=t->transfer_action?"The worker stopped; the transfer outcome is unknown. Check both folders before retrying.":"The file worker stopped. Close and reopen Files to retry.";
        else if(t->job.response.status==DESK_FILE_CHANGED) message="The selected item changed. Refresh the folder before trying again.";
        else if(t->job.response.status==DESK_FILE_EXISTS) message=t->transfer_action?"The destination already contains that name. Choose another folder.":"That name already exists. Choose a different name.";
        else if(t->job.response.status==DESK_FILE_BUSY) message="The item is open in another process. Close it and try again.";
        else if(t->job.response.status==DESK_FILE_TOO_LARGE) message="This action supports individual files up to 16 MiB.";
        else if(t->transfer_action && t->job.response.status==DESK_FILE_INVALID) message="A transfer path is unavailable. Refresh and choose an existing folder.";
        else if(t->transfer_action) message="The transfer outcome is unknown. Check both folders before retrying.";
        else if(t->job.request.operation>=DESK_FILE_RENAME) message="The change could not be verified. Refresh before retrying. Folders must be empty and the volume writable.";
        file_request_failed(t,message);return;
    }
    if(t->job.request.operation==DESK_FILE_MKDIR || t->job.request.operation>=DESK_FILE_RENAME) {
        snprintf(t->file_notice,sizeof(t->file_notice),"%s",t->transfer_action==TOOL_COPY_TO?"File copied":t->transfer_action==TOOL_MOVE_TO?"File moved":t->job.request.operation==DESK_FILE_DELETE?"Item deleted":
            t->job.request.operation==DESK_FILE_RENAME?"Item renamed":t->job.request.operation==DESK_FILE_COPY?"Copy verified":"Folder created");
        if(list_directory(t,t->transfer_action?t->transfer_folder:t->saved_path)) file_request_failed(t,"Refresh the folder before trying another change.");
        else {t->transfer_action=0;t->transfer_folder[0]=0;}
        return;
    }
    int count=tool_listing_decode(t);
    if(count<0) {
        file_request_failed(t,"The folder listing was invalid.");return;
    }
    location_commit(t);
    struct tool_location *current=&t->locations[t->location_index];
    if(current->offset!=t->file_pending_offset) {
        current->selected=0;current->scroll=0;
    }
    if(strcmp(t->saved_path,t->job.request.path) || t->file_offset!=t->file_pending_offset)
        desk_table_rows(&t->table,NULL,0);
    if(!strcmp(t->saved_path,current->path) && t->file_offset==t->file_pending_offset &&
       strcmp(current->filter,t->filter_text.data)) {
        strcpy(current->filter,t->filter_text.data);current->scroll=0;
    }
    current->offset=t->file_offset=t->file_pending_offset;
    t->file_more=t->job.response.truncated && count==DESK_FILE_ENTRIES;
    strcpy(t->saved_path,t->job.request.path);t->title_dirty=1;desk_text_buffer_set(&t->path_text,t->saved_path,strlen(t->saved_path));
    desk_text_buffer_set(&t->filter_text,current->filter,strlen(current->filter));
    if(current->filter[0]) {
        int shown=0;
        size_t length=strlen(current->filter);
        for(int i=0;i<count;i++) {
            const char *name=t->entries[i].name;
            while(*name && strncasecmp(name,current->filter,length))name++;
            if(*name)t->entries[shown++]=t->entries[i];
        }
        count=shown;
    }
    t->file_count=count;file_rows(t);
    struct tool_location *location=&t->locations[t->location_index];
    for(int i=0;i<count;i++) if(t->table_rows[i].id==location->selected) desk_list_select(&t->table.body,i);
    if(location->view==0)desk_scrollbar_set(&t->table.body.scroll,location->scroll);
    desk_log("desktools: files-location path=%s history=%d/%d\n",t->saved_path,t->location_index+1,t->location_count);
    if(t->file_select_name[0]) {
        for(int i=0;i<count;i++) if(!strcmp(t->entries[i].name,t->file_select_name)) desk_list_select(&t->table.body,i);
        t->file_select_name[0]=0;
    }
    tool_layout(t);desk_ui_focus(&t->ui,TOOL_LIST);
    if(t->grid_mode) {
        int offset=location->view==t->grid_mode?location->scroll:0;
        desk_collection_view_scroll(&t->grid,offset-t->grid.collection.offset);
        if(!offset)grid_reveal(t);
    }
    const char *volume=tool_files_on_ssd(t)?"Read-only SSD   ":"";
    snprintf(t->status,sizeof(t->status),"%s%u items%s%s%s",volume,(unsigned)count,t->job.response.truncated?" · Limited listing":"",
        t->file_notice[0]?" · ":"",t->file_notice);t->file_notice[0]=0;
    if(t->file_offset || t->file_more)
        snprintf(t->status,sizeof(t->status),"%sPage %u   %u items   Sorted within this page",volume,1+t->file_offset/DESK_FILE_ENTRIES,(unsigned)count);
    t->window.dirty=1;
    if(t->closing) { t->quit=1;return; }
    /* Exercise the same controls and document dispatch as attended use.
     * No direct launch fallback. A missing page or row fails the trial. */
    if(!t->ssd_navigation)return;
    desk_log("files-navigation: step=%d offset=%u count=%d path=%s\n",t->ssd_navigation,t->file_offset,count,t->saved_path);
    if(t->ssd_navigation==1 && t->file_more) {
        t->ssd_navigation=2;
        tool_files_action(t,(struct desk_action){TOOL_PAGE_NEXT,DESK_WIDGET_ACTIVATED});
    } else if(t->ssd_navigation==2 && t->file_offset==DESK_FILE_ENTRIES && count>0) {
        t->ssd_navigation=3;
        tool_files_action(t,(struct desk_action){TOOL_UP,DESK_WIDGET_ACTIVATED});
    } else if(t->ssd_navigation>=3 && t->ssd_navigation<=7) {
        /* Steps 5..7 enter through Places and walk to the paged listing.
         * Steps 1..4 are shared with the original direct-path test. */
        static const char *const names[]={"common-licenses","LGPL","usr","share","doc"};
        static const int next[]={4,0,6,7,1};
        int folder=t->ssd_navigation!=4;
        const char *name=names[t->ssd_navigation-3];
        if(!tool_files_on_ssd(t) || t->buttons[3].enabled)return;
        for(int i=0;i<count;i++) if(!!t->entries[i].directory==folder && !strcmp(t->entries[i].name,name)) {
            t->ssd_navigation=next[t->ssd_navigation-3];
            desk_list_select(&t->table.body,i);
            tool_files_action(t,(struct desk_action){TOOL_LIST,DESK_WIDGET_ACTIVATED});
            return;
        }
        if(t->file_more)tool_files_action(t,(struct desk_action){TOOL_PAGE_NEXT,DESK_WIDGET_ACTIVATED});
    }
}
