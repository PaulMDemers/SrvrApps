#include <srvros/desk_battery.h>
#include "app.h"
#include <srvros/desk_log.h>
#include <stdio.h>
#include <string.h>
enum { SYSTEM_SETTINGS=SYSTEM_WIFI_SAVE+1 };
static const struct desk_table_column columns[]={
    {"Process",0,0,1},{"PID",64,1,1},{"Parent",88,1,1},{"Mode",112,0,1},{"Mapped",108,1,1}
};
static int compare(const struct srv_process_info *a,const struct srv_process_info *b,int col) {
    int result=0;
    if(col==0) result=strcmp(a->name,b->name);
    else if(col==3) result=strcmp(a->state,b->state);
    else {
        uint64_t left=col==1?a->pid:col==2?a->parent_pid:a->user_mapped_bytes;
        uint64_t right=col==1?b->pid:col==2?b->parent_pid:b->user_mapped_bytes;
        result=left>right?1:left<right?-1:0;
    }
    if(!result) result=a->pid>b->pid?1:a->pid<b->pid?-1:0;
    return result;
}
static void rows(struct tool *t) {
    int col=t->table.sort_column<0?1:t->table.sort_column;
    for(int i=1;i<t->process_count;i++) {
        struct srv_process_info value=t->processes[i];int j=i;
        while(j>0 && compare(&t->processes[j-1],&value,col)*(t->table.descending?-1:1)>0) {
            t->processes[j]=t->processes[j-1];j--;
        }
        t->processes[j]=value;
    }
    for(int i=0;i<t->process_count;i++) {
        struct srv_process_info *p=&t->processes[i];
        snprintf(t->process_numbers[i][0],24,"%llu",(unsigned long long)p->pid);
        snprintf(t->process_numbers[i][1],24,"%llu",(unsigned long long)p->parent_pid);
        snprintf(t->process_numbers[i][2],24,"%llu KiB",(unsigned long long)(p->user_mapped_bytes/1024));
        t->table_rows[i]=(struct desk_table_row){.id=p->pid,.cells={p->name,t->process_numbers[i][0],t->process_numbers[i][1],p->state,t->process_numbers[i][2]}};
    }
    desk_table_rows(&t->table,t->table_rows,t->process_count);t->window.dirty=1;
}
static void ip_string(char *out,size_t size,uint32_t ip) {
    if(!ip) snprintf(out,size,"Not assigned");
    else snprintf(out,size,"%u.%u.%u.%u",ip>>24,(ip>>16)&255,(ip>>8)&255,ip&255);
}
static int wifi_visible(const struct tool *t) {
    return t->settings_wifi || desk_tabs_selected(&t->system_tabs)==SYSTEM_WIFI;
}
static int wifi_selectable(const struct tool *t) {
    int i=t->wifi_table.body.selected;
    return wifi_visible(t) && t->wifi_valid && (t->wifi.flags&SRV_WIFI_READY) && i>=0 && (unsigned)i<t->wifi.count &&
        (t->wifi.row[i].flags&SRV_WIFI_ROW_SELECTABLE);
}
/* Earlier SDKs have no in-progress scan state. */
#ifndef SRV_WIFI_SCANNING
#define SRV_WIFI_SCANNING 0u
#endif
#ifndef SRV_WIFI_PERSONAL
#define SRV_WIFI_PERSONAL 0u
#define SRV_WIFI_ROW_PROVISIONED 0u
#endif
#ifndef SRV_WIFI_PROFILES
#define SRV_WIFI_PROFILES 0u
#define SRV_WIFI_STORAGE_ERROR 0u
#define SRV_WIFI_REFRESH_PENDING 0u
#define SRV_WIFI_ROW_SAVED 0u
#define SRV_WIFI_ROW_OFFLINE 0u
#endif
static int wifi_control(const struct tool *t) {
    return wifi_visible(t) && t->wifi_valid && (t->wifi.flags&SRV_WIFI_CONTROL);
}
static unsigned wifi_connection_state(const struct srv_wifi_snapshot *s) {
    return s->flags&(SRV_WIFI_CONNECTING|SRV_WIFI_CONNECTED|SRV_WIFI_DISCONNECTING|SRV_WIFI_FAILED|SRV_WIFI_CLOSED|SRV_WIFI_DISCONNECTED);
}
static int wifi_can_connect(const struct tool *t) {
    unsigned state=wifi_connection_state(&t->wifi);
    return wifi_control(t) && !(t->wifi.flags&SRV_WIFI_REFRESH_PENDING) && wifi_selectable(t) && (!state || state==SRV_WIFI_DISCONNECTED);
}
static int wifi_can_disconnect(const struct tool *t) {
    return wifi_control(t) && wifi_connection_state(&t->wifi)==SRV_WIFI_CONNECTED;
}
void tool_wifi_refresh(struct tool *t) {
    struct srv_wifi_snapshot n={0};
    int previous_valid=t->wifi_valid;
    uint64_t owner=t->wifi.owner,generation=t->wifi.generation;
    long result=srv_wifi_snapshot(owner,&n);
    if(result==SRV_WIFI_STALE && owner)result=srv_wifi_snapshot(0,&n);
    unsigned state=wifi_connection_state(&n);
    int control=(n.flags&SRV_WIFI_CONTROL)!=0;
    int valid=result==SRV_WIFI_OK && n.version==SRV_WIFI_VERSION && n.size==sizeof n &&
        n.count<=SRV_WIFI_ROWS && n.adapter_count<=SRV_WIFI_ADAPTERS &&
        !(n.flags&~(SRV_WIFI_READY|SRV_WIFI_CONTROL|SRV_WIFI_SCANNING|SRV_WIFI_PERSONAL|SRV_WIFI_PROFILES|SRV_WIFI_STORAGE_ERROR|SRV_WIFI_REFRESH_PENDING|state)) &&
        (!(n.flags&SRV_WIFI_SCANNING) || (n.flags==SRV_WIFI_SCANNING && n.owner && n.adapter_count &&
            !n.generation && !n.count && n.selected==SRV_WIFI_NONE)) &&
        (!state || (control && !(state&(state-1)))) &&
        (!(n.flags&SRV_WIFI_PERSONAL) || (control && (n.count || (n.flags&SRV_WIFI_PROFILES)))) &&
        (!(n.flags&SRV_WIFI_PROFILES) || (n.flags&SRV_WIFI_PERSONAL)) &&
        (!(n.flags&(SRV_WIFI_STORAGE_ERROR|SRV_WIFI_REFRESH_PENDING)) || (n.flags&SRV_WIFI_PROFILES)) &&
        (!control || ((n.count==1 || (n.flags&SRV_WIFI_PERSONAL)) && n.owner && n.generation)) &&
        (!n.count || (n.owner && n.generation && (n.flags&SRV_WIFI_READY))) &&
        (n.selected==SRV_WIFI_NONE || n.selected<n.count);
    if(valid)for(unsigned i=0;i<n.count;i++){
        unsigned allowed=63u|((n.flags&SRV_WIFI_PERSONAL)?SRV_WIFI_ROW_PROVISIONED:0u)|
            ((n.flags&SRV_WIFI_PROFILES)?SRV_WIFI_ROW_SAVED|SRV_WIFI_ROW_OFFLINE:0u);
        int offline=(n.row[i].flags&SRV_WIFI_ROW_OFFLINE)!=0;
        if((n.row[i].flags&~allowed) || n.row[i].index!=i ||
           (offline?(!(n.row[i].flags&SRV_WIFI_ROW_SAVED) || (n.row[i].flags&SRV_WIFI_ROW_SELECTABLE) ||
                     n.row[i].channel || n.row[i].observations):(!n.row[i].channel || n.row[i].channel>196)) ||
           !memchr(n.row[i].name,0,sizeof n.row[i].name) ||
           ((n.row[i].flags&SRV_WIFI_ROW_SELECTABLE) && (n.row[i].flags&(SRV_WIFI_ROW_HIDDEN|SRV_WIFI_ROW_CONFLICT))))valid=0;
    }
    unsigned prior=t->wifi.flags;
    t->wifi_valid=valid;t->wifi=valid?n:(struct srv_wifi_snapshot){.selected=SRV_WIFI_NONE};
    t->wifi.adapter[sizeof t->wifi.adapter-1]=0;
    if(owner!=t->wifi.owner || generation!=t->wifi.generation || !valid){
        desk_list_select(&t->wifi_table.body,-1);t->wifi_notice[0]=0;
        if(owner==t->wifi.owner && (prior&SRV_WIFI_CONNECTING) &&
           (t->wifi.flags&SRV_WIFI_PERSONAL) && (t->wifi.flags&SRV_WIFI_DISCONNECTED))
            snprintf(t->wifi_notice,sizeof t->wifi_notice,"Could not connect. Check the password and try again.");
    }
#ifdef SRV_WIFI_JOIN_PSK
    if(t->wifi_join.select.owner && (!wifi_can_connect(t) || !(t->wifi.flags&SRV_WIFI_PERSONAL) ||
       t->wifi_join.select.index!=(unsigned)t->wifi_table.body.selected))tool_wifi_cancel(t);
#endif
    for(unsigned i=0;i<t->wifi.count;i++){
        const struct srv_wifi_row *r=&t->wifi.row[i];
        if(r->flags&SRV_WIFI_ROW_OFFLINE)t->wifi_values[i][0][0]=0;
#ifdef SRV_WIFI_LINK_RECENT
        else if(r->scan_dbm<0 && r->scan_dbm>=-127)
            snprintf(t->wifi_values[i][0],40,"%u / %d",r->channel,(int)r->scan_dbm);
#endif
        else snprintf(t->wifi_values[i][0],40,"%u",r->channel);
        snprintf(t->wifi_values[i][1],40,"%s",r->flags&SRV_WIFI_ROW_SAVED?"Saved":r->flags&SRV_WIFI_ROW_PRIVACY?"Protected":"Open");
        unsigned row_state=(!(n.flags&SRV_WIFI_PERSONAL) || n.selected==i)?state:0;
        snprintf(t->wifi_values[i][2],40,"%s",r->flags&SRV_WIFI_ROW_OFFLINE?"Out of range":row_state==SRV_WIFI_CONNECTED?"Connected":
            row_state==SRV_WIFI_CONNECTING?"Connecting":row_state==SRV_WIFI_DISCONNECTING?"Disconnecting":
            row_state==SRV_WIFI_FAILED?"Connection failed":row_state==SRV_WIFI_CLOSED || row_state==SRV_WIFI_DISCONNECTED?"Disconnected":r->flags&SRV_WIFI_ROW_CONFLICT?"Conflicting data":
            r->flags&SRV_WIFI_ROW_HIDDEN?"Name hidden":t->wifi.selected==i?"Selected":"Available");
        t->wifi_rows[i]=(struct desk_table_row){.id=i+1,.cells={r->flags&SRV_WIFI_ROW_HIDDEN?"Hidden network":r->name,t->wifi_values[i][0],t->wifi_values[i][1],t->wifi_values[i][2]}};
    }
    if(previous_valid!=valid || owner!=t->wifi.owner || generation!=t->wifi.generation)
        desk_log("desktools: wifi-refresh valid=%d adapters=%u ready=%u rows=%u\n",valid,t->wifi.adapter_count,(t->wifi.flags&SRV_WIFI_READY)!=0,t->wifi.count);
    desk_table_rows(&t->wifi_table,t->wifi_rows,t->wifi.count);
    tool_wifi_layout(t);t->window.dirty=1;
}
/* Device polling can delay timer ticks. Use elapsed time so an idle
 * window sees the first result without a pointer event or a manual refresh. */
