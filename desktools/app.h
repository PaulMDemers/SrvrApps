#ifndef DESKTOOLS_APP_H
#define DESKTOOLS_APP_H
#include <string.h>
#include <srvros/desk_app.h>
#include <srvros/desk_theme_preferences.h>
#include <srvros/desk_ui.h>
#include <srvros/desk_dialog.h>
#include <srvros/desk_prompt.h>
#include <srvros/desk_searchbar.h>
#include <srvros/desk_toolbar.h>
#include <srvros/desk_popup.h>
#include <srvros/desk_file_picker.h>
#include <srvros/desk_chooser.h>
#include <srvros/desk_clipboard.h>
#include <srvros/desk_file_job.h>
#include <srvros/desk_preferences.h>
#include <srvros/desktop_apps.h>
#include <srvros/desktop_wallpaper.h>
#include <srvros/desk_image_job.h>
#include <srvros/sys.h>
#include <srvros/usb_volume.h>
#include <srvros/audio_abi.h>
#include <srvros/app_bundle.h>
#include "calculator.h"
enum tool_action { TOOL_NEW=1,TOOL_OPEN,TOOL_SAVE,TOOL_PATH,TOOL_BODY,TOOL_UP,TOOL_REFRESH,TOOL_MKDIR,TOOL_LIST,TOOL_NAME,TOOL_PICK_LOCATION,TOOL_PICK_NAME,TOOL_RENAME,TOOL_DUPLICATE,TOOL_DELETE,TOOL_PROMPT,TOOL_BACK,TOOL_FORWARD,TOOL_HOME,TOOL_VOLUME,TOOL_ROOT,TOOL_FIND,TOOL_FIND_NEXT,TOOL_FIND_PREVIOUS,TOOL_FIND_QUERY,TOOL_FIND_CLOSE,TOOL_INFO,TOOL_COPY_PATH,TOOL_REPLACE,TOOL_REPLACEMENT,TOOL_OPEN_WITH,TOOL_COPY_TO,TOOL_MOVE_TO,TOOL_SHOW_CONTENTS };
#define TOOL_OPEN_WITH_CHOICE_BASE 1100u
#define TOOL_SET_WALLPAPER 1130u
enum { SYSTEM_TABLE=40,SYSTEM_PAUSE,SYSTEM_REFRESH,SYSTEM_TABS,SYSTEM_NETWORK_TABLE,SYSTEM_PROCESSES,SYSTEM_NETWORK,SYSTEM_DIAGNOSTICS,SYSTEM_DEVICES,SYSTEM_DEVICE_TABLE,SYSTEM_SENSORS,SYSTEM_SENSOR_TABLE,SYSTEM_BATTERY_START,SYSTEM_BATTERY_STOP,SYSTEM_WIFI,SYSTEM_WIFI_TABLE,SYSTEM_WIFI_SELECT,SYSTEM_WIFI_ADAPTER,SYSTEM_WIFI_CONNECT,SYSTEM_WIFI_DISCONNECT,SYSTEM_WIFI_RESCAN,SYSTEM_WIFI_FORGET,SYSTEM_WIFI_SAVE };
enum { SETTINGS_POINTER_SPEED=100,SETTINGS_POINTER_ACCELERATION,SETTINGS_BRIGHTNESS,SETTINGS_DISABLE_WHILE_TYPING,SETTINGS_TAP_CLICK,SETTINGS_TWO_FINGER_TAP,SETTINGS_AUDIO_VOLUME,SETTINGS_AUDIO_SPEAKERS,SETTINGS_AUDIO_HEADPHONES,SETTINGS_AUDIO_TEST,SETTINGS_AUDIO_STOP,SETTINGS_KEY_LIGHT };
enum { SETTINGS_CURSOR_ICON=120,SETTINGS_CURSOR_SCALE=SETTINGS_CURSOR_ICON+DESK_CURSOR_ICON_COUNT };
enum { SETTINGS_DISPLAY_MODE=200,SETTINGS_DISPLAY_SCALE,SETTINGS_DISPLAY_APPLY,SETTINGS_DISPLAY_KEEP,SETTINGS_DISPLAY_REVERT,SETTINGS_WIFI };
enum { SETTINGS_ACCENT_BLUE=400,SETTINGS_ACCENT_GRAPHITE,SETTINGS_ACCENT_TEAL,SETTINGS_GLASS_SOLID,SETTINGS_GLASS_SUBTLE,SETTINGS_GLASS_CLEAR,SETTINGS_STYLE_SILVER,SETTINGS_STYLE_AERO,SETTINGS_STYLE_AQUA };
enum { SETTINGS_TABS=420, SETTINGS_WALLPAPER_FIRST };
enum { SETTINGS_WALLPAPER_BUILTINS=DESK_WALLPAPER_COUNT+DESK_WALLPAPER_GENERATED_COUNT,
       SETTINGS_WALLPAPER_COUNT=SETTINGS_WALLPAPER_BUILTINS+DESK_WALLPAPER_CUSTOM_COUNT,
       SETTINGS_WALLPAPER_ADD=SETTINGS_WALLPAPER_FIRST+SETTINGS_WALLPAPER_COUNT,
       SETTINGS_WALLPAPER_REMOVE_FIRST,
       SETTINGS_WALLPAPER_LAYOUT=SETTINGS_WALLPAPER_REMOVE_FIRST+DESK_WALLPAPER_CUSTOM_COUNT,
       SETTINGS_WALLPAPER_LAYOUT_FIRST,
       SETTINGS_WALLPAPER_MODE=SETTINGS_WALLPAPER_LAYOUT_FIRST+DESK_WALLPAPER_LAYOUT_COUNT,
       SETTINGS_WALLPAPER_MODE_FIRST,
       SETTINGS_SLIDESHOW_INTERVAL=SETTINGS_WALLPAPER_MODE_FIRST+DESK_WALLPAPER_MODE_COUNT,
       SETTINGS_SLIDESHOW_INTERVAL_FIRST,
       SETTINGS_SLIDESHOW_TOGGLE=SETTINGS_SLIDESHOW_INTERVAL_FIRST+DESK_WALLPAPER_INTERVAL_COUNT,
       SETTINGS_MANAGE_USERS, SETTINGS_CHANGE_PASSWORD, SETTINGS_IDLE_LOCK };
