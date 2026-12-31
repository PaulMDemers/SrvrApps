/* Air6,2 System window. Only the monitor owns SSD admission and retirement. */
#include <srvros/desk_theme_preferences.h>
#include <srvros/desk_battery.h>
#include <srvros/desk_log.h>
#include <srvros/desk_paths.h>
#include <srvros/sys.h>
#include <srvros/key_event.h>
#include <srvros/mount_snapshot.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static const struct check { const char *id,*title,*first,*second; } checks[]={
    {"scroll","Two-finger scrolling","Scroll sideways and vertically over the numbered field.",
     "Move both ways on each axis. Check that the pointer stays still."},
    {"input","Trackpad and typing","Tap, drag a window and try a two-finger click in Files.",
     "Hold A and brush the pad. Watch for unintended clicks or motion."},
    {"display","Display and keyboard","Try F1/F2 and F5/F6. Test the brightness controls in Settings.",
     "Check again after reopening Home. Leave the keyboard light low."},
    {"redraw","Window redraw","Resize this window. Move Files over it and scroll a large folder.",
     "Check menu edges, small windows and redraw while reading files."},
    {"power","Battery and AC","With enough charge, unplug AC. Wait for Battery, then reconnect.",
     "Wait for AC again. Leave USB connected throughout."},
    {"sensors","Cooling and idle","Let the desktop idle for 30 seconds, then use other apps.",
     "Watch CPU and fan samples update. Stop if a thermal warning appears."},
    {"audio","Speakers and mute","Test mute and volume at low gain in Sound.",
     "Try the Settings test tone. Headphone routing stays disabled."},
    {"jack","Jack detection","Optional: plug in wired headphones while playback is idle.",
     "Check speaker blocking. Unplug. Skip if no headphones."},
    {"files","Home and session exit","Edit a new document, rename to M3.txt and reopen it.",
     "Use Home/Documents. Click Pass, then Save for the report."}
};
#define COUNT (sizeof(checks)/sizeof(checks[0]))
enum { BACK, PASS, FAIL, SKIP, SAVE, BUTTONS };
static const char *const labels[]={"Back","Pass","Fail","Skip","Save"};
static const char *const results[]={"pending","pass","fail","skip"};
static struct {
    struct desk_app win;
    struct desk_button button[BUTTONS];
    unsigned page,answer[COUNT],scroll[4],power,samples,missing,warnings,frames;
    int x,y,cpu,fan,peak,ready,ssd,resized,saved;
    uint64_t next,start,last_cpu,last_fan,redraw;
    unsigned cpu_updates,fan_updates;
    char battery[48],status[115],filename[64];
} a;

static int mounts(void) {
    struct srv_mount_snapshot m={0};
    int work=0;
    a.ssd=0;
    if(strcmp(desk_home(),DESK_WORKSPACE_HOME) || srv_get_mount_snapshot(&m) ||
       m.version!=SRV_MOUNT_SNAPSHOT_VERSION || m.count>SRV_MOUNT_SNAPSHOT_MAX)return 0;
    for(unsigned i=0;i<m.count;i++) {
        struct srv_mount_entry *e=&m.entries[i];
        if(!strcmp(e->mount_path,"/work"))work=e->filesystem==SRV_MOUNT_EXFAT && !e->flags;
        if(!strcmp(e->mount_path,"/ssd"))
            a.ssd=e->filesystem==SRV_MOUNT_EXT4 && e->flags==SRV_MOUNT_READONLY?1:-1;
    }
    return work && a.ssd>=0 && !access(DESK_WORKSPACE_HOME "/.workspace",R_OK);
}

static void sample(uint64_t now) {
    struct srv_thermal_status t={0};
    struct srv_smc_status f={0};
    struct srv_battery_status b={0};
    a.next=now+1000000;
    a.samples++;
    a.cpu=a.fan=-1;
    if(!srv_thermal_status(&t) && t.version==SRV_THERMAL_VERSION && t.state==SRV_THERMAL_ACTIVE &&
       t.samples && now>=t.sampled_us && now-t.sampled_us<=3000000 && (t.flags&SRV_THERMAL_PACKAGE_VALID)) {
        a.cpu=t.package_mc/1000;
        if(a.cpu>a.peak)a.peak=a.cpu;
        if(t.flags&(SRV_THERMAL_CRITICAL|SRV_THERMAL_THROTTLING))a.warnings++;
        if(t.samples!=a.last_cpu){a.cpu_updates++;a.last_cpu=t.samples;}
    }
    if(!srv_smc_status(&f) && f.version==SRV_SMC_VERSION && f.state==SRV_SMC_ACTIVE &&
       f.samples && now>=f.sampled_us && now-f.sampled_us<=3000000 && (f.flags&SRV_SMC_FAN_VALID)) {
        a.fan=f.fan_millirpm/1000;
        if(f.samples!=a.last_fan){a.fan_updates++;a.last_fan=f.samples;}
    }
    int fresh=!srv_battery_status(&b) && desk_battery_view(&b).fresh;
    if(fresh) {
        int ac=(b.flags&SRV_BATTERY_AC_PRESENT)!=0;
        snprintf(a.battery,sizeof(a.battery),"%s  %u%%",ac?"AC":"Battery",b.soc);
        if(a.power<3 && ac==(a.power!=1))a.power++;
    } else strcpy(a.battery,"Power unavailable");
    if(!fresh || a.cpu<0 || a.fan<0)a.missing++;
    a.win.dirty=1;
}