void tool_wifi_tick(struct tool *t,uint64_t now) {
    if(now<t->wifi_next_us)return;
    tool_wifi_refresh(t);
    unsigned state=wifi_connection_state(&t->wifi);
    int pending=(t->wifi.flags&(SRV_WIFI_SCANNING|SRV_WIFI_REFRESH_PENDING)) || state==SRV_WIFI_CONNECTING ||
        state==SRV_WIFI_DISCONNECTING;
    t->wifi_next_us=now+(pending?250000:1000000);
}
static const char *network_state(const struct tool *t) {
    if(!t->network_valid) return "Network information unavailable";
    if(!t->network.initialized) return "No supported network adapter";
    if((t->network.link_flags&SRV_NET_LINK_KNOWN) && !(t->network.link_flags&SRV_NET_LINK_UP)) return "Network link disconnected";
    if(!t->network.worker_started) return "Network worker is stopped";
    return t->network.local_ip?"IPv4 address configured":"Waiting for an IPv4 address";
}
static void network_refresh(struct tool *t,int force) {
    int previous_valid=t->network_valid;
    uint64_t previous_link=t->network.link_flags,previous_speed=t->network.link_speed_mbps;
    struct srv_net_status_info n={0};
    t->network_valid=srv_net_status_info(&n)==0 && n.abi_version==SRV_NET_ABI_VERSION && n.struct_size>=sizeof(n);
    t->network=t->network_valid?n:(struct srv_net_status_info){0};
    static const char *labels[]={"IPv4 address","Router","DNS server","Hardware address","Address source",
        "Received frames","Sent frames","TCP connections","TCP listeners","UDP sockets","Pending connections","TCP table drops","Link","Link speed","Duplex"};
    unsigned count=sizeof(labels)/sizeof(*labels);
    for(unsigned i=0;i<count;i++) {
        snprintf(t->network_values[i],sizeof(t->network_values[i]),"—");
        t->network_rows[i]=(struct desk_table_row){.id=i+1,.cells={labels[i],t->network_values[i]}};
    }
    if(t->network_valid && n.initialized) {
        ip_string(t->network_values[0],80,n.local_ip);ip_string(t->network_values[1],80,n.router_ip);ip_string(t->network_values[2],80,n.dns_ip);
        snprintf(t->network_values[3],80,"%02x:%02x:%02x:%02x:%02x:%02x",n.local_mac[0],n.local_mac[1],n.local_mac[2],n.local_mac[3],n.local_mac[4],n.local_mac[5]);
        snprintf(t->network_values[4],80,"%s",n.dhcp_configured?"DHCP":n.local_ip?"Static / default":"Not configured");
        uint64_t numbers[]={n.rx_frames,n.tx_frames,n.tcp_connection_count,n.listener_count,n.udp_socket_count,n.pending_count,n.tcp_table_full_drops};
        for(unsigned i=0;i<7;i++) snprintf(t->network_values[i+5],80,"%llu",(unsigned long long)numbers[i]);
        int known=(n.link_flags&SRV_NET_LINK_KNOWN)!=0,up=(n.link_flags&SRV_NET_LINK_UP)!=0;
        snprintf(t->network_values[12],80,"%s",known?(up?"Connected":"Disconnected"):"Not available");
        if(known && up && n.link_speed_mbps) snprintf(t->network_values[13],80,"%llu Mb/s",(unsigned long long)n.link_speed_mbps);
        snprintf(t->network_values[14],80,"%s",known && up && (n.link_flags&SRV_NET_LINK_DUPLEX_KNOWN)?(n.link_flags&SRV_NET_LINK_FULL_DUPLEX?"Full duplex":"Half duplex"):"—");
    }
    if(t->network_valid) {
        for(unsigned i=0;i<n.adapter_count && i<SRV_NET_ADAPTER_MAX;i++) {
            struct srv_net_adapter_info *a=&n.adapters[i];a->driver[sizeof(a->driver)-1]=0;
            const char *fields[]={"role","driver","MAC","link"};
            unsigned base=count;
            for(unsigned j=0;j<4;j++) {
                char *label=t->network_labels[i*4+j];
                snprintf(label,32,"Adapter %u %s",a->id,fields[j]);
                t->network_rows[count]=(struct desk_table_row){.id=100+i*4+j,.cells={label,t->network_values[count]}};
                count++;
            }
            snprintf(t->network_values[base],80,"%s",a->flags&SRV_NET_ADAPTER_ACTIVE?"Active · net0":"Inactive · no IP configuration");
            snprintf(t->network_values[base+1],80,"%s",a->driver);
            snprintf(t->network_values[base+2],80,"%02x:%02x:%02x:%02x:%02x:%02x",a->mac[0],a->mac[1],a->mac[2],a->mac[3],a->mac[4],a->mac[5]);
            const char *state=!(a->link_flags&SRV_NET_LINK_KNOWN)?"Unknown":a->link_flags&SRV_NET_LINK_UP?"Connected":"Disconnected";
            if((a->link_flags&SRV_NET_LINK_UP) && a->link_speed_mbps)
                snprintf(t->network_values[base+3],80,"%s · %llu Mb/s",state,(unsigned long long)a->link_speed_mbps);
            else snprintf(t->network_values[base+3],80,"%s",state);
        }
    }
    desk_table_rows(&t->network_table,t->network_rows,count);
    if(force || previous_valid!=t->network_valid || previous_link!=t->network.link_flags || previous_speed!=t->network.link_speed_mbps) desk_log("desktools: network-refresh valid=%d initialized=%llu ip=%u rx=%llu tx=%llu paused=%d link=%llu speed=%llu monotonic_us=%llu\n",t->network_valid,
        (unsigned long long)t->network.initialized,t->network.local_ip,(unsigned long long)t->network.rx_frames,(unsigned long long)t->network.tx_frames,t->system_paused,(unsigned long long)t->network.link_flags,(unsigned long long)t->network.link_speed_mbps,(unsigned long long)srv_monotonic_us());
}
static const char *device_name(const struct srv_device_info *d) {
    if(d->bus_kind==SRV_DEVICE_USB) {
        if((d->flags&(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD))==(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD)) return "Keyboard and trackpad";
        if(d->flags&SRV_DEVICE_TRACKPAD) return "Trackpad";
        if(d->flags&SRV_DEVICE_KEYBOARD) return "Keyboard";
        if(d->flags&SRV_DEVICE_POINTER) return "Pointer";
        if(d->flags&SRV_DEVICE_WIFI) return "USB Wi-Fi";
        if(d->flags&SRV_DEVICE_NETWORK) return "USB Ethernet";
        if(d->flags&SRV_DEVICE_STORAGE) return "USB storage";
        if(d->class_code==9) return "USB hub";
        if(d->class_code==3) return "USB input device";
        if(d->class_code==2) return "USB communication";
        if(d->class_code==14) return "USB video";
        if(d->class_code==1) return "USB audio";
        return "USB device";
    }
    if(d->class_code==1) return "Storage controller";
    if(d->class_code==2) return "Network controller";
    if(d->class_code==3) return "Display controller";
    if(d->class_code==4&&d->subclass==3) return "HD audio controller";
    if(d->class_code==4) return "Multimedia controller";
    if(d->class_code==6) return "PCI bridge";
    if(d->class_code==12&&d->subclass==3) return "USB controller";
    if(d->class_code==12&&d->subclass==5) return "SMBus controller";
    return "PCI device";
}
static void devices_refresh(struct tool *t,int force) {
    unsigned count=0;t->devices_valid=1;t->device_pci_count=t->device_usb_count=0;
    for(unsigned kind=SRV_DEVICE_PCI;kind<=SRV_DEVICE_USB;kind++) {
        uint64_t index=0;
        for(unsigned attempts=0;attempts<160;attempts++) {
            struct srv_device_info d;long next=srv_device_list(kind,index,&d);
            if(!next) break;
            if(next<0 || (uint64_t)next<=index || d.version!=SRV_DEVICE_VERSION || d.size!=sizeof(d) || d.bus_kind!=kind || count>=160) {
                t->devices_valid=0;break;
            }
            index=(uint64_t)next;
            char (*values)[64]=t->device_values[count];
            snprintf(values[0],64,"%s",device_name(&d));
            snprintf(values[1],64,"%04x:%04x",d.vendor_id,d.product_id);
            if(kind==SRV_DEVICE_PCI) { snprintf(values[2],64,"%02x:%02x.%u",d.bus,d.device,d.function);t->device_pci_count++; }
            else { snprintf(values[2],64,"USB %u · %u",d.port,d.device);t->device_usb_count++; }
            const char *state="Detected";
            if(kind==SRV_DEVICE_USB) {
                unsigned active=SRV_DEVICE_KEYBOARD|SRV_DEVICE_POINTER|SRV_DEVICE_TRACKPAD|SRV_DEVICE_STORAGE|SRV_DEVICE_HUB|SRV_DEVICE_NETWORK|SRV_DEVICE_WIFI;
                state=(d.flags&SRV_DEVICE_FAILED)?"Device error":(d.flags&active)?"Driver active":
                    (d.flags&SRV_DEVICE_CONFIGURED)?"Configured":"No active driver";
            }
            snprintf(values[3],64,"%s",state);
            t->device_rows[count]=(struct desk_table_row){.id=((uint64_t)kind<<32)|((uint64_t)d.index+1),.cells={values[0],values[1],values[2],values[3]}};
            count++;
        }
    }
    t->device_count=count;desk_table_rows(&t->device_table,t->device_rows,count);
    if(force) desk_log("desktools: devices-refresh valid=%d pci=%u usb=%u\n",t->devices_valid,t->device_pci_count,t->device_usb_count);
}
static void sensor_temperature(char *out,int32_t mc) {
    int64_t value=mc;snprintf(out,64,"%s%lld.%01lld °C",value<0?"-":"",(long long)((value<0?-value:value)/1000),(long long)((value<0?-value:value)%1000/100));
}
static void sensors_refresh(struct tool *t,int force) {
    struct srv_thermal_status s={0};long now=srv_monotonic_us();
    t->thermal_valid=srv_thermal_status(&s)==0 && s.version==SRV_THERMAL_VERSION && s.state<=SRV_THERMAL_ACTIVE;
    t->thermal=s;t->thermal_fresh=t->thermal_valid && s.state==SRV_THERMAL_ACTIVE && s.samples && now>=0 && (uint64_t)now>=s.sampled_us && (uint64_t)now-s.sampled_us<=3000000;
    static const char *names[]={"CPU core (boot CPU)","CPU package","Temperature reference","Thermal limit active","Critical temperature","CPU sample age","Battery and AC","Fan speed","Fan sample age"};
    for(unsigned i=0;i<9;i++) { snprintf(t->sensor_values[i],64,"Not available");t->sensor_rows[i]=(struct desk_table_row){.id=i+1,.cells={names[i],t->sensor_values[i]}}; }
    if(t->thermal_fresh) {
        if(s.flags&SRV_THERMAL_CORE_VALID) sensor_temperature(t->sensor_values[0],s.core_mc);
        if(s.flags&SRV_THERMAL_PACKAGE_VALID) sensor_temperature(t->sensor_values[1],s.package_mc);
        if(s.flags&SRV_THERMAL_TARGET_VALID) {
            sensor_temperature(t->sensor_values[2],s.target_mc);
            snprintf(t->sensor_values[3],64,"%s",s.flags&SRV_THERMAL_THROTTLING?"Yes":"No");
            snprintf(t->sensor_values[4],64,"%s",s.flags&SRV_THERMAL_CRITICAL?"Yes":"No");
        }
    }
    if(t->thermal_valid && s.samples && now>=0 && (uint64_t)now>=s.sampled_us)
        snprintf(t->sensor_values[5],64,"%llu ms%s",(unsigned long long)(((uint64_t)now-s.sampled_us)/1000),t->thermal_fresh?"":" · stale");
    struct desk_battery_view battery_view=desk_battery_view(&t->battery);
    snprintf(t->sensor_values[6],64,"%.63s",battery_view.detail);
    struct srv_smc_status fan={0};t->smc_fresh=0;
    if(!srv_smc_status(&fan) && fan.version==SRV_SMC_VERSION && fan.samples && now>=0 && (uint64_t)now>=fan.sampled_us) {
        uint64_t age=(uint64_t)now-fan.sampled_us;
        int fresh=t->smc_fresh=fan.state==SRV_SMC_ACTIVE && (fan.flags&SRV_SMC_FAN_VALID) && age<=3000000;
        snprintf(t->sensor_values[8],64,"%llu ms%s",(unsigned long long)(age/1000),fresh?"":" · stale");
        if(fresh) {
            if(fan.fan_count==2)snprintf(t->sensor_values[7],64,"L %u.%u / R %u.%u RPM",fan.fan_millirpm/1000,(fan.fan_millirpm%1000)/100,fan.fan1_millirpm/1000,(fan.fan1_millirpm%1000)/100);
            else snprintf(t->sensor_values[7],64,"%u.%u RPM",fan.fan_millirpm/1000,(fan.fan_millirpm%1000)/100);
        }
    }
    unsigned count=9;
#ifdef SRV_SMC_AMBIENT_VALID
    if(t->smc_fresh && (fan.flags&SRV_SMC_AMBIENT_VALID)) {
        snprintf(t->sensor_values[9],64,"%u raw",fan.ambient_raw);
        t->sensor_rows[9]=(struct desk_table_row){.id=10,.cells={"Ambient light",t->sensor_values[9]}};
        count++;
    }
#endif
    if(t->role!=DESK_APP_SETTINGS) desk_table_rows(&t->sensor_table,t->sensor_rows,count);
    if(force) desk_log("desktools: sensors-refresh valid=%d fresh=%d state=%u flags=%u samples=%llu fan-state=%u fan-fresh=%d fan-samples=%llu\n",
        t->thermal_valid,t->thermal_fresh,s.state,s.flags,(unsigned long long)s.samples,fan.state,t->smc_fresh,(unsigned long long)fan.samples);
}
/* Settings shares System's freshness checks. Only a new section changes layout. */
int tool_settings_sensors(struct tool *t) {
    if(t->settings_wifi || t->settings_page!=SETTINGS_DEVICES) return 0;
    uint64_t now=srv_ticks();
    if(t->battery_refresh_tick && now-t->battery_refresh_tick<100) return 0;
    t->battery_refresh_tick=now;
    static const unsigned rows[]={0,1,7,6};
    char previous[4][64];
    for(unsigned i=0;i<4;i++) memcpy(previous[i],t->sensor_values[rows[i]],64);
    if(srv_battery_status(&t->battery)) t->battery=(struct srv_battery_status){0};
    sensors_refresh(t,0);
    struct desk_battery_view view=desk_battery_view(&t->battery);
    snprintf(t->sensor_values[6],64,"%s",view.fresh?view.label:"Not available");
    if(!t->device_sensors) {
        if(!t->thermal_fresh && !t->smc_fresh && !view.fresh) return 0;
        t->device_sensors=1;
        t->window.dirty=1;
        desk_log("desktools: settings-sensors cpu=%d fan=%d battery=%d\n",t->thermal_fresh,t->smc_fresh,view.fresh);
        return 1;
    }
    for(unsigned i=0;i<4;i++)
        if(strcmp(previous[i],t->sensor_values[rows[i]])) t->window.dirty=1;
    return 0;
}
static void battery_refresh(struct tool *t,int force) {
    uint64_t now=srv_ticks();if(!force && now-t->battery_refresh_tick<25)return;
    t->battery_refresh_tick=now;
    struct srv_battery_status value={0};struct srv_battery_control control={0};
    if(srv_battery_status(&value))value=(struct srv_battery_status){0};
    if(srv_battery_control(SRV_BATTERY_QUERY,0,&control))control=(struct srv_battery_control){0};
    int changed=value.state!=t->battery.state || value.flags!=t->battery.flags || value.generation!=t->battery.generation ||
        memcmp(&control,&t->battery_control,sizeof(control));
    if(changed && control.available && (control.available!=t->battery_control.available || value.state!=t->battery.state || value.epoch!=t->battery.epoch || (value.generation!=t->battery.generation && value.generation<=2)))
        desk_log("battery-ui: state=%u epoch=%llu generation=%llu pending=%u\n",value.state,(unsigned long long)value.epoch,(unsigned long long)value.generation,control.pending);
    t->battery=value;t->battery_control=control;
    struct desk_battery_view view=desk_battery_view(&value);
    snprintf(t->sensor_values[6],64,"%.63s",view.detail);
    if(changed) { tool_system_layout(t);t->window.dirty=1; }
}
void tool_system_refresh(struct tool *t,int force) {
    battery_refresh(t,force);
    uint64_t now=srv_ticks();if(!force && (t->system_paused || now-t->refresh_tick<100)) return;
    int trace=force || now/1000!=t->refresh_tick/1000;t->refresh_tick=now;
    long index=0;int count=0;struct srv_process_info p;
    while(count<DESK_TABLE_MAX_ROWS && (index=srv_proc_list((uint64_t)index,&p))>0) {
        p.name[sizeof(p.name)-1]=0;p.state[sizeof(p.state)-1]=0;t->processes[count++]=p;
    }
    if(force) desk_log("desktools: system-refresh processes=%d paused=%d\n",count,t->system_paused);
    t->process_count=count;t->system_memory_valid=srv_meminfo(&t->system_memory)==0;rows(t);network_refresh(t,trace);if(desk_tabs_selected(&t->system_tabs)==SYSTEM_WIFI)tool_wifi_refresh(t);devices_refresh(t,force);sensors_refresh(t,force);
    if(desk_tabs_selected(&t->system_tabs)!=SYSTEM_PROCESSES) snprintf(t->status,sizeof(t->status),"%s · %s",t->system_paused?"Paused":"Updates every second","F5 refreshes");
    else if(index<0) tool_status(t,"Process list unavailable. Press Refresh to try again.");
    else snprintf(t->status,sizeof(t->status),"%d processes%s · F6 selects headings · F5 refreshes",count,t->system_paused?" · Paused":"");
}
void tool_wifi_init(struct tool *t) {
    desk_table_init(&t->wifi_table);
    static const struct desk_table_column wifi_columns[]={{"Network",0,0,0},
#ifdef SRV_WIFI_LINK_RECENT
        {"Ch / dBm",96,0,0},
#else
        {"Channel",88,0,0},
#endif
        {"Security",110,0,0},{"State",144,0,0}};
    desk_table_columns(&t->wifi_table,wifi_columns,4);
    desk_ui_add(&t->ui,SYSTEM_WIFI_TABLE,DESK_CONTROL_TABLE,&t->wifi_table,NULL);
    desk_ui_add(&t->ui,SYSTEM_WIFI_SELECT,DESK_CONTROL_BUTTON,&t->buttons[5],"Select network");
    desk_ui_add(&t->ui,SYSTEM_WIFI_ADAPTER,DESK_CONTROL_BUTTON,&t->buttons[6],"Next adapter");
    desk_ui_add(&t->ui,SYSTEM_WIFI_CONNECT,DESK_CONTROL_BUTTON,&t->buttons[7],"Connect");
    desk_ui_add(&t->ui,SYSTEM_WIFI_DISCONNECT,DESK_CONTROL_BUTTON,&t->buttons[8],"Disconnect");
#ifdef SRV_WIFI_JOIN_SAVE
    desk_ui_add(&t->ui,SYSTEM_WIFI_RESCAN,DESK_CONTROL_BUTTON,&t->buttons[9],"Rescan");
    desk_ui_add(&t->ui,SYSTEM_WIFI_FORGET,DESK_CONTROL_BUTTON,&t->buttons[10],"Forget");
    desk_ui_add(&t->ui,SYSTEM_WIFI_SAVE,DESK_CONTROL_BUTTON,&t->buttons[11],"Save & join");
#endif
    if(t->settings_wifi) {
        tool_wifi_refresh(t);
        desk_log("desktools: settings-page=wifi\n");
    }
}
void tool_wifi_layout(struct tool *t) {
    int w=t->window.width,h=t->window.height;
    int wifi=wifi_visible(t);
    int top=t->settings_wifi?88:h<320?94:132;
    int footer=h<320?108:118;
    desk_table_configure(&t->wifi_table,wifi?(struct desk_rect){16,top,w-32,h>top+footer?h-top-footer:0}:(struct desk_rect){0},wifi);
    int controlled=wifi_control(t);
    int offer_save=0;
#ifdef SRV_WIFI_JOIN_SAVE
    int managed=controlled && (t->wifi.flags&SRV_WIFI_PROFILES);
    int entering=managed && t->wifi_join.select.owner;
    unsigned state=wifi_connection_state(&t->wifi);
    int idle=managed && !(t->wifi.flags&SRV_WIFI_REFRESH_PENDING) &&
        (!state || state==SRV_WIFI_DISCONNECTED) && !entering;
    unsigned row=(unsigned)t->wifi_table.body.selected;
    int saved=row<t->wifi.count && (t->wifi.row[row].flags&SRV_WIFI_ROW_SAVED);
    int second=w<444 || t->wifi.adapter_count>1;
    int x=second?16:244,y=second?h-70:h-104;
    desk_button_configure(&t->buttons[9],managed && !entering?(struct desk_rect){x,y,88,28}:(struct desk_rect){0},idle);
    desk_button_configure(&t->buttons[10],managed && !entering?(struct desk_rect){x+96,y,88,28}:(struct desk_rect){0},idle && saved);
    offer_save=entering || (idle && !saved && wifi_can_connect(t));
    desk_button_configure(&t->buttons[11],offer_save?(struct desk_rect){124,h-104,112,28}:(struct desk_rect){0},
        offer_save && (!entering || (t->wifi_join.length>=8 && !t->wifi_overflow)));
#endif
    int select_w=w<372?(w-40)/2:164;
    int adapter=wifi && (!(t->wifi.flags&SRV_WIFI_PROFILES) || t->wifi.adapter_count>1);
    int adapter_x=controlled?(w<384?16:244):24+select_w;
    int adapter_y=controlled && w<384?h-70:h-104;
    if(controlled && w<384 && (t->wifi.flags&SRV_WIFI_PROFILES)) adapter_x=208;
    int adapter_w=w-16-adapter_x;
    for(unsigned i=0;i<t->ui.count;i++) {
        if(t->ui.controls[i].id==SYSTEM_WIFI_SELECT)t->ui.controls[i].label=w<340?"Select":"Select network";
        if(t->ui.controls[i].id==SYSTEM_WIFI_ADAPTER)t->ui.controls[i].label=adapter_w<116?"Next":"Next adapter";
    }
    if(adapter_w>164)adapter_w=164;
    desk_button_configure(&t->buttons[5],wifi && !controlled?(struct desk_rect){16,h-104,select_w,28}:(struct desk_rect){0},!controlled && wifi_selectable(t));
    desk_button_configure(&t->buttons[6],adapter?(struct desk_rect){adapter_x,adapter_y,adapter_w,28}:(struct desk_rect){0},wifi && t->wifi_valid && t->wifi.adapter_count>1);
    desk_button_configure(&t->buttons[7],controlled?(struct desk_rect){16,h-104,100,28}:(struct desk_rect){0},wifi_can_connect(t));
    desk_button_configure(&t->buttons[8],controlled && !offer_save?(struct desk_rect){124,h-104,112,28}:(struct desk_rect){0},wifi_can_disconnect(t));
}
void tool_wifi_cancel(struct tool *t) {
#ifdef SRV_WIFI_JOIN_PSK
    int active=t->wifi_join.select.owner!=0;
    if(active)t->window.dirty=1;
    t->wifi_overflow=t->wifi_save=0;
    volatile uint8_t *p=(volatile uint8_t *)&t->wifi_join;
    for(unsigned i=0;i<sizeof t->wifi_join;i++)p[i]=0;
    if(active)tool_wifi_layout(t);
#else
    (void)t;
#endif
}

