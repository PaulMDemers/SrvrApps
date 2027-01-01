/* Icons and List share the same ordered page, selection and file identities as
 * Details. Collection IDs are local to this binding, never file identities. */
#include "files_tiles.h"

static int grid_item(void *ctx,int32_t row,int32_t col,struct desk_collection_item *item) {
    struct tool *t=ctx;
    int i=row*t->grid.collection.columns+col;
    if(!t->file_count && !i) { *item=(struct desk_collection_item){0,1};return 1; }
    if(i>=t->file_count)return 0;
    *item=(struct desk_collection_item){(uint64_t)i+1,0};
    return 1;
}

static void grid_draw(void *ctx,struct desk_canvas *canvas,const struct desk_collection_slot *slot,
                      int selected,int focused) {
    const struct tool *t=ctx;
    struct desk_theme theme=desk_app_theme(&t->window);
    struct desk_rect r=slot->frame;
    if(slot->item.header) {
        desk_label_ellipsis(canvas,desk_widget_inset(r,6),theme.body,
            t->filter_text.length?"No matching items":"No items",theme.muted);
        return;
    }
    int i=(int)slot->item.id-1;
    if(i<0 || i>=t->file_count)return;
    const struct desk_file_entry *file=&t->entries[i];
    selected=i==t->table.body.selected;
    focused=focused && t->grid.focused && selected;
    if(t->grid_mode==FILE_ICONS) {
        files_tile(canvas,&theme,r,file->name,file->directory,selected,focused,i==t->grid_hover);
    } else {
        if(selected)desk_theme_selection(canvas,r,&theme);
        else if(i==t->grid_hover)desk_fill(canvas,r,theme.track);
        struct desk_rect name={r.x+10,r.y+3,r.w-120,r.h-4};
        desk_label_ellipsis(canvas,name,theme.body,file->name,theme.text);
        desk_label_ellipsis(canvas,(struct desk_rect){r.x+r.w-102,r.y+3,98,r.h-4},
                            theme.body,file->directory?t->table_rows[i].cells[1]:t->details[i],theme.muted);
    }
    if(t->marked[i])desk_fill(canvas,(struct desk_rect){r.x+3,r.y+3,5,r.h-6},theme.accent);
}

static void grid_reveal(struct tool *t) {
    struct desk_collection_view *v=&t->grid;
    if(t->grid_mode && t->table.body.selected>=0) {
        desk_collection_focus(&v->collection,(uint64_t)t->table.body.selected+1);
        v->bar.offset=v->collection.offset;
        v->generation=v->collection.generation;
    }
}

static void grid_layout(struct tool *t,struct desk_rect frame,int enabled) {
    int view=(int)desk_tabs_selected(&t->file_views);
    int mode=view==FILE_DETAILS?0:view;
    struct desk_collection_view *v=&t->grid;
    int cols=mode==FILE_ICONS?(frame.w-18)/104:1;
    /* SrvrUI reserves two partial rows in the slot count. Widen tiles
     * on large displays instead of silently switching to Details. */
    int capacity=frame.h>0?DESK_FILE_ENTRIES/(frame.h/94+2):1;
    if(cols>capacity)cols=capacity;
    if(cols<1)cols=1;
    int rows=t->file_count?(t->file_count+cols-1)/cols:1;
    int changed=mode!=t->grid_mode || cols!=v->collection.columns;
    t->grid_hover=t->grid_pressed=t->grid_last=-1;
    t->grid_click=0;
    t->grid_mode=mode;
    if(mode && desk_collection_view_configure(v,frame,rows,cols,mode==FILE_ICONS?94:28,enabled))
        t->grid_mode=0;
    for(unsigned i=0;i<t->ui.count;i++) {
        struct desk_control *c=&t->ui.controls[i];
        if(c->id!=TOOL_LIST)continue;
        int grid=t->grid_mode!=0;
        enum desk_control_kind kind=grid?DESK_CONTROL_COLLECTION:DESK_CONTROL_TABLE;
        if(c->kind!=kind) {
            int focused=t->ui.focus==(int)i;
            if(focused)desk_ui_focus(&t->ui,0);
            c->kind=kind;
            c->state=grid?(void *)v:(void *)&t->table;
            if(focused)desk_ui_focus(&t->ui,TOOL_LIST);
        }
        break;
    }
    if(changed)grid_reveal(t);
}