/* The report itself is the create/edit/rename exercise. Only touch a fresh
 * exclusive file, then check the media snapshot before and after publication. */
static int verified(const char *path,const char *data,size_t n,struct stat *st) {
    struct stat owned=*st;
    if(stat(path,st) || st->st_dev!=owned.st_dev || st->st_ino!=owned.st_ino || !S_ISREG(st->st_mode) || (size_t)st->st_size!=n)return 0;
    struct srv_file_verify_request q={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(q),
        .path=path,.data=data,.length=n,.expected_device=st->st_dev,.expected_inode=st->st_ino,.expected_mtime=st->st_mtime};
    return !srv_file_verify(&q);
}
static int publish(const char *data,size_t n) {
    char tmp[160],path[160];
    struct stat st;
    snprintf(a.filename,sizeof(a.filename),"Air62-%llu-%llu.txt",
        (unsigned long long)srv_getpid(),(unsigned long long)srv_ticks());
    snprintf(path,sizeof(path),DESK_WORKSPACE_HOME "/%s",a.filename);
    snprintf(tmp,sizeof(tmp),"%s.tmp",path);
    if(!stat(path,&st) || errno!=ENOENT)return 0;
    int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)return 0;
    int ok=write(fd,data,16)==16 && !fsync(fd) && write(fd,data+16,n-16)==(long)n-16 && !fsync(fd);
    if(ok && fstat(fd,&st))ok=0;
    if(close(fd) || !ok || srv_sync() || !verified(tmp,data,n,&st))return 0;
    struct srv_file_change move={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(move),
        .operation=SRV_FILE_RENAME,.expected_device=st.st_dev,.expected_inode=st.st_ino,.expected_size=st.st_size,
        .expected_mtime=st.st_mtime,.path=tmp,.destination=path};
    return !srv_file_change(&move) && !srv_sync() && verified(path,data,n,&st);
}
static void save(void) {
    char report[2048];
    a.saved=0;
    if(!mounts()) {strcpy(a.status,"Check Home and SSD mounts. Save blocked.");return;}
    int n=snprintf(report,sizeof(report),
        "Air62 Desktop Diagnostics v1\nseconds=%llu\nsamples=%u\nmissing=%u\ncpu_updates=%u\nfan_updates=%u\n"
        "cpu_c=%d\npeak_c=%d\nfan_rpm=%d\nwarnings=%u\nac_cycle=%u\nframes=%u\nresized=%d\n"
        "left=%u\nright=%u\nup=%u\ndown=%u\nssd=%s\n",
        (unsigned long long)((srv_monotonic_us()-a.start)/1000000),a.samples,a.missing,a.cpu_updates,a.fan_updates,
        a.cpu,a.peak,a.fan,a.warnings,a.power,a.frames,a.resized,a.scroll[0],a.scroll[1],a.scroll[2],a.scroll[3],
        a.ssd?"read-only":"inactive");
    for(unsigned i=0;i<COUNT;i++) {
        if(n<0 || (size_t)n>=sizeof(report))return;
        int added=snprintf(report+n,sizeof(report)-n,"operator.%s=%s\n",checks[i].id,results[a.answer[i]]);
        if(added<0)return;
        n+=added;
    }
    if(n>=16 && (size_t)n<sizeof(report) && publish(report,n)) {
        a.saved=1;
        snprintf(a.status,sizeof(a.status),"Verified in Home: %s",a.filename);
    } else strcpy(a.status,"Save failed. Keep USB attached. Check space and retry.");
    desk_log("diagnostics: verified=%d file=%s\n",a.saved,a.filename);
}