enum settings_page { SETTINGS_APPEARANCE, SETTINGS_WALLPAPER, SETTINGS_GENERAL, SETTINGS_DEVICES, SETTINGS_USERS, SETTINGS_PAGE_COUNT };
enum {
    CALC_EVALUATE=70, CALC_CLEAR, CALC_USE, CALC_COPY, CALC_HISTORY,
    CALC_KEY_FIRST=300, CALC_AUX_FIRST=350,
    CALC_TABS=600, CALC_PANEL_BUTTON, CALC_CHOICE, CALC_CLEAR_HISTORY,
    CALC_FOR_BASIC, CALC_FOR_SCIENTIFIC, CALC_FOR_PROGRAMMER, CALC_FOR_CONVERT,
    CALC_TOOLS, CALC_PERCENT, CALC_SQUARE, CALC_SQRT, CALC_RECIPROCAL,
    CALC_MEM_CLEAR, CALC_MEM_RECALL, CALC_MEM_STORE, CALC_MEM_ADD, CALC_MEM_SUBTRACT,
    CALC_ANGLE, CALC_FUNCTIONS, CALC_BASE, CALC_WIDTH, CALC_SIGN, CALC_OPERATORS, CALC_BITS,
    CALC_PREVIOUS_BYTE, CALC_NEXT_BYTE, CALC_CATEGORY, CALC_FROM, CALC_TO, CALC_SWAP,
    CALC_HEX_FIRST=650, CALC_BIT_FIRST=670
};
enum { TOOL_SD_MOUNT=80, TOOL_SD_OPEN, TOOL_SD_EJECT, TOOL_USB_OPEN, TOOL_USB_EJECT, TOOL_USB_NEXT, TOOL_SSD, TOOL_PAGE_BACK, TOOL_PAGE_NEXT, TOOL_FILE_VIEW, TOOL_FILTER, TOOL_FILE_MORE };
#define CALC_HISTORY_LIMIT 16
#define CALC_EXPRESSION_BYTES 256
#define CALC_RESULT_BYTES 72
#define CALC_AUX_LIMIT 11
#define CALC_CHOICE_LIMIT 24
struct calc_settings {
    enum calc_mode mode;
    int degrees;
    struct calc_program_options program;
    struct calc_conversion conversion;
};
struct calc_value { double real; uint64_t integer; int valid; };
struct calc_entry {
    uint64_t id;
    struct calc_settings settings;
    struct calc_value value;
    char expression[CALC_EXPRESSION_BYTES], result[CALC_RESULT_BYTES];
};
struct calc_draft {
    struct calc_value value;
    char expression[CALC_EXPRESSION_BYTES];
    int just_evaluated;
};
enum tool_pending { TOOL_PENDING_NONE,TOOL_PENDING_NEW,TOOL_PENDING_OPEN,TOOL_PENDING_CLOSE };
#define TOOL_HISTORY 24
enum { TOOL_TEXT_MORE=92, TOOL_QUICK_FIND, MENU_SAVE_AS=106 };
enum file_view { FILE_ICONS=1, FILE_LIST, FILE_DETAILS };
struct tool_location {
    char path[DESK_FILE_PATH],filter[96];
    uint64_t selected;
    int scroll,view;
    unsigned offset;
};
struct tool {
    int role,quit,worker_ready,modal,pending,closing,body_size,title_dirty,new_window;
    struct desk_app window;
    struct desk_ui ui;
    struct desk_dialog dialog;
    struct desk_popup context;
    struct desk_properties properties;
    struct desk_ui info_ui;
    struct desk_button info_buttons[3];
    int info_mode,info_ready;
    char info_path[DESK_FILE_PATH],info_notice[128];
    struct desk_prompt prompt;
    struct desk_searchbar search;
    struct desk_toolbar text_tools;
    struct desk_edit quick_find;
    struct desk_button find_next;
    int search_open,search_focus;
    int prompt_mode,transfer_action;
    char transfer_folder[DESK_FILE_PATH];
    struct desk_file_entry file_selected;
    char file_source[DESK_FILE_PATH],file_select_name[96],file_notice[80];
    struct desk_file_picker picker;
    struct desk_chooser chooser;
    struct desk_file_entry chooser_entries[DESK_FILE_ENTRIES];
    struct desk_list_item chooser_items[DESK_FILE_ENTRIES];
    char chooser_details[DESK_FILE_ENTRIES][32];
    int picker_mode,dialog_separate,quit_application,close_canceled;
    struct desk_button buttons[32];
    int sdxc_state,sdxc_open_pending;
    uint64_t sdxc_poll_tick;
    long usb_volumes[SRV_USB_VOLUMES];
    unsigned usb_index,usb_count;
    char usb_label[32];
    struct desk_check checks[22];
    struct desk_check cursor_icons[DESK_CURSOR_ICON_COUNT];
    struct desk_slider pointer_speed,cursor_scale,brightness,key_light,audio_volume;
    struct srv_audio_status audio;
    uint64_t audio_serial,audio_at;
    int audio_pending,audio_requested,audio_wanted_volume;
    unsigned audio_queued_op,audio_queued_value,audio_watch_op;
    int brightness_percent,brightness_pending,brightness_refresh;
    int key_light_state,key_light_level,light_change;
    uint64_t brightness_serial,brightness_at;
    struct desk_display_state display;
    uint32_t display_width,display_height,display_scale;
    uint64_t display_serial,display_at,display_token;
    int display_pending,display_ready,display_selection_dirty,display_operation;
    struct desk_tabs settings_tabs;
    struct desk_tabs appearance_tabs[3];
    struct desk_scrollbar settings_scroll;
    struct desk_button manage_users,change_password,idle_lock;
    char idle_lock_label[40];
    char settings_user[32];
    struct desk_button wallpapers[SETTINGS_WALLPAPER_COUNT],wallpaper_add,wallpaper_layout_picker;
    struct desk_button wallpaper_mode_picker,slideshow_interval,slideshow_toggle;
    struct desk_button wallpaper_remove[DESK_WALLPAPER_CUSTOM_COUNT];
    char wallpaper_add_label[20],wallpaper_layout_label[32],wallpaper_mode_label[32];
    char slideshow_interval_label[32],slideshow_toggle_label[24];
    unsigned wallpaper_editor;
    int wallpaper_import_apply;
    struct desk_image_job wallpaper_job;
    struct wallpaper_thumbnail {
        uint32_t *pixels;
        unsigned width,height;
        struct desk_wallpaper_file file;
    } wallpaper_images[SETTINGS_WALLPAPER_COUNT];
    unsigned wallpaper_scan,wallpaper_thumbnail_card;
    uint64_t wallpaper_remove_serial,wallpaper_remove_deadline;
    struct desk_file_identity wallpaper_import_identity;
    char wallpaper_import_path[DESK_IMAGE_PATH];
    enum settings_page settings_page;
    int settings_offsets[SETTINGS_PAGE_COUNT];
    struct desk_preferences preferences;
    unsigned preferences_status,appearance_pending;
    uint64_t appearance_at;
    struct desk_preferences appearance_requested;
    int settings_capture;
    struct desk_edit path,body,name;
    struct desk_text_buffer path_text,body_text,name_text;
    struct desk_text_history *body_history;
    int body_history_owned;
    char path_store[2][DESK_FILE_PATH],body_store[2][DESK_FILE_BYTES+1],name_store[2][128];
    struct desk_table table,calc_history;
    struct desk_table_row calc_rows[CALC_HISTORY_LIMIT];
    struct calc_entry calc_entries[CALC_HISTORY_LIMIT];
    struct calc_draft calc_drafts[3];
    struct calc_settings calc_settings;
    struct calc_value calc_value;
    char calc_result[CALC_RESULT_BYTES];
    uint64_t calc_next_id;
    double calc_memory;
    int calc_count,calc_just_evaluated,calc_memory_valid;
    unsigned calc_panel,calc_byte;
    struct desk_rect calc_keys;
    struct desk_tabs calc_tabs;
    struct desk_button calc_panel_button,calc_aux[CALC_AUX_LIMIT];
    char calc_panel_label[16],calc_aux_labels[CALC_AUX_LIMIT][24];
    unsigned calc_aux_actions[CALC_AUX_LIMIT];
    struct desk_list calc_choices;
    struct desk_list_item calc_items[CALC_CHOICE_LIMIT];