#ifdef SRV_WIFI_JOIN_PSK
static void wifi_submit(struct tool *t,int remember) {
    struct srv_wifi_join *j=&t->wifi_join;
    if(!wifi_can_connect(t) || j->select.index!=(unsigned)t->wifi_table.body.selected ||
       t->wifi.owner!=j->select.owner || t->wifi.generation!=j->select.generation) {
        tool_wifi_cancel(t);
        return;
    }
    if(j->length<8 || t->wifi_overflow)return;
    long result;
#ifdef SRV_WIFI_JOIN_SAVE
    if(remember)result=srv_wifi_join_save(j);
    else
#else
    (void)remember;
#endif
    result=srv_wifi_join(j);
    if(t->wifi.flags&SRV_WIFI_PROFILES)
        desk_log("wifi-profile-command: action=%s result=%ld generation=%llu\n",
            remember?"save":"once",result,(unsigned long long)j->select.generation);
    tool_wifi_cancel(t);
    tool_wifi_refresh(t);
    if(result!=SRV_WIFI_OK)snprintf(t->wifi_notice,sizeof t->wifi_notice,"Select the network and try again.");
}
#endif

int tool_wifi_key(struct tool *t,const struct srv_key_event *k) {
#ifdef SRV_WIFI_JOIN_PSK
    struct srv_wifi_join *j=&t->wifi_join;
    if(!j->select.owner)return 0;
    if((k->flags&SRV_KEY_CANCEL) || !wifi_can_connect(t))tool_wifi_cancel(t);
    else if((k->flags&SRV_KEY_DOWN_EVENT) && !(k->modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META))) {
        if(k->usage==SRV_KEY_ESCAPE)tool_wifi_cancel(t);
        else if(k->usage==SRV_KEY_ENTER)wifi_submit(t,t->wifi_save);
        else if(k->usage==SRV_KEY_BACKSPACE) {
            if(t->wifi_overflow)t->wifi_overflow=0;
            else if(j->length)j->pass[--j->length]=0;
        } else if(k->codepoint>=32 && k->codepoint<=126) {
            if(j->length==sizeof j->pass)t->wifi_overflow=1;
            else j->pass[j->length++]=(uint8_t)k->codepoint;
        }
        tool_wifi_layout(t);
        t->window.dirty=1;
    }
    return 1;