static void action(unsigned i) {
    if(i==SAVE)save();
    else if(i==BACK) {if(a.page)a.page--;}
    else if(a.page<COUNT) {
        a.answer[a.page++]=i;
        a.saved=0;
        strcpy(a.status,"Use Back to revise. Save writes a new report.");
    }
    a.win.dirty=1;
}
static void event(struct desk_packet p) {
    if(p.type==DESK_CONFIGURE || p.type==DESK_FOCUS) {
        for(int i=0;i<BUTTONS;i++)desk_button_event(&a.button[i],(struct desk_widget_event){.type=DESK_WIDGET_CANCEL});
        if(p.type==DESK_CONFIGURE && a.ready)a.resized=1;
        a.win.dirty=1;
    } else if(p.type==DESK_SCROLL) {
        if(p.x)a.scroll[p.x>0]++;
        if(p.y)a.scroll[2+(p.y>0)]++;
        a.x=(a.x+4096+((p.x%4096)*12)%4096)%4096;
        a.y=(a.y+4096+((p.y%4096)*12)%4096)%4096;
        a.win.dirty=1;
    } else if(p.type==DESK_KEY) {
        struct srv_key_event k;
        memcpy(&k,p.text,sizeof(k));
        if((k.flags&(SRV_KEY_DOWN_EVENT|SRV_KEY_CANCEL|SRV_KEY_REPEAT))!=SRV_KEY_DOWN_EVENT || k.modifiers)return;
        if(k.usage==SRV_KEY_LEFT)action(BACK);
        else if(k.codepoint=='p')action(PASS);
        else if(k.codepoint=='f')action(FAIL);
        else if(k.codepoint=='k')action(SKIP);
        else if(k.codepoint=='s')action(SAVE);
    } else if(p.type==DESK_POINTER) {
        struct desk_widget_event e={.type=p.value&DESK_POINTER_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,
            .x=p.x,.y=p.y,.down=(p.value&DESK_POINTER_LEFT)!=0,.pressed=(p.value&DESK_POINTER_PRESS)!=0};
        for(int i=0;i<BUTTONS;i++) {
            unsigned flags=desk_button_event(&a.button[i],e);
            if(flags&DESK_WIDGET_REDRAW)a.win.dirty=1;
            if(flags&DESK_WIDGET_ACTIVATED)action(i);
        }
    }
}
static void draw(struct desk_canvas *c) {
    struct desk_theme t=desk_app_theme(&a.win);
    int w=c->width,h=c->height;
    char text[128],cpu[32]="CPU n/a",fan[32]="Fan n/a";
    desk_fill(c,(struct desk_rect){0,0,w,h},t.surface);
    if(w<370 || h<260) {
        desk_label_draw(c,(struct desk_rect){8,8,w-16,26},t.body,"Enlarge for diagnostics",t.text);
        for(int i=0;i<BUTTONS;i++)desk_button_configure(&a.button[i],(struct desk_rect){0},0);
        return;
    }
    if(a.cpu>=0)snprintf(cpu,sizeof(cpu),"CPU %d C",a.cpu);
    if(a.fan>=0)snprintf(fan,sizeof(fan),"%d RPM",a.fan);
    int compact=w<610 || h<370;
    int x=16,span=w-32;
    if(a.warnings)strcpy(cpu,"CPU alert");
    snprintf(text,sizeof(text),"%s    %s    %s",a.battery,cpu,fan);
    desk_label_draw(c,(struct desk_rect){x,6,span,26},t.body,text,t.text);
    if(!compact) {
        char peak[24]="n/a";
        if(a.cpu_updates)snprintf(peak,sizeof(peak),"%d C",a.peak);
        snprintf(text,sizeof(text),"AC cycle %u/3    Peak %s    Missing %u    SSD %s",
            a.power,peak,a.missing,a.ssd==1?"read-only":a.ssd?"unsafe":"inactive");
        desk_label_draw(c,(struct desk_rect){x,32,span,24},t.body,text,t.muted);
    }
    int top=compact?38:66;
    desk_fill(c,(struct desk_rect){x,top,span,4},t.track);
    desk_fill(c,(struct desk_rect){x,top,span*a.page/COUNT,4},t.accent);
    if(w<560) {
        desk_label_draw(c,(struct desk_rect){x,top+10,span,26},t.heading,
            a.page<COUNT?checks[a.page].title:"Summary",t.text);
        desk_label_draw(c,(struct desk_rect){x,top+42,span,24},t.body,"Widen to see full instructions.",t.muted);
    } else if(a.page<COUNT) {
        snprintf(text,sizeof(text),"%u / %u   %s",a.page+1,(unsigned)COUNT,checks[a.page].title);
        desk_label_draw(c,(struct desk_rect){x,top+10,span,26},t.heading,text,t.text);
        desk_label_draw(c,(struct desk_rect){x,top+38,span,24},t.body,checks[a.page].first,t.text);
        desk_label_draw(c,(struct desk_rect){x,top+62,span,24},t.body,checks[a.page].second,t.muted);
    } else {
        unsigned fail=0,skip=0;
        for(unsigned i=0;i<COUNT;i++){fail+=a.answer[i]==FAIL;skip+=a.answer[i]==SKIP;}
        snprintf(text,sizeof(text),"Observed     %u passed    %u failed    %u skipped",(unsigned)COUNT-fail-skip,fail,skip);
        desk_label_draw(c,(struct desk_rect){x,top+10,span,26},t.heading,text,t.text);
        desk_label_draw(c,(struct desk_rect){x,top+38,span,24},t.body,a.saved?"Return to Console. Follow your SSD checklist.":"Save the report before leaving the desktop.",t.text);
        desk_label_draw(c,(struct desk_rect){x,top+62,span,24},t.body,"SSD retirement is checked separately after reboot.",t.muted);
    }
    int bottom=h-80;
    if(bottom-top>=128) {
        snprintf(text,sizeof(text),"Horizontal  -%u / +%u       Vertical  -%u / +%u",a.scroll[0],a.scroll[1],a.scroll[2],a.scroll[3]);
        desk_label_draw(c,(struct desk_rect){x,top+90,span,24},t.body,text,t.accent);
        /* A wrapping 4096 x 4096 field, with distinct coordinates in every cell. */
        for(int y=top+118-a.y%64;y+60<=bottom;y+=64) {
            if(y<top+118)continue;
            for(int pos=x-a.x%128;pos+124<=w-x;pos+=128) {
                if(pos<x)continue;
                int col=((pos-x+a.x)/128)%32,row=((y-top-118+a.y)/64)%64;
                desk_fill(c,(struct desk_rect){pos,y,124,60},(row+col)%2?t.selected:t.track);
                snprintf(text,sizeof(text),"%02d  /  %02d",col,row);
                desk_label_draw(c,(struct desk_rect){pos+14,y+16,104,26},t.body,text,t.text);
            }
        }
    }
    int bw=(span-24)/BUTTONS;
    for(unsigned i=0;i<BUTTONS;i++) {
        struct desk_rect r={x+(int)i*(bw+6),h-72,bw,34};
        int enabled=i==SAVE?1:i==BACK?a.page>0:a.page<COUNT;
        struct desk_button *b=&a.button[i];
        if(memcmp(&b->frame,&r,sizeof(r)) || b->enabled!=enabled)desk_button_configure(b,r,enabled);
        desk_button_centered(b,1);
        desk_button_draw(c,b,labels[i],&t);
    }
    desk_label_draw(c,(struct desk_rect){x,h-34,span,26},t.body,a.status,t.muted);
}
int air62_diagnostics(void) {
    if(!mounts()){desk_log("diagnostics: Home unavailable\n");return 1;}
    if(desk_app_open(&a.win,"Desktop Diagnostics",800,532))return 1;
    a.start=srv_monotonic_us();
    strcpy(a.status,"P pass    F fail    K skip    Left back    S save snapshot");
    desk_log("diagnostics: opened ssd=%d\n",a.ssd);
    int quit=0;
    while(!quit && !a.win.closed && !a.win.failed) {
        uint64_t now=srv_monotonic_us();
        if(now>=a.next)sample(now);
        /* Animate only the redraw task, bounded to ten frames per second. */
        if(a.page==3 && now>=a.redraw && !a.warnings) {
            a.redraw=now+100000;
            a.x=(a.x+4)%4096;
            a.win.dirty=1;
        }
        for(int n=0;n<32;n++) {
            struct desk_packet p;
            int r=desk_app_poll(&a.win,&p);
            if(r<=0)break;
            if(r==2)continue;
            if(p.type==DESK_CLOSE_REQUEST){quit=1;break;}
            event(p);
        }
        if(quit || a.win.closed || a.win.failed)break;
        struct desk_canvas canvas;
        if(desk_app_canvas(&a.win,&canvas)==1) {
            draw(&canvas);
            if(desk_app_present(&a.win)==1) {
                if(!a.frames++)desk_log("diagnostics: first frame\n");
                a.ready=1;
            }
        }
        if(desk_app_wait(&a.win,10)<0)srv_sleep_ticks(1);
    }
    desk_app_close(&a.win);
    desk_log("diagnostics: closed saved=%d\n",a.saved);
    return a.win.failed?1:0;
}
