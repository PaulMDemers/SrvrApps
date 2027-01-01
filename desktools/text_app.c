#include <srvros/desk_paths.h>
#include "app.h"
#include "timing.h"
#include <srvros/desk_log.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

int tool_modified(const struct tool *t) {
    return t->body_text.length!=t->saved_length || memcmp(t->body_text.data,t->saved_data,t->saved_length);
}
static void cancel_pending(struct tool *t) {
    if(t->pending==TOOL_PENDING_CLOSE || t->closing)t->close_canceled=1;
    t->pending=t->closing=0;desk_app_cancel_close(&t->window);
}
static void load(struct tool *t,const char *path,struct desk_file_identity identity) {
    if(!t->worker_ready || desk_file_job_start(&t->job,DESK_FILE_READ,path,NULL,0,0,0)) { tool_status(t,"The document could not be opened.");cancel_pending(t);return; }
    t->job.request.expected=identity;
    tool_status(t,"Opening document…");tool_layout(t);
}
static void save(struct tool *t,int overwrite) {
    const char *path=overwrite?t->job.request.path:t->path_text.data;
    char destination[DESK_FILE_PATH];snprintf(destination,sizeof(destination),"%s",path);
    unsigned flags=overwrite || (t->saved_path[0] && !strcmp(destination,t->saved_path))?DESK_FILE_EXPECT_EXISTING:0;
    uint32_t crc=overwrite?t->overwrite_crc:t->saved_crc;
    if(!t->worker_ready || desk_file_job_save(&t->job,destination,t->body_text.data,t->body_text.length,flags,crc,
        overwrite?t->overwrite_identity:t->saved_identity)) {
        tool_status(t,"Enter an absolute file path, then try Save again.");cancel_pending(t);return;
    }
    tool_status(t,"Saving document…");tool_layout(t);
}
void tool_text_save(struct tool *t,int choose_path) {
    if(t->job.busy) return;
    if(choose_path || !t->saved_path[0] || strcmp(t->path_text.data,t->saved_path)) tool_picker_open(t,DESK_PICKER_SAVE);
    else save(t,0);
}
void tool_text_save_path(struct tool *t,const char *path,struct desk_file_identity identity) {
    if(desk_text_buffer_set(&t->path_text,path,strlen(path))<0) { tool_status(t,"This path is too long.");cancel_pending(t);return; }
    save(t,0);
    if(t->job.busy && !(t->job.request.flags&DESK_FILE_EXPECT_EXISTING))
        t->job.request.expected=identity;
}
static void continue_action(struct tool *t) {
    int pending=t->pending;t->pending=0;
    if(pending==TOOL_PENDING_CLOSE) { t->quit=1;return; }
    if(pending==TOOL_PENDING_OPEN) { load(t,t->pending_path,t->pending_identity);return; }
    if(pending==TOOL_PENDING_NEW) {
        tool_text_search_close(t);
        desk_text_buffer_set(&t->body_text,"",0);
        char initial[DESK_FILE_PATH];snprintf(initial,sizeof(initial),"%s/Untitled.txt",desk_home());
        desk_text_buffer_set(&t->path_text,initial,strlen(initial));
        t->saved_identity=(struct desk_file_identity){0};
        t->saved_path[0]=t->saved_data[0]=0;t->saved_length=0;t->saved_crc=0;
        t->body.scroll_x=t->body.scroll_y=0;t->title_dirty=1;
        tool_status(t,"New document. Choose a path and save when ready.");desk_ui_focus(&t->ui,TOOL_BODY);
    }
}
/* Reserved storage belongs to the enclosing mapped document, never the heap.
 * Standalone callers retain the existing allocation/fallback behavior. */