static void grid_select(struct tool *t,int index) {
    unsigned flags=desk_list_select(&t->table.body,index);
    grid_reveal(t);
    tool_files_action(t,(struct desk_action){TOOL_LIST,flags});
    t->window.dirty=1;
}

int tool_files_grid_key(struct tool *t,const struct srv_key_event *key) {
    if(!t->grid_mode || t->ui.focus<0 || t->ui.controls[t->ui.focus].id!=TOOL_LIST ||
       !(key->flags&SRV_KEY_DOWN_EVENT) || !t->grid.collection.enabled ||
       key->usage==SRV_KEY_TAB || (key->modifiers&(SRV_KEY_META|SRV_KEY_ALT|SRV_KEY_CTRL)))return 0;
    struct desk_list *list=&t->table.body;
    t->grid_last=-1;
    if(key->usage==SRV_KEY_ENTER) {
        if(list->selected>=0 && !(key->flags&SRV_KEY_REPEAT))
            tool_files_action(t,(struct desk_action){TOOL_LIST,DESK_WIDGET_ACTIVATED});
    } else if(key->usage==SRV_KEY_LEFT || key->usage==SRV_KEY_RIGHT ||
              key->usage==SRV_KEY_UP || key->usage==SRV_KEY_DOWN ||
              key->usage==SRV_KEY_HOME || key->usage==SRV_KEY_END ||
              key->usage==SRV_KEY_PAGEUP || key->usage==SRV_KEY_PAGEDOWN) {
        struct desk_collection *c=&t->grid.collection;
        c->has_focus=list->selected>=0;
        c->focus_id=(uint64_t)(list->selected+1);
        desk_collection_key(c,key);
        if(c->has_focus)grid_select(t,(int)c->focus_id-1);
    } else {
        /* Preserve native incremental name lookup in both tile views. */
        list->focused=1;
        unsigned flags=desk_list_key(list,key);
        list->focused=0;
        if(flags) {
            grid_reveal(t);
            tool_files_action(t,(struct desk_action){TOOL_LIST,flags});
            t->window.dirty=1;
        }
    }
    return 1;
}

/* The window manager supplies a drop serial on release. Select on press,
 * before that serial arrives, just as the native Details control does. */
int tool_files_grid_pointer(struct tool *t,struct desk_widget_event e,uint64_t now) {
    if(!t->grid_mode || !t->grid.collection.enabled || t->modal)return 0;
    int i=tool_files_grid_at(t,e.x,e.y);
    if(e.type==DESK_WIDGET_CANCEL) { t->grid_pressed=t->grid_last=-1;i=-1; }
    if(i!=t->grid_hover) {t->grid_hover=i;t->window.dirty=1;}
    if(e.type==DESK_WIDGET_CANCEL || t->ui.capture>=0)return 0;
    if(e.pressed && e.down && desk_widget_contains(t->grid.collection.frame,e.x,e.y)) {
        desk_ui_focus(&t->ui,TOOL_LIST);
        grid_select(t,i);
        t->grid_pressed=i;
        return 1;
    }
    if(t->grid_pressed<0)return 0;
    if(!e.down) {
        int same=t->grid_pressed==i;
        t->grid_pressed=-1;
        if(same && t->grid_last==i && now && now-t->grid_click<=400000) {
            t->grid_last=-1;
            tool_files_action(t,(struct desk_action){TOOL_LIST,DESK_WIDGET_ACTIVATED});
        } else { t->grid_click=now;t->grid_last=same?i:-1; }
    }
    return 1;
}