#else
    (void)t;(void)k;return 0;
#endif
}

void tool_wifi_action(struct tool *t,struct desk_action a) {
#ifdef SRV_WIFI_JOIN_SAVE
    if((t->wifi.flags&SRV_WIFI_PROFILES) && wifi_visible(t) && (a.flags&DESK_WIDGET_ACTIVATED)) {
        if(a.id==SYSTEM_WIFI_RESCAN || a.id==SYSTEM_WIFI_FORGET) {
            int forget=a.id==SYSTEM_WIFI_FORGET;
            struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=t->wifi.owner,.generation=t->wifi.generation,
                .index=forget?(unsigned)t->wifi_table.body.selected:SRV_WIFI_NONE};
            tool_wifi_cancel(t);
            long result=forget?srv_wifi_forget(&r):srv_wifi_rescan(&r);
            desk_log("wifi-profile-command: action=%s result=%ld generation=%llu\n",
                forget?"forget":"rescan",result,(unsigned long long)r.generation);
            tool_wifi_refresh(t);
            if(result!=SRV_WIFI_OK)snprintf(t->wifi_notice,sizeof t->wifi_notice,"Network list changed. Try again.");
            return;
        }
    }
#endif
    if(a.id!=SYSTEM_WIFI_CONNECT && a.id!=SYSTEM_WIFI_SAVE && (a.flags&(DESK_WIDGET_CHANGED|DESK_WIDGET_ACTIVATED)))
        tool_wifi_cancel(t);
    if(a.id==SYSTEM_WIFI_TABLE && (a.flags&DESK_WIDGET_CHANGED)) { tool_wifi_layout(t);t->window.dirty=1; }
    if(!(a.flags&DESK_WIDGET_ACTIVATED)) return;
    if(a.id==SYSTEM_WIFI_ADAPTER && wifi_visible(t)) { desk_list_select(&t->wifi_table.body,-1);t->wifi.generation=0;t->wifi.owner=t->wifi.next_owner;tool_wifi_refresh(t); }
    if(a.id==SYSTEM_WIFI_SELECT && !wifi_control(t) && wifi_selectable(t)) {
        unsigned index=(unsigned)t->wifi_table.body.selected;
        struct srv_wifi_select request={.version=SRV_WIFI_VERSION,.size=sizeof request,.owner=t->wifi.owner,.generation=t->wifi.generation,.index=t->wifi.row[index].index};
        long result=srv_wifi_select(&request);
        desk_log("wifi-ui-choice: result=%ld owner=%llu generation=%llu index=%u identifiers_logged=0\n",result,(unsigned long long)request.owner,(unsigned long long)request.generation,request.index);
        tool_wifi_refresh(t);
        snprintf(t->wifi_notice,sizeof t->wifi_notice,"%s",result==SRV_WIFI_OK?"Network selected. Wi-Fi connection is not available yet.":result==SRV_WIFI_STALE?"The network list changed. Select a network again.":"This network is unavailable. Refresh the list and try again.");
    }
    int save=a.id==SYSTEM_WIFI_SAVE && (t->wifi.flags&SRV_WIFI_PROFILES) && t->buttons[11].enabled;
    int connect=a.id==SYSTEM_WIFI_CONNECT || save;
    if((connect && wifi_can_connect(t)) ||
       (a.id==SYSTEM_WIFI_DISCONNECT && wifi_can_disconnect(t))) {
        struct srv_wifi_select request={.version=SRV_WIFI_VERSION,.size=sizeof request,
            .owner=t->wifi.owner,.generation=t->wifi.generation,
            .index=connect?t->wifi.row[t->wifi_table.body.selected].index:SRV_WIFI_NONE};
#ifdef SRV_WIFI_JOIN_PSK
        if(connect && (t->wifi.flags&SRV_WIFI_PERSONAL) && !(t->wifi.row[request.index].flags&(SRV_WIFI_ROW_PROVISIONED|SRV_WIFI_ROW_SAVED))) {
            if(t->wifi_join.select.owner)wifi_submit(t,save || t->wifi_save);
            else {
                t->wifi_save=save;
                t->wifi_join.select=request;
                tool_wifi_layout(t);
                t->wifi_notice[0]=0;
                t->window.dirty=1;
            }
            return;
        }
#endif
        long result=connect?srv_wifi_connect(&request):srv_wifi_disconnect(&request);
        desk_log("wifi-ui-command: role=%s action=%s result=%ld generation=%llu\n",
            t->settings_wifi?"settings":"system",connect?"connect":"disconnect",result,(unsigned long long)request.generation);
        desk_log("wifi-ui-control: action=%s result=%ld generation=%llu\n",
            connect?"connect":"disconnect",result,(unsigned long long)request.generation);
        tool_wifi_refresh(t);
        snprintf(t->wifi_notice,sizeof t->wifi_notice,"%s",result==SRV_WIFI_OK?"":
            result==SRV_WIFI_BUSY?"A Wi-Fi request is already pending.":
            result==SRV_WIFI_STALE?"The adapter changed. Select a network again.":"The adapter refused the request.");
    }
}
void tool_wifi_draw(struct tool *t,struct desk_canvas *c) {
    struct desk_theme resolved=desk_app_theme(&t->window);const struct desk_theme *theme=&resolved;
    if(t->settings_wifi)
        desk_label_draw(c,(struct desk_rect){16,16,c->width-32,30},theme->heading,"Wi-Fi",theme->text);
    char state[160];
    unsigned connection=wifi_connection_state(&t->wifi);
    int scanning=t->wifi_valid && (t->wifi.flags&SRV_WIFI_SCANNING);
    if(t->settings_wifi && connection==SRV_WIFI_CONNECTED)t->wifi_connected_draws++;
    if(!t->wifi_valid)snprintf(state,sizeof state,"Wi-Fi information unavailable");
    else if(scanning) {
        unsigned frame=(unsigned)(t->wifi_next_us/250000)%3;
        snprintf(state,sizeof state,"%s · Scanning for networks%s",t->wifi.adapter,&"..."[frame]);
        t->wifi_scan_draws++;
    }
    else if(!t->wifi.owner)snprintf(state,sizeof state,"No Wi-Fi discovery results available");
    else if(!(t->wifi.flags&SRV_WIFI_READY))snprintf(state,sizeof state,"Wi-Fi discovery results expired");
    else {
        char number[48]="";
        if(t->wifi.adapter_count>1)
            snprintf(number,sizeof number," · Adapter %llu",(unsigned long long)t->wifi.owner);
        const char *status=connection==SRV_WIFI_CONNECTED?" · Connected":"";
#ifdef SRV_WIFI_LINK_RECENT
        if(connection==SRV_WIFI_CONNECTED && t->wifi.selected<t->wifi.count) {
            unsigned link=t->wifi.row[t->wifi.selected].link;
            if(link==SRV_WIFI_LINK_QUIET)status=" · Checking link…";
            if(link==SRV_WIFI_LINK_RECENT)status=" · Link active";
        }
#endif
        snprintf(state,sizeof state,"%s%s · %u network%s%s",t->wifi.adapter,number,
            t->wifi.count,t->wifi.count==1?"":"s",status);
    }
    int second=((t->wifi.flags&SRV_WIFI_PROFILES) && (c->width<444 || t->wifi.adapter_count>1)) ||
        (wifi_control(t) && c->width<384);
    if(second && !t->settings_wifi && t->wifi_notice[0])snprintf(state,sizeof(state),"%s",t->wifi_notice);
    desk_label_ellipsis(c,(struct desk_rect){16,t->settings_wifi?54:c->height<320?66:98,c->width-32,26},theme->body,state,theme->text);
#ifdef SRV_WIFI_JOIN_PSK
    if(t->wifi_join.select.owner) {
        char mask[64]={0};
        memset(mask,'*',t->wifi_join.length);
        snprintf(state,sizeof state,"Password  %s_",mask);
        desk_label_draw(c,(struct desk_rect){16,c->height-68,c->width-32,24},theme->body,state,theme->text);
        desk_label_draw(c,(struct desk_rect){16,c->height-40,c->width-32,24},theme->body,
            t->wifi_overflow?"63 characters maximum. Backspace to correct.":
            t->wifi_save?"Enter saves and joins. Esc cancels.":
            t->wifi_join.length<8?"8 to 63 characters   Esc cancels":
            (t->wifi.flags&SRV_WIFI_PROFILES)?"Enter joins once. Save & join reconnects automatically.":"Enter to connect   Esc cancels",theme->muted);
        return;
    }
#endif
    const char *hint=(t->wifi.flags&SRV_WIFI_STORAGE_ERROR)?"Could not update saved networks. Check workspace or storage limit.":
        (t->wifi.flags&SRV_WIFI_REFRESH_PENDING)?"Updating networks…":scanning?"Networks will appear here automatically.":
        connection==SRV_WIFI_CLOSED?"Connection closed for this session.":
#ifdef SRV_WIFI_LINK_RECENT
        connection==SRV_WIFI_CONNECTED && t->wifi.selected<t->wifi.count &&
            t->wifi.row[t->wifi.selected].scan_dbm<0?"Signal strength in dBm is from the last scan.":
#endif
        (t->wifi.flags&SRV_WIFI_PROFILES) && t->buttons[11].enabled?"Connect once or save for automatic connections.":
        connection==SRV_WIFI_DISCONNECTED?"Select the network to reconnect.":
        connection==SRV_WIFI_DISCONNECTING?"Finishing network activity.":
        connection?"":wifi_control(t)?"Select a network to connect.":"Refresh updates saved discovery results.";
    if(second && !t->settings_wifi) return; /* The System status line owns the final row. */
    int offset=second?36:64;
    desk_label_draw(c,(struct desk_rect){16,c->height-offset,c->width-32,24},theme->body,t->wifi_notice[0]?t->wifi_notice:hint,theme->muted);
}
static void system_tabs(struct tool *t) {
    static const struct desk_tab full[]={{SYSTEM_PROCESSES,"Processes",0},{SYSTEM_NETWORK,"Network",0},
        {SYSTEM_DEVICES,"Devices",0},{SYSTEM_SENSORS,"Sensors",0},{SYSTEM_WIFI,"Wi-Fi",0}};
    static const struct desk_tab compact[]={{SYSTEM_PROCESSES,"PID",0},{SYSTEM_NETWORK,"Net",0},
        {SYSTEM_DEVICES,"HW",0},{SYSTEM_SENSORS,"Env",0},{SYSTEM_WIFI,"WiFi",0}};
    int w=t->window.width,inset=w<340?4:16;
    const struct desk_tab *items=(w-2*inset)/5-16<desk_text_width(&desk_font_16,"Processes")?compact:full;
    if(!t->system_tabs.count || strcmp(t->system_tabs.items[0].label,items[0].label))
        desk_tabs_items(&t->system_tabs,items,5);
    int small=t->window.height<320;
    desk_tabs_configure(&t->system_tabs,(struct desk_rect){inset,small?6:12,w-2*inset,small?26:34},1);
}