    struct srv_process_info processes[DESK_TABLE_MAX_ROWS];
    struct desk_table_row table_rows[DESK_TABLE_MAX_ROWS];
    char process_numbers[DESK_TABLE_MAX_ROWS][3][24];
    struct srv_meminfo system_memory;
    struct desk_tabs system_tabs;
    struct desk_table network_table;
    struct srv_net_status_info network;
    struct desk_table_row network_rows[16+SRV_NET_ADAPTER_MAX*4];
    char network_labels[SRV_NET_ADAPTER_MAX*4][32];
    char network_values[16+SRV_NET_ADAPTER_MAX*4][80];
    int network_valid;
    struct desk_table wifi_table;
    struct srv_wifi_snapshot wifi;
    struct desk_table_row wifi_rows[SRV_WIFI_ROWS];
    char wifi_values[SRV_WIFI_ROWS][3][40];
    char wifi_notice[160];
    int wifi_valid, settings_wifi;
#ifdef SRV_WIFI_JOIN_PSK
    struct srv_wifi_join wifi_join;
    int wifi_overflow,wifi_save;
#endif
    uint64_t wifi_next_us;
    unsigned wifi_scan_draws,wifi_connected_draws;
    struct desk_table device_table;
    struct desk_table_row device_rows[160];
    char device_values[160][4][64];
    unsigned device_count,device_pci_count,device_usb_count;
    int devices_valid;
    struct srv_battery_status battery;
    struct srv_battery_control battery_control;
    uint64_t battery_refresh_tick;
    char battery_notice[96];
    struct desk_table sensor_table;
    struct desk_table_row sensor_rows[10];
    char sensor_values[10][64];
    struct srv_thermal_status thermal;
    int thermal_valid,thermal_fresh,smc_fresh,device_sensors;
    int process_count,system_paused,system_memory_valid;
    struct desk_list_item items[DESK_FILE_ENTRIES];
    struct desk_file_entry entries[DESK_FILE_ENTRIES];
    char details[DESK_FILE_ENTRIES][32],file_dates[DESK_FILE_ENTRIES][24];
    int file_count;
    struct desk_tabs file_views;
    struct desk_collection_view grid;
    struct desk_collection_slot tiles[DESK_FILE_ENTRIES];
    uint64_t grid_selected;
    int grid_pressed,grid_hover,grid_last,grid_mode;
    uint64_t grid_click;
    struct desk_edit filter;
    struct desk_text_buffer filter_text;
    char filter_store[2][96];
    struct desk_button more_button;
    unsigned char marked[DESK_FILE_ENTRIES];
    unsigned mark_count;
    unsigned file_offset,file_pending_offset;
    int file_more,ssd_present,ssd_navigation;
    struct tool_location locations[TOOL_HISTORY];
    int location_count,location_index,location_pending;
    struct desk_file_job job;
    char status[160],saved_path[DESK_FILE_PATH],pending_path[DESK_FILE_PATH];
    char saved_data[DESK_FILE_BYTES+1],clipboard[DESK_FILE_BYTES+1];
    size_t saved_length;
    struct desk_clipboard_client clip;
    unsigned clip_action,clip_target;
    uint64_t clip_revision;
    size_t clip_caret,clip_anchor;
    uint32_t saved_crc,overwrite_crc;
    struct desk_file_identity saved_identity,overwrite_identity,pending_identity;
    uint64_t refresh_tick;
};
void tool_new_window(struct tool *tool);
void tool_calculator_init(struct tool *tool);
void tool_calculator_layout(struct tool *tool);
void tool_calculator_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_calculator_action(struct tool *tool,struct desk_action action);
int tool_calculator_key(struct tool *tool,const struct srv_key_event *key);
void tool_battery_capture_tick(struct tool *tool);
void tool_wifi_init(struct tool *tool);
void tool_wifi_layout(struct tool *tool);
void tool_wifi_refresh(struct tool *tool);
void tool_wifi_cancel(struct tool *tool);
int tool_wifi_key(struct tool *tool,const struct srv_key_event *key);
void tool_wifi_tick(struct tool *tool,uint64_t now);
void tool_wifi_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_wifi_action(struct tool *tool,struct desk_action action);
void tool_system_init(struct tool *tool);
void tool_system_layout(struct tool *tool);
void tool_system_refresh(struct tool *tool,int force);
void tool_system_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_system_action(struct tool *tool,struct desk_action action);
void tool_settings_tick(struct tool *t);
int tool_settings_sensors(struct tool *t);
void tool_settings_audio(struct tool *t,const struct desk_packet *p);
void tool_settings_display(struct tool *t,const struct desk_packet *p);
void tool_settings_brightness(struct tool *t,const struct desk_packet *p);
void tool_settings_init(struct tool *tool);
void tool_settings_layout(struct tool *tool);
void tool_settings_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_settings_action(struct tool *tool,struct desk_action action);
void tool_settings_receive(struct tool *tool,const struct desk_packet *packet);
int tool_settings_pointer(struct tool *tool,struct desk_widget_event event);
void tool_settings_scroll(struct tool *tool,int delta);
void tool_settings_import_wallpaper(struct tool *tool,const char *path,int apply,struct desk_file_identity identity);
void tool_settings_wallpaper_result(struct tool *tool,const struct desk_packet *packet);
void tool_settings_close(struct tool *tool);
void tool_clipboard_action(struct tool *tool,struct desk_action action);
void tool_clipboard_result(struct tool *tool,int result);
int tool_listing_decode(struct tool *tool);
void tool_picker_open(struct tool *tool,int mode);
void tool_files_transfer_accept(struct tool *tool,const char *folder);
void tool_picker_result(struct tool *tool,struct desk_picker_result action);
void tool_picker_finish(struct tool *tool,int result);
void tool_picker_cancel(struct tool *tool);
void tool_picker_dismiss(struct tool *tool);
void tool_text_open_path(struct tool *tool,const char *path,struct desk_file_identity identity);
void tool_text_save(struct tool *tool,int choose_path);
void tool_text_save_path(struct tool *tool,const char *path,struct desk_file_identity identity);
void tool_context_open(struct tool *tool,int x,int y,int keyboard);
void tool_context_result(struct tool *tool,struct desk_menu_result result);
int tool_command_action(struct tool *tool,unsigned id);
int tool_command_key(struct tool *tool,const struct srv_key_event *key);
void tool_menu_refresh(struct tool *tool);
void tool_menu_action(struct tool *tool,unsigned id);
void tool_dispatch(struct tool *tool,struct desk_action action);
/* Selection state shared by menu/shortcut/context presentation. */
static inline int tool_files_on_ssd(const struct tool *t) {
    return t->ssd_present && (!strcmp(t->saved_path,"/ssd") || !strncmp(t->saved_path,"/ssd/",5));
}
static inline int tool_files_open_with_enabled(const struct tool *t) {
    int i=t->table.body.selected;
    return !t->job.busy && !t->modal && !t->prompt_mode && !t->picker_mode && !t->info_mode &&
        i>=0 && i<t->file_count && !t->entries[i].directory;
}
static inline int tool_files_wallpaper_enabled(const struct tool *t) {
    int index=t->table.body.selected;
    return index>=0 && index<t->file_count && !t->entries[index].directory &&
        desk_application_document_rank(DESK_APP_PREVIEW,t->entries[index].name);
}
void tool_status(struct tool *tool,const char *message);
int tool_modified(const struct tool *tool);
void tool_dialog(struct tool *tool,int mode);
void tool_layout(struct tool *tool);
void tool_content_focus(struct tool *tool,int active);
void tool_text_search_open(struct tool *tool);
void tool_text_replace_open(struct tool *tool);
void tool_text_replace(struct tool *tool,int all);
void tool_text_search_close(struct tool *tool);
void tool_text_search_step(struct tool *tool,int backwards,int restart);
void tool_text_search_action(struct tool *tool,struct desk_action action);
#define TOOL_TEXT_HISTORY_BYTES (4u*DESK_FILE_BYTES)
int tool_text_history_prepare(struct tool *tool,struct desk_text_history *reserved);
void tool_text_history_release(struct tool *tool);
void tool_text_layout(struct tool *tool);
void tool_text_init(struct tool *tool,const char *path,struct desk_file_identity identity);
void tool_text_action(struct tool *tool,struct desk_action action);
void tool_text_finish(struct tool *tool,int result);
void tool_text_request(struct tool *tool,int pending);
void tool_text_dialog(struct tool *tool,unsigned id);
void tool_files_info_open(struct tool *tool);
void tool_files_info_close(struct tool *tool);
void tool_files_info_layout(struct tool *tool);
void tool_files_info_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_files_info_action(struct tool *tool,struct desk_action action);
void tool_files_info_key(struct tool *tool,const struct srv_key_event *key);
void tool_files_info_finish(struct tool *tool,int result);
void tool_files_copy_path(struct tool *tool);
void tool_files_prompt(struct tool *tool,struct desk_action action);
void tool_files_mark(struct tool *tool,int clear);
void tool_files_drop(struct tool *tool,unsigned serial);
void tool_files_dialog(struct tool *tool,unsigned id);
int tool_files_grid_key(struct tool *t,const struct srv_key_event *key);
int tool_files_grid_pointer(struct tool *t,struct desk_widget_event e,uint64_t now);
static inline int tool_files_grid_at(const struct tool *t,int x,int y) {
    const struct desk_collection *c=&t->grid.collection;
    int i=desk_collection_hit(c,x,y);
    return i<0 || c->slots[i].item.header?-1:(int)c->slots[i].item.id-1;
}
int tool_files_path_click(struct tool *t,int x,int y);
void tool_files_layout(struct tool *tool);
void tool_files_draw(struct tool *tool,struct desk_canvas *canvas);
void tool_files_init(struct tool *tool,const char *path);
void tool_files_media_tick(struct tool *tool);
void tool_files_action(struct tool *tool,struct desk_action action);
void tool_files_finish(struct tool *tool,int result);
void tool_launch(struct tool *tool,int application,const char *path);
void tool_file_capture_setup(int workspace);
void tool_file_capture_controls_enable(int cancel);
int tool_file_capture_controls_tick(struct tool *);
int tool_file_capture_busy(void);
unsigned tool_file_capture_cycles(void);
void tool_file_capture_begin(struct tool *,uint64_t);
void tool_file_capture_finish(struct tool *,int);
int tool_file_capture_report(void);
#endif