int tool_text_history_prepare(struct tool *t,struct desk_text_history *reserved) {
    if(t->body_history)return -1;
    t->body_history=reserved?reserved:malloc(sizeof(*t->body_history)+TOOL_TEXT_HISTORY_BYTES);
    t->body_history_owned=!reserved && t->body_history!=NULL;
    if(!t->body_history)return -1;
    if(desk_text_buffer_history(&t->body_text,t->body_history,
        (char *)(t->body_history+1),TOOL_TEXT_HISTORY_BYTES)) {
        tool_text_history_release(t);return -1;
    }
    return 0;
}
void tool_text_history_release(struct tool *t) {
    if(t->body_history_owned)free(t->body_history);
    t->body_history=NULL;t->body_history_owned=0;t->body_text.journal=NULL;
    t->body_text.history=0;
}
static void text_controls(struct tool *t) {
    static const struct desk_menu_item actions[]={
        {TOOL_NEW,0,"New","Ctrl-N"},{TOOL_OPEN,0,"Open","Ctrl-O"},
        {TOOL_SAVE,0,"Save","Ctrl-S"},{MENU_SAVE_AS,0,"Save As","Ctrl-Shift-S"},
        {TOOL_FIND,0,"Find","Ctrl-F"},{TOOL_REPLACE,0,"Replace","Ctrl-H"}
    };
    desk_toolbar_init(&t->text_tools,&t->ui,actions,sizeof(actions)/sizeof(*actions),TOOL_TEXT_MORE);
    desk_edit_init(&t->quick_find,&t->search.text,0);
    desk_button_centered(&t->find_next,1);
    desk_ui_add(&t->ui,TOOL_QUICK_FIND,DESK_CONTROL_EDIT,&t->quick_find,"Find text");
    desk_ui_add(&t->ui,TOOL_FIND_NEXT,DESK_CONTROL_BUTTON,&t->find_next,"Find next");
    desk_ui_add(&t->ui,TOOL_PATH,DESK_CONTROL_EDIT,&t->path,NULL);
    desk_ui_add(&t->ui,TOOL_BODY,DESK_CONTROL_EDIT,&t->body,NULL);
}
void tool_text_layout(struct tool *t) {
    int w=t->window.width,h=t->window.height;
    int busy=t->job.busy,read_busy=busy && t->job.request.operation==DESK_FILE_READ;
    int replacing=t->search_open && t->search.replacing;
    struct desk_toolbar *tools=&t->text_tools;
    desk_toolbar_layout(tools,(struct desk_rect){16,10,w-32,30},&desk_font_16,6);
    if(replacing || busy) {
        for(unsigned i=0;i<tools->count;i++)
            desk_button_configure(&tools->buttons[i],replacing?(struct desk_rect){0}:tools->buttons[i].frame,0);
        desk_button_configure(&tools->more,replacing?(struct desk_rect){0}:tools->more.frame,0);
    }
    desk_edit_configure(&t->path,replacing?(struct desk_rect){0}:(struct desk_rect){16,44,w-32,32},&desk_font_16,!read_busy && !replacing);
    desk_edit_configure(&t->quick_find,t->search_open?(struct desk_rect){0}:(struct desk_rect){64,80,w-184,32},&desk_font_16,!read_busy && !t->search_open);
    desk_button_configure(&t->find_next,t->search_open?(struct desk_rect){0}:(struct desk_rect){w-112,80,96,32},!read_busy && !t->search_open);
    int top=replacing?168:t->search_open?160:120;
    if(t->search_open)desk_searchbar_configure(&t->search,(struct desk_rect){16,replacing?16:80,w-32,replacing?144:72},!read_busy);
    desk_edit_configure(&t->body,(struct desk_rect){16,top,w-32,h-42-top},t->body_size==20?&desk_font_20:&desk_font_16,!read_busy);
}
void tool_text_init(struct tool *t,const char *path,struct desk_file_identity identity) {
    desk_searchbar_init(&t->search);desk_edit_scrollbars(&t->body,1);
    uint64_t timing=tool_timing_begin(t->role,t->window.window,"text-history-init");
    struct tool_phase_trace phase;tool_phase_begin(&phase);
    /* A runtime document attaches its reserved journal before opening. */
    if(!t->body_history)(void)tool_text_history_prepare(t,NULL);
    tool_phase_end(&phase,t->role,t->window.window,"text-history-init");
    tool_timing_end(t->role,t->window.window,"text-history-init",timing);
    desk_log("desktools: text history=%s\n",t->body_history?"multi-step":"single-step");
    char initial[DESK_FILE_PATH];snprintf(initial,sizeof(initial),"%s/Untitled.txt",desk_home());
    desk_text_buffer_set(&t->path_text,initial,strlen(initial));
    text_controls(t);
    tool_status(t,"Type a document. Ctrl-S saves; Tab moves between controls.");
    if(path && path[0]) {
        if(desk_text_buffer_set(&t->path_text,path,strlen(path))<0) tool_status(t,"This path is too long.");
        else load(t,path,identity);
    }
}
void tool_text_open_path(struct tool *t,const char *path,struct desk_file_identity identity) {
    if(t->job.busy || strlen(path)>=sizeof(t->pending_path)) return;
    t->pending_identity=identity;strcpy(t->pending_path,path);t->pending=TOOL_PENDING_OPEN;
    if(tool_modified(t)) tool_dialog(t,1);else continue_action(t);
}
void tool_text_request(struct tool *t,int pending) {
    if(t->job.busy) {
        if(pending==TOOL_PENDING_CLOSE) { t->closing=1;tool_status(t,"Finishing the file operation before closing…"); }
        return;
    }
    t->pending=pending;
    if(pending==TOOL_PENDING_OPEN) snprintf(t->pending_path,sizeof(t->pending_path),"%s",t->path_text.data);
    if(tool_modified(t)) tool_dialog(t,1);else continue_action(t);
}
void tool_text_action(struct tool *t,struct desk_action a) {
    if(a.id==TOOL_QUICK_FIND && (a.flags&DESK_EDIT_SUBMIT))tool_text_search_step(t,0,0);
    if((a.id==TOOL_FIND_QUERY || (a.id==TOOL_QUICK_FIND && t->search.text.length)) && (a.flags&DESK_WIDGET_CHANGED))
        tool_text_search_step(t,0,1);
    if(a.id==TOOL_TEXT_MORE && (a.flags&DESK_WIDGET_ACTIVATED)) {
        struct desk_rect r=t->text_tools.more.frame;
        desk_popup_open(&t->context,t->text_tools.overflow,t->text_tools.overflow_count,
                        r.x,r.y+r.h,(struct desk_rect){0,0,t->window.width,t->window.height},&desk_font_16,1);
        t->window.dirty=1;return;
    }
    if(a.flags&DESK_WIDGET_ACTIVATED) {
        if(a.id==TOOL_FIND) tool_text_search_open(t);
        if(a.id==TOOL_REPLACE) tool_text_replace_open(t);
        if(a.id==TOOL_FIND_NEXT || a.id==TOOL_FIND_PREVIOUS) tool_text_search_step(t,a.id==TOOL_FIND_PREVIOUS,0);
        if(a.id==TOOL_FIND_CLOSE) tool_text_search_close(t);
    }
    if(a.id==TOOL_BODY && (a.flags&DESK_WIDGET_CHANGED)) {
        t->title_dirty=1;tool_status(t,"Edited. Ctrl-S saves the current document.");
    }
    if(a.flags&DESK_EDIT_FULL) tool_status(t,"The document has reached the 64 KiB editing limit.");
    if(a.id==TOOL_PATH && (a.flags&DESK_EDIT_SUBMIT)) tool_text_request(t,TOOL_PENDING_OPEN);
    if(a.id==TOOL_OPEN && (a.flags&DESK_WIDGET_ACTIVATED)) tool_picker_open(t,DESK_PICKER_OPEN);
    if(a.id==TOOL_NEW && (a.flags&DESK_WIDGET_ACTIVATED)) tool_text_request(t,TOOL_PENDING_NEW);
    if(a.id==TOOL_SAVE && (a.flags&DESK_WIDGET_ACTIVATED) && !t->job.busy) tool_text_save(t,0);
}
void tool_text_dialog(struct tool *t,unsigned id) {
    int modal=t->modal;
    if(id==1003) {
        if(t->pending==TOOL_PENDING_CLOSE || t->closing)t->close_canceled=1;
        t->modal=0;t->pending=0;t->closing=0;
        desk_app_cancel_close(&t->window);desk_ui_window_focus(&t->ui,1);t->window.dirty=1;return;
    }
    if(id==1002 && modal==1) {
        t->modal=0;desk_ui_window_focus(&t->ui,1);continue_action(t);t->window.dirty=1;return;
    }
    if(id==1001) {
        t->modal=0;desk_ui_window_focus(&t->ui,1);if(modal==2) save(t,1);else tool_text_save(t,0);t->window.dirty=1;
    }
}
void tool_text_finish(struct tool *t,int result) {
    if(result<0) { tool_status(t,"The file worker stopped. Your text remains in this window.");cancel_pending(t);tool_layout(t);return; }
    unsigned status=t->job.response.status,operation=t->job.request.operation;
    if(status==DESK_FILE_EXISTS) {
        t->overwrite_identity=t->job.response.identity;t->overwrite_crc=t->job.response.existing_crc;tool_dialog(t,2);return;
    }
    if(status) {
        tool_status(t,status==DESK_FILE_CHANGED?"The file changed on disk. Save to a different path to keep your edits.":
            status==DESK_FILE_TOO_LARGE?"This file exceeds the 64 KiB text limit, or is not a regular file.":
            "The file operation failed. Check the path and that the volume is writable.");
        cancel_pending(t);tool_layout(t);return;
    }
    if(operation==DESK_FILE_READ) {
        tool_text_search_close(t);
        if(desk_text_buffer_set(&t->body_text,(const char *)t->job.incoming,t->job.response.length)<0) {
            tool_status(t,"This file is not supported UTF-8 text. The current document was kept.");cancel_pending(t);tool_layout(t);return;
        }
        memcpy(t->saved_data,t->job.incoming,t->job.response.length);t->saved_length=t->job.response.length;
        t->saved_identity=t->job.response.identity;
        t->saved_crc=desk_file_crc(t->saved_data,t->saved_length);
        strcpy(t->saved_path,t->job.request.path);desk_text_buffer_set(&t->path_text,t->saved_path,strlen(t->saved_path));
        t->body.scroll_x=t->body.scroll_y=0;tool_status(t,"Document opened.");
    } else if(operation==DESK_FILE_WRITE) {
        memcpy(t->saved_data,t->job.outgoing,t->job.request.length);t->saved_length=t->job.request.length;
        t->saved_identity=t->job.response.identity;
        t->saved_crc=desk_file_crc(t->saved_data,t->saved_length);strcpy(t->saved_path,t->job.request.path);
        tool_status(t,tool_modified(t)?"Saved. There are newer edits still in this window.":"Saved and verified on disk.");
    }
    t->saved_data[t->saved_length]=0;t->title_dirty=1;tool_layout(t);
    if(t->closing) { t->closing=0;tool_text_request(t,TOOL_PENDING_CLOSE); }
    else if(t->pending) {
        if(tool_modified(t)) tool_dialog(t,1);else continue_action(t);
    }
    desk_ui_focus(&t->ui,TOOL_BODY);
}