void tool_system_init(struct tool *t) {
    desk_tabs_init(&t->system_tabs);
    system_tabs(t);
    tool_wifi_init(t);
    desk_table_init(&t->device_table);
    static const struct desk_table_column device_columns[]={{"Device",0,0,0},{"Vendor:product",132,0,0},{"Location",112,0,0},{"State",160,0,0}};
    desk_table_columns(&t->device_table,device_columns,4);
    desk_ui_add(&t->ui,SYSTEM_DEVICE_TABLE,DESK_CONTROL_TABLE,&t->device_table,NULL);
    desk_table_init(&t->network_table);
    static const struct desk_table_column network_columns[]={{"Property",0,0,0},{"Value",0,0,0}};
    desk_table_columns(&t->network_table,network_columns,2);
    desk_table_init(&t->sensor_table);desk_table_columns(&t->sensor_table,network_columns,2);
    desk_ui_add(&t->ui,SYSTEM_SENSOR_TABLE,DESK_CONTROL_TABLE,&t->sensor_table,NULL);
    desk_ui_add(&t->ui,SYSTEM_TABS,DESK_CONTROL_TABS,&t->system_tabs,NULL);
    desk_ui_add(&t->ui,SYSTEM_NETWORK_TABLE,DESK_CONTROL_TABLE,&t->network_table,NULL);
    desk_table_init(&t->table);desk_table_columns(&t->table,columns,5);desk_table_sort_indicator(&t->table,1,0);
    desk_ui_add(&t->ui,SYSTEM_TABLE,DESK_CONTROL_TABLE,&t->table,NULL);
    desk_ui_add(&t->ui,SYSTEM_REFRESH,DESK_CONTROL_BUTTON,&t->buttons[1],"Refresh");
    desk_ui_add(&t->ui,SYSTEM_PAUSE,DESK_CONTROL_BUTTON,&t->buttons[0],"Pause");
    desk_ui_add(&t->ui,SYSTEM_SETTINGS,DESK_CONTROL_BUTTON,&t->buttons[12],"Settings");
    desk_ui_add(&t->ui,SYSTEM_DIAGNOSTICS,DESK_CONTROL_BUTTON,&t->buttons[2],"Diagnostics");
    desk_ui_add(&t->ui,SYSTEM_BATTERY_START,DESK_CONTROL_BUTTON,&t->buttons[3],"Start monitoring");
    desk_ui_add(&t->ui,SYSTEM_BATTERY_STOP,DESK_CONTROL_BUTTON,&t->buttons[4],"Stop monitoring");
    for(int i=0;i<=12;i++) desk_button_centered(&t->buttons[i],1);
    tool_system_refresh(t,1);desk_log("desktools: system-ready processes=%d total=%llu\n",t->process_count,(unsigned long long)t->system_memory.total_bytes);
}
void tool_system_layout(struct tool *t) {
    int w=t->window.width,h=t->window.height;
    int small=h<320,top=small?94:132;
    int y=small?38:56,height=small?26:32;
    for(unsigned i=0;i<t->ui.count;i++) {
        if(t->ui.controls[i].id==SYSTEM_BATTERY_START)t->ui.controls[i].label=w<360?"Start":"Start monitoring";
        if(t->ui.controls[i].id==SYSTEM_BATTERY_STOP)t->ui.controls[i].label=w<360?"Stop":"Stop monitoring";
    }
    int button=w<480?(w-48)/3:96;
    struct desk_rect hidden={0};
    system_tabs(t);
    desk_button_configure(&t->buttons[1],(struct desk_rect){16,y,button,height},1);
    desk_button_configure(&t->buttons[0],(struct desk_rect){24+button,y,button,height},1);
    desk_button_configure(&t->buttons[2],w>=480?(struct desk_rect){w-248,y,116,height}:hidden,w>=480);
    int settings=w>=480?108:button;
    desk_button_configure(&t->buttons[12],(struct desk_rect){w-16-settings,y,settings,height},1);
    tool_wifi_layout(t);
    int page=desk_tabs_selected(&t->system_tabs),sensors=page==SYSTEM_SENSORS;
    int control_y=h-(small?66:104),control_w=w<372?(w-40)/2:164;
    desk_table_configure(&t->sensor_table,sensors?(struct desk_rect){16,top,w-32,control_y-top-(small?6:14)}:hidden,sensors);
    struct desk_battery_controls control=desk_battery_controls(&t->battery,&t->battery_control);
    desk_button_configure(&t->buttons[3],sensors?(struct desk_rect){16,control_y,control_w,28}:hidden,sensors && control.start);
    desk_button_configure(&t->buttons[4],sensors?(struct desk_rect){24+control_w,control_y,control_w,28}:hidden,sensors && control.stop);
    int footer=small?38:74,process_top=small?108:158;
    desk_table_configure(&t->device_table,page==SYSTEM_DEVICES?(struct desk_rect){16,top,w-32,h-top-footer}:hidden,page==SYSTEM_DEVICES);
    desk_table_configure(&t->table,page==SYSTEM_PROCESSES?(struct desk_rect){16,process_top,w-32,h-process_top-footer}:hidden,page==SYSTEM_PROCESSES);
    desk_table_configure(&t->network_table,page==SYSTEM_NETWORK?(struct desk_rect){16,top,w-32,h-top-38}:hidden,page==SYSTEM_NETWORK);
}
void tool_system_action(struct tool *t,struct desk_action a) {
    if(a.id==SYSTEM_TABLE && (a.flags&DESK_TABLE_SORT)) {
        rows(t);desk_log("desktools: system-sort column=%d descending=%d\n",t->table.sort_column,t->table.descending);
    }
    tool_wifi_action(t,a);
    if(!(a.flags&DESK_WIDGET_ACTIVATED)) return;
    if(a.id==SYSTEM_PROCESSES || a.id==SYSTEM_NETWORK || a.id==SYSTEM_DEVICES || a.id==SYSTEM_SENSORS || a.id==SYSTEM_WIFI) { desk_tabs_select(&t->system_tabs,a.id);a.id=SYSTEM_TABS; }
    if(a.id==SYSTEM_TABS) {
        tool_system_layout(t);desk_ui_layout_changed(&t->ui);tool_system_refresh(t,1);
        desk_log("desktools: system-page=%s\n",desk_tabs_selected(&t->system_tabs)==SYSTEM_WIFI?"wifi":desk_tabs_selected(&t->system_tabs)==SYSTEM_NETWORK?"network":desk_tabs_selected(&t->system_tabs)==SYSTEM_DEVICES?"devices":desk_tabs_selected(&t->system_tabs)==SYSTEM_SENSORS?"sensors":"processes");
    }
    if(a.id==SYSTEM_BATTERY_START || a.id==SYSTEM_BATTERY_STOP) {
        struct desk_battery_controls view=desk_battery_controls(&t->battery,&t->battery_control);
        unsigned op=a.id==SYSTEM_BATTERY_START?SRV_BATTERY_START:SRV_BATTERY_STOP;
        if(!(op==SRV_BATTERY_START?view.start:view.stop))return;
        long result=srv_battery_control(op,t->battery.epoch,&t->battery_control);
        snprintf(t->battery_notice,sizeof(t->battery_notice),"%s",result==SRV_BATTERY_CONTROL_STALE?"Battery state changed. Try again.":
            result==SRV_BATTERY_CONTROL_BUSY?"A battery request is already pending.":result?"Battery request was not accepted.":"");
        tool_system_layout(t);t->window.dirty=1;
        desk_log("battery-ui: request=%u result=%ld serial=%llu epoch=%llu\n",op,result,(unsigned long long)t->battery_control.serial,(unsigned long long)t->battery.epoch);
    }
    if(a.id==SYSTEM_SETTINGS) tool_launch(t,DESK_APP_SETTINGS,"");
    if(a.id==SYSTEM_DIAGNOSTICS) tool_launch(t,DESK_APP_NETWORK,"");
    if(a.id==SYSTEM_REFRESH) tool_system_refresh(t,1);
    if(a.id==SYSTEM_PAUSE) {
        t->system_paused=!t->system_paused;
        for(unsigned i=0;i<t->ui.count;i++) if(t->ui.controls[i].id==SYSTEM_PAUSE) t->ui.controls[i].label=t->system_paused?"Resume":"Pause";
        tool_system_refresh(t,1);desk_log("desktools: system-paused=%d\n",t->system_paused);
    }
}
void tool_system_draw(struct tool *t,struct desk_canvas *c) {
    struct desk_theme resolved=desk_app_theme(&t->window);const struct desk_theme *theme=&resolved;
    int small=c->height<320;
    struct desk_rect summary={16,small?66:98,c->width-32,26};
    if(desk_tabs_selected(&t->system_tabs)==SYSTEM_WIFI) {
        tool_wifi_draw(t,c);return;
    }
    if(desk_tabs_selected(&t->system_tabs)==SYSTEM_NETWORK) {
        desk_label_ellipsis(c,summary,theme->body,network_state(t),theme->text);return;
    }
    if(desk_tabs_selected(&t->system_tabs)==SYSTEM_SENSORS) {
        const char *state=(t->thermal_fresh || t->smc_fresh || desk_battery_view(&t->battery).fresh)?"Sensors · updates every second":t->thermal_valid&&t->thermal.samples?"Sensor readings are stale":"No active sensor provider";
        desk_label_ellipsis(c,summary,theme->body,small && t->battery_notice[0]?t->battery_notice:state,theme->text);
        if(!small)desk_label_ellipsis(c,(struct desk_rect){16,c->height-64,c->width-32,24},theme->body,t->battery_notice[0]?t->battery_notice:desk_battery_controls(&t->battery,&t->battery_control).message,theme->muted);
        return;
    }
    char label[128];
    if(desk_tabs_selected(&t->system_tabs)==SYSTEM_DEVICES) {
        snprintf(label,sizeof(label),"%u PCI functions · %u USB devices%s",t->device_pci_count,t->device_usb_count,t->devices_valid?"":" · incomplete inventory");
        desk_label_ellipsis(c,summary,theme->body,label,theme->text);
        if(!small)desk_label_ellipsis(c,(struct desk_rect){16,c->height-64,c->width-32,24},theme->body,"Detected hardware may still need a driver. Inventory reflects this boot.",theme->muted);
        return;
    }
    if(t->system_memory_valid) {
        struct srv_meminfo *m=&t->system_memory;
        if(c->width<520)snprintf(label,sizeof(label),"%llu of %llu MiB used",
            (unsigned long long)(m->used_bytes/1048576),(unsigned long long)(m->total_bytes/1048576));
        else snprintf(label,sizeof(label),"Memory: %llu MiB used · %llu MiB free · %llu MiB RAM",
            (unsigned long long)(m->used_bytes/1048576),(unsigned long long)(m->free_bytes/1048576),(unsigned long long)(m->total_bytes/1048576));
    } else strcpy(label,"Memory information unavailable");
    desk_label_ellipsis(c,summary,theme->body,label,theme->text);
    struct desk_rect bar={16,small?94:134,c->width-32,8};desk_fill(c,bar,theme->border);
    if(t->system_memory_valid && t->system_memory.total_bytes && t->system_memory.used_bytes<=t->system_memory.total_bytes) {
        bar.w=(int)((uint64_t)bar.w*t->system_memory.used_bytes/t->system_memory.total_bytes);desk_fill(c,bar,theme->accent);
    }
    if(!small)desk_label_ellipsis(c,(struct desk_rect){16,c->height-64,c->width-32,24},theme->body,"Mapped = private user pages; shared surfaces and kernel memory excluded.",theme->muted);
}
