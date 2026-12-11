#include <furi.h>
#include <gui/gui.h>
#include <gui/modules/submenu.h>
#include <gui/view_dispatcher.h>
#include <gui/view.h>
#include <storage/storage.h>
#include <string.h>
#include <stdio.h>

#define RECORD_SIZE 768
#define DB_PATH "/ext/calvin_obd3.bin"
typedef struct { char code[6]; char text[RECORD_SIZE-6]; } Record;
typedef struct { char code[14]; uint8_t mode; uint8_t pos; bool result; uint32_t row; uint16_t page; const char* notice; char text[RECORD_SIZE-6]; } Model;
typedef struct { ViewDispatcher* dispatcher; View* lookup; View* calc; View* pins; View* home; Storage* storage; } App;


#define HISTORY_PATH "/ext/calvin_saved_v1.bin"
#define HISTORY_MAX 100
/* Each slot contains a code and the exact displayed definition. */
typedef struct { uint8_t active; char code[14]; char text[RECORD_SIZE-6]; } SavedFault;
static bool history_read(File* f, unsigned i, SavedFault* r) {
    return storage_file_seek(f,i*sizeof(*r),true) && storage_file_read(f,r,sizeof(*r))==sizeof(*r);
}
static bool history_write(File* f,unsigned i,SavedFault* r) {
    return storage_file_seek(f,i*sizeof(*r),true) && storage_file_write(f,r,sizeof(*r))==sizeof(*r);
}
static void history_save(App* a, Model* m) {
    File* f=storage_file_alloc(a->storage);
    m->notice="Save failed";
    if(storage_file_open(f,HISTORY_PATH,FSAM_READ_WRITE,FSOM_OPEN_ALWAYS)) {
        uint64_t bytes=storage_file_size(f);
        if(bytes%sizeof(SavedFault)==0 && bytes/sizeof(SavedFault)<=HISTORY_MAX) {
            unsigned count=bytes/sizeof(SavedFault), slot=count;
            bool ok=true, duplicate=false;
            SavedFault r;
            for(unsigned i=0;i<count;i++) {
                if(!history_read(f,i,&r)) {ok=false;break;}
                if(!r.active && slot==count) slot=i;
                if(r.active==1 && r.code[13]==0 && r.text[sizeof(r.text)-1]==0 && !strcmp(r.code,m->code) && !strcmp(r.text,m->text)) {duplicate=true;break;}
            }
            if(duplicate) m->notice="Already saved";
            else if(ok && slot<HISTORY_MAX) {
                memset(&r,0,sizeof(r)); r.active=1;
                snprintf(r.code,sizeof(r.code),"%s",m->code);
                snprintf(r.text,sizeof(r.text),"%s",m->text);
                if(history_write(f,slot,&r) && storage_file_sync(f)) m->notice="Fault saved";
            } else if(ok) m->notice="History full";
        }
        storage_file_close(f);
    }
    storage_file_free(f);
}
static void history_load(App* a, Model* m, int direction) {
    File* f=storage_file_alloc(a->storage);
    bool found=false,ok=true;
    if(storage_file_open(f,HISTORY_PATH,FSAM_READ,FSOM_OPEN_EXISTING)) {
        uint64_t bytes=storage_file_size(f);
        if(bytes%sizeof(SavedFault) || bytes/sizeof(SavedFault)>HISTORY_MAX) ok=false;
        else {
            int count=bytes/sizeof(SavedFault);
            int start=m->row==UINT32_MAX?(direction<0?count-1:0):(int)m->row+direction;
            SavedFault r;
            for(int i=start;i>=0 && i<count;i+=direction) {
                if(!history_read(f,i,&r)) {ok=false;break;}
                if(r.active==1 && r.code[13]==0 && r.text[sizeof(r.text)-1]==0) {
                    memcpy(m->code,r.code,sizeof(m->code));
                    memcpy(m->text,r.text,sizeof(m->text));
                    m->row=i; m->page=0; found=true; break;
                }
            }
        }
        storage_file_close(f);
    }
    storage_file_free(f);
    if(!found && m->row==UINT32_MAX) {
        m->code[0]=0; m->page=0;
        strcpy(m->text,ok?"No saved faults.\nHold OK on a lookup\nresult to save it.":"History read error.");
    }
}
static void history_delete(App* a, Model* m) {
    if(m->row==UINT32_MAX) return;
    File* f=storage_file_alloc(a->storage);
    bool ok=false;
    if(storage_file_open(f,HISTORY_PATH,FSAM_READ_WRITE,FSOM_OPEN_EXISTING)) {
        SavedFault r;
        if(history_read(f,m->row,&r) && r.active==1) {
            r.active=0; ok=history_write(f,m->row,&r) && storage_file_sync(f);
        }
        storage_file_close(f);
    }
    storage_file_free(f);
    if(ok) {m->row=UINT32_MAX;history_load(a,m,-1);m->notice="Fault deleted";}
    else m->notice="Delete failed";
}

static bool read_record(File* f, uint32_t row, Record* r) {
    return storage_file_seek(f,row*RECORD_SIZE,true) && storage_file_read(f,r,sizeof(*r))==sizeof(*r) && r->code[5]==0 && r->text[sizeof(r->text)-1]==0;
}
static void find_record(App* a, Model* m, int direction) {
    File* f=storage_file_alloc(a->storage);
    Record r;
    if(!storage_file_open(f,DB_PATH,FSAM_READ,FSOM_OPEN_EXISTING)) {
        strcpy(m->text,"Database missing.\nUpload calvin_obd3.bin\nto SD card root.");
        m->row=UINT32_MAX; m->page=0; storage_file_free(f); return;
    }
    uint64_t bytes=storage_file_size(f);
    uint32_t count=(uint32_t)(bytes/RECORD_SIZE);
    if(!count || bytes%RECORD_SIZE) {
        strcpy(m->text,"Invalid database.\nReinstall data file."); m->row=UINT32_MAX; m->page=0;
    } else if(direction==0) {
        uint32_t lo=0,hi=count;
        bool ok=true;
        while(lo<hi) {
            uint32_t mid=lo+(hi-lo)/2;
            if(!read_record(f,mid,&r)) {ok=false;break;}
            if(strcmp(r.code,m->code)<0) lo=mid+1; else hi=mid;
        }
        m->row=UINT32_MAX; m->page=0;
        if(ok && lo<count && read_record(f,lo,&r) && strcmp(r.code,m->code)==0) {
            m->row=lo; memcpy(m->text,r.text,sizeof(m->text));
        } else strcpy(m->text,ok?"Code not in database.\nCheck vehicle manual.":"Database read error.");
    } else if(m->row!=UINT32_MAX) {
        int64_t next=(int64_t)m->row+direction;
        if(next>=0 && next<count && read_record(f,(uint32_t)next,&r) && strcmp(r.code,m->code)==0) {
            m->row=(uint32_t)next; m->page=0; memcpy(m->text,r.text,sizeof(m->text));
        }
    }
    storage_file_close(f); storage_file_free(f);
}

typedef struct { unsigned id; const char* name; } Param;
static const Param spns[]={{51,"Throttle position"},{84,"Wheel-based speed"},{91,"Accelerator position"},{92,"Engine load"},{94,"Fuel delivery pressure"},{96,"Fuel level"},{97,"Water in fuel"},{98,"Engine oil level"},{100,"Engine oil pressure"},{101,"Crankcase pressure"},{102,"Intake manifold pressure"},{105,"Intake manifold temp"},{108,"Barometric pressure"},{110,"Engine coolant temp"},{111,"Engine coolant level"},{168,"Battery voltage"},{171,"Ambient air temp"},{174,"Fuel temperature"},{175,"Engine oil temp"},{183,"Fuel rate"},{190,"Engine speed"},{245,"Total vehicle distance"},{247,"Engine total hours"},{512,"Driver demand torque"},{513,"Actual engine torque"},{544,"Engine reference torque"},{639,"J1939 network"},{641,"Turbo actuator"},{651,"Cylinder 1 injector"},{652,"Cylinder 2 injector"},{653,"Cylinder 3 injector"},{654,"Cylinder 4 injector"},{655,"Cylinder 5 injector"},{656,"Cylinder 6 injector"},{1109,"Engine protection shutdown"},{1569,"Engine protection derate"},{1761,"DEF tank level"},{3031,"DEF tank temperature"},{3216,"Aftertreatment inlet NOx"},{3226,"Aftertreatment outlet NOx"},{3251,"DPF differential pressure"},{3719,"DPF soot load"},{3720,"DPF ash load"},{4094,"NOx limits exceeded"},{4364,"SCR conversion efficiency"},{5246,"SCR inducement severity"}};
static const Param pids[]={{84,"Road speed"},{91,"Accelerator position"},{92,"Engine load"},{94,"Fuel delivery pressure"},{96,"Fuel level"},{97,"Water in fuel"},{98,"Engine oil level"},{100,"Engine oil pressure"},{101,"Crankcase pressure"},{102,"Boost pressure"},{105,"Intake manifold temp"},{108,"Barometric pressure"},{110,"Engine coolant temp"},{111,"Engine coolant level"},{158,"Switched battery volts"},{168,"Battery voltage"},{171,"Ambient air temp"},{174,"Fuel temperature"},{175,"Engine oil temp"},{183,"Fuel rate"},{190,"Engine speed"},{245,"Total vehicle distance"},{247,"Engine total hours"},{250,"Total fuel used"}};
static const char* fmis[32]={"Above range: severe","Below range: severe","Erratic or incorrect data","Voltage high / short high","Voltage low / short low","Current low / open circuit","Current high / grounded","Mechanical response fault","Frequency or pulse fault","Abnormal update rate","Abnormal rate of change","Failure mode unknown","Bad device or component","Out of calibration","Special instructions","Above range: least severe","Above range: moderate","Below range: least severe","Below range: moderate","Received network data bad","Data drifted high","Data drifted low","Reserved","Reserved","Reserved","Reserved","Reserved","Reserved","Reserved","Reserved","Reserved","Condition exists"};
static const char* param_name(const Param* p,size_t count,unsigned id) {for(size_t i=0;i<count;i++) if(p[i].id==id)return p[i].name;return "Parameter not listed";}
static unsigned digits(const char* p,unsigned n){unsigned v=0;while(n--)v=v*10+(*p++-'0');return v;}
static void append_line(Model* m,const char* text){size_t n=strlen(m->text);if(n && n<sizeof(m->text)-1)m->text[n++]='\n';while(*text && n<sizeof(m->text)-1){unsigned k=0;while(*text && k<19 && n<sizeof(m->text)-1){m->text[n++]=*text++;k++;}if(*text && n<sizeof(m->text)-1)m->text[n++]='\n';}m->text[n]=0;}
static void heavy_find(Model* m){m->text[0]=0;m->page=0;unsigned f;char line[40];if(m->mode==1){unsigned spn=digits(m->code,6);f=digits(m->code+6,2);if(spn>524287 || f>31){append_line(m,"Invalid SPN or FMI");return;}snprintf(line,sizeof(line),"SPN %u FMI %u",spn,f);append_line(m,line);append_line(m,param_name(spns,sizeof(spns)/sizeof(*spns),spn));}else{unsigned mid=digits(m->code,3),id=digits(m->code+4,3);f=digits(m->code+7,2);if(mid<128 || mid>255 || id>511 || f>15){append_line(m,"Invalid MID/PID/SID/FMI");return;}snprintf(line,sizeof(line),"MID %u %s %u",mid,m->code[3]=='P'?"PID":"SID",id);append_line(m,line);if(m->code[3]=='P')append_line(m,param_name(pids,sizeof(pids)/sizeof(*pids),id));else if(mid==128 && id>=1 && id<=6){snprintf(line,sizeof(line),"Cylinder %u injector",id);append_line(m,line);}else append_line(m,"SID: consult module manual");}if(m->mode==2 && f==15)append_line(m,"FMI 15: reserved in legacy J1587");else append_line(m,fmis[f]);append_line(m,"Verify OEM service info");}

static unsigned lines(const char* s) { unsigned n=1; for(;*s;s++) if(*s=='\n') n++; return n; }
static void entry_field(Canvas* c, Model* m, const char* label,
                        unsigned first, unsigned count, unsigned x, unsigned y) {
    canvas_draw_str(c,2,y,label);
    for(unsigned i=0;i<count;i++) {
        char ch[2]={m->code[first+i],0};
        unsigned px=x+i*8;
        canvas_draw_str(c,px,y,ch);
        if(m->pos==first+i) canvas_draw_frame(c,px-1,y-8,8,10);
    }
}
static bool heavy_valid(Model* m) {
    if(m->mode==1) return digits(m->code,6)<=524287 && digits(m->code+6,2)<=31;
    unsigned mid=digits(m->code,3), id=digits(m->code+4,3);
    return mid>=128 && mid<=255 && id<=511 && digits(m->code+7,2)<=15;
}
static void heavy_entry(Canvas* c, Model* m) {
    if(m->mode==1) {
        entry_field(c,m,"SPN",0,6,72,23);
        entry_field(c,m,"FMI",6,2,72,36);
        char preview[24];
        snprintf(preview,sizeof(preview),"%.21s",param_name(spns,sizeof(spns)/sizeof(*spns),digits(m->code,6)));
        canvas_draw_str(c,2,48,preview);
    } else {
        unsigned mid=digits(m->code,3);
        entry_field(c,m,mid==128?"MID Engine":"MID",0,3,80,21);
        canvas_draw_str(c,2,32,"Type (PID/SID)");
        canvas_draw_str(c,80,32,m->code[3]=='P'?"PID":"SID");
        if(m->pos==3) canvas_draw_frame(c,78,24,24,10);
        entry_field(c,m,m->code[3]=='P'?"PID number":"SID number",4,3,80,43);
        entry_field(c,m,"FMI",7,2,80,54);
    }
    canvas_draw_str(c,2,63,heavy_valid(m)?"<>Move ^vEdit OK:Find":"Invalid range: edit");
}
static void draw(Canvas* c, void* model) {
    Model* m=model; canvas_clear(c); canvas_set_font(c,FontPrimary);
    canvas_draw_str(c,2,10,m->result?(m->notice?m->notice:(m->mode==3?(m->row==UINT32_MAX?"Saved Faults":(strlen(m->code)==5?m->code:"Saved Heavy Fault")):(m->mode?"Code Definition":m->code))):(m->mode==1?"J1939 Code Entry":m->mode==2?"J1587 Code Entry":"Enter OBD-II Code"));
    canvas_set_font(c,FontSecondary);
    if(m->result) {
        const char* p=m->text; unsigned skip=m->page*4;
        while(skip && *p) {if(*p++=='\n') skip--;}
        for(unsigned i=0;i<4 && *p;i++) {
            char line[25]; unsigned j=0;
            while(*p && *p!='\n') {if(j<sizeof(line)-1) line[j++]=*p; p++;}
            if(*p=='\n') p++;
            line[j]=0; canvas_draw_str(c,2,21+i*10,line);
        }
        if(m->mode==3) canvas_draw_str(c,2,62,m->row==UINT32_MAX?"Back: Menu":"<>Next Hold OK:Del");
        else canvas_draw_str(c,2,62,"Hold OK:Save ^vPg");
    } else if(m->mode) {
        heavy_entry(c,m);
    } else {
        unsigned len=strlen(m->code), step=m->mode?12:20, start=m->mode?8:18; for(uint8_t i=0;i<len;i++) {char ch[2]={m->code[i],0}; canvas_draw_str(c,start+i*step,33,ch); if(i==m->pos) canvas_draw_frame(c,start-3+i*step,19,step-2,19);}
        canvas_draw_str(c,2,49,"Up/Down: Character"); canvas_draw_str(c,2,62,"Left/Right: Move OK:Find");
    }
}
static bool input(InputEvent* e, void* context) {
    if(e->type!=InputTypeShort && e->type!=InputTypeRepeat && !(e->type==InputTypeLong && e->key==InputKeyOk)) return false;
    if(e->type==InputTypeRepeat && e->key==InputKeyOk) return true;
    App* a=context; Model* m=view_get_model(a->lookup); bool handled=true;
    m->notice=NULL;
    if(e->type==InputTypeLong) {
        if(m->result) {
            if(m->mode==3) history_delete(a,m);
            else history_save(a,m);
        }
    } else if(m->mode==3) {
        if(e->key==InputKeyBack) handled=false;
        else if(e->key==InputKeyLeft || e->key==InputKeyRight) history_load(a,m,e->key==InputKeyRight?1:-1);
        else if(e->key==InputKeyDown && ((unsigned)m->page+1)*4<lines(m->text)) m->page++;
        else if(e->key==InputKeyUp && m->page) m->page--;
    } else if(m->result) {
        if(e->key==InputKeyOk || e->key==InputKeyBack) m->result=false;
        else if(e->key==InputKeyDown && ((unsigned)m->page+1)*4<lines(m->text)) m->page++;
        else if(e->key==InputKeyUp && m->page) m->page--;
        else if(!m->mode && (e->key==InputKeyLeft || e->key==InputKeyRight)) find_record(a,m,e->key==InputKeyRight?1:-1);
    } else if(e->key==InputKeyBack) handled=false;
    else if(e->key==InputKeyOk) {if(!m->mode || heavy_valid(m)) {if(m->mode) heavy_find(m); else find_record(a,m,0);m->result=true;}}
    else if(e->key==InputKeyLeft) m->pos=(m->pos+strlen(m->code)-1)%strlen(m->code);
    else if(e->key==InputKeyRight) m->pos=(m->pos+1)%strlen(m->code);
    else if(e->key==InputKeyUp || e->key==InputKeyDown) {
        const char* chars=m->mode?(m->mode==2 && m->pos==3?"PS":"0123456789"):m->pos==0?"PBCU":(m->pos==1?"0123":"0123456789ABCDEF");
        int n=strlen(chars); const char* p=strchr(chars,m->code[m->pos]); int k=p?p-chars:0;
        m->code[m->pos]=chars[(k+n+(e->key==InputKeyUp?1:-1))%n];
    } else handled=false;
    view_commit_model(a->lookup,true); return handled;
}

/* Offline calculators: fixed-point inputs, no vehicle connection. */
typedef struct {
    const char* name;
    const char* labels[4];
    unsigned defaults[4];
    uint8_t count;
} CalcSpec;
static const CalcSpec calc_specs[]={
    {"Ohm: Voltage", {"Amps","Ohms"}, {200,600},2},
    {"Ohm: Current", {"Volts","Ohms"}, {1200,600},2},
    {"Ohm: Resistance", {"Volts","Amps"}, {1200,200},2},
    {"Electrical Power", {"Volts","Amps"}, {1200,200},2},
    {"Voltage Drop", {"Amps","Ohms (loop)"}, {1000,10},2},
    {"Engine RPM", {"Speed mph","Axle ratio","Gear ratio","Tire inch"}, {6000,373,100,3100},4},
    {"Tire Diameter", {"Width mm","Aspect %","Rim inch"}, {26500,7500,1600},3},
    {"Axle Gear Ratio", {"Ring teeth","Pinion teeth"}, {4100,1100},2},
    {"Displacement", {"Bore inch","Stroke inch","Cylinders"}, {400,348,800},3},
    {"Road Speed", {"Engine RPM","Axle ratio","Gear ratio","Tire inch"}, {250000,373,100,3100},4},
};
#define CALC_COUNT (sizeof(calc_specs)/sizeof(calc_specs[0]))
typedef struct { unsigned v[4]; uint8_t selected, field, digit; bool editing, result; } CalcModel;
static void calc_value(char* s,size_t n,unsigned v) {
    snprintf(s,n,"%04u.%02u",v/100,v%100);
}
static void calc_answer(CalcModel* m,char* out,size_t size) {
    float a=m->v[0]/100.0f,b=m->v[1]/100.0f,c=m->v[2]/100.0f,d=m->v[3]/100.0f,r=0;
    const char* unit=""; bool valid=true;
    switch(m->selected) {
    case 0: case 4: r=a*b;unit="V";break;
    case 1: valid=b>0;r=valid?a/b:0;unit="A";break;
    case 2: valid=b>0;r=valid?a/b:0;unit="ohm";break;
    case 3: r=a*b;unit="W";break;
    case 5: valid=b>0 && c>0 && d>0;r=valid?a*b*c*336.135f/d:0;unit="RPM";break;
    case 6: valid=a>0 && b>0 && b<=100 && c>0;r=c+2*a*b/2540.0f;unit="in";break;
    case 7: valid=a>0 && b>0 && m->v[0]%100==0 && m->v[1]%100==0;r=valid?a/b:0;unit=":1";break;
    case 8: valid=a>0 && b>0 && c>0 && m->v[2]%100==0;r=0.7853981633974483f*a*a*b*c;unit="cu in";break;
    case 9: valid=b>0 && c>0 && d>0;r=valid?a*d/(b*c*336.135f):0;unit="mph";break;
    }
    if(!valid) {snprintf(out,size,"Invalid input");return;}
    if(r>42949600.0f) {snprintf(out,size,"Result too large");return;}
    unsigned q=(unsigned)(r*100.0f+0.5f);
    snprintf(out,size,"%u.%02u %s",q/100,q%100,unit);
}
static void calc_draw(Canvas* c,void* context) {
    CalcModel* m=context; const CalcSpec* s=&calc_specs[m->selected];
    canvas_clear(c);canvas_set_font(c,FontPrimary);
    canvas_draw_str(c,2,9,m->editing?s->name:"Auto Calculators");
    canvas_set_font(c,FontSecondary);
    if(!m->editing) {
        unsigned start=(m->selected/4)*4;
        for(unsigned i=start;i<CALC_COUNT && i<start+4;i++) {
            unsigned y=21+(i-start)*10;
            if(i==m->selected) canvas_draw_str(c,1,y,">");
            canvas_draw_str(c,10,y,calc_specs[i].name);
        }
        canvas_draw_str(c,2,63,"^v Select  OK:Open");
    } else if(m->result) {
        char out[40];calc_answer(m,out,sizeof(out));
        canvas_draw_str(c,2,24,"Calculated result:");
        canvas_draw_str(c,2,39,out);
        if(m->selected==5 || m->selected==9) canvas_draw_str(c,2,51,"No converter slip");
        else if(m->selected==4) canvas_draw_str(c,2,51,"Total loop resistance");
        canvas_draw_str(c,2,63,"OK/Back: Edit");
    } else {
        for(unsigned i=0;i<s->count;i++) {
            unsigned y=20+i*11; char buf[12];calc_value(buf,sizeof(buf),m->v[i]);
            canvas_draw_str(c,2,y,s->labels[i]);
            for(unsigned j=0;j<7;j++) {
                char ch[2]={buf[j],0};unsigned x=78+j*7;
                canvas_draw_str(c,x,y,ch);
                if(i==m->field && j==(unsigned)(m->digit>=4?m->digit+1:m->digit)) canvas_draw_frame(c,x-1,y-8,7,10);
            }
        }
        canvas_draw_str(c,2,63,"<>Move ^vEdit OK:Go");
    }
}
static bool calc_input(InputEvent* e,void* context) {
    if(e->type!=InputTypeShort && e->type!=InputTypeRepeat) return false;
    if(e->type==InputTypeRepeat && e->key==InputKeyOk) return true;
    App* a=context; CalcModel* m=view_get_model(a->calc); bool handled=true;
    if(!m->editing) {
        if(e->key==InputKeyBack) handled=false;
        else if(e->key==InputKeyUp) m->selected=(m->selected+CALC_COUNT-1)%CALC_COUNT;
        else if(e->key==InputKeyDown) m->selected=(m->selected+1)%CALC_COUNT;
        else if(e->key==InputKeyOk) {memcpy(m->v,calc_specs[m->selected].defaults,sizeof(m->v));m->field=0;m->digit=0;m->editing=true;m->result=false;}
    } else if(m->result) {
        if(e->key==InputKeyOk || e->key==InputKeyBack) m->result=false;
    } else {
        unsigned count=calc_specs[m->selected].count;
        unsigned pos=m->field*6+m->digit;
        if(e->key==InputKeyBack) m->editing=false;
        else if(e->key==InputKeyOk) m->result=true;
        else if(e->key==InputKeyLeft || e->key==InputKeyRight) {
            pos=(pos+count*6+(e->key==InputKeyRight?1:count*6-1))%(count*6);
            m->field=pos/6;m->digit=pos%6;
        } else if(e->key==InputKeyUp || e->key==InputKeyDown) {
            static const unsigned places[]={100000,10000,1000,100,10,1};
            unsigned step=places[m->digit],v=m->v[m->field],old=(v/step)%10;
            unsigned next=(old+(e->key==InputKeyUp?1:9))%10;
            m->v[m->field]=v-old*step+next*step;
        }
    }
    view_commit_model(a->calc,true);return handled;
}


typedef struct {const char* title; const char* pins[16]; unsigned count; const char* note;} PinSpec;
static const PinSpec pin_specs[]={
 {"OBD-II J1962", {"1 OEM specific","2 J1850 bus +","3 OEM specific","4 Chassis ground","5 Signal ground","6 CAN high","7 ISO K-line","8 OEM specific","9 OEM specific","10 J1850 PWM -","11 OEM specific","12 OEM specific","13 OEM specific","14 CAN low","15 ISO L-line","16 Battery positive"},16,"Vehicle socket face"},
 {"Deutsch 6 J1708", {"A J1708 data +","B J1708 data -","C Battery positive","D OEM / unused","E Battery ground","F OEM / unused"},6,"No standard CAN"},
 {"9-pin Type I black", {"A Battery ground","B Battery positive","C J1939 CAN high","D J1939 CAN low","E CAN shield","F J1708 + (if fitted)","G J1708 - (if fitted)","H OEM specific","J OEM specific"},9,"250 kbps typical"},
 {"9-pin Type II green", {"A Battery ground","B Battery positive","C J1939 CAN high","D J1939 CAN low","E CAN shield","F OEM: J1708/CAN +","G OEM: J1708/CAN -","H OEM specific","J OEM specific"},9,"250/500 kbps"}
};
#define PIN_COUNT (sizeof(pin_specs)/sizeof(pin_specs[0]))
typedef struct {unsigned selected,page;bool opened,diagram;} PinModel;
static void pin_draw(Canvas* c,void* context) {
 PinModel* m=context;const PinSpec* s=&pin_specs[m->selected];
 canvas_clear(c);canvas_set_font(c,FontPrimary);
 canvas_draw_str(c,2,9,m->opened?s->title:"Connector Pinouts");
 canvas_set_font(c,FontSecondary);
 if(!m->opened){
  for(unsigned i=0;i<PIN_COUNT;i++){unsigned y=21+i*10;if(i==m->selected)canvas_draw_str(c,1,y,">");canvas_draw_str(c,10,y,pin_specs[i].title);}
  canvas_draw_str(c,2,63,"^v Select  OK:Open");
 }else if(m->diagram){
  canvas_draw_str(c,2,20,"Vehicle socket face");
  canvas_draw_line(c,5,24,123,24);canvas_draw_line(c,5,24,13,48);canvas_draw_line(c,123,24,115,48);canvas_draw_line(c,13,48,115,48);
  for(unsigned i=0;i<8;i++){char b[4];snprintf(b,sizeof(b),"%u",i+1);canvas_draw_str(c,12+i*14,34,b);snprintf(b,sizeof(b),"%u",i+9);canvas_draw_str(c,12+i*14,45,b);}
  canvas_draw_str(c,2,62,"OK:Pin list  Back:Exit");
 }else{
  for(unsigned i=0;i<3 && m->page*3+i<s->count;i++)canvas_draw_str(c,2,21+i*10,s->pins[m->page*3+i]);
  canvas_draw_str(c,2,51,s->note);
  char foot[32];snprintf(foot,sizeof(foot),"%u/%u ^v%s",m->page+1,(s->count+2)/3,m->selected==0?" OK:Diagram":" Check OEM");canvas_draw_str(c,2,62,foot);
 }
}
static bool pin_input(InputEvent* e,void* context){
 if(e->type!=InputTypeShort && e->type!=InputTypeRepeat)return false;
 if(e->type==InputTypeRepeat && (e->key==InputKeyOk || e->key==InputKeyBack))return true;
 App* a=context;PinModel* m=view_get_model(a->pins);bool handled=true;
 if(!m->opened){
  if(e->key==InputKeyBack)handled=false;
  else if(e->key==InputKeyUp)m->selected=(m->selected+PIN_COUNT-1)%PIN_COUNT;
  else if(e->key==InputKeyDown)m->selected=(m->selected+1)%PIN_COUNT;
  else if(e->key==InputKeyOk){m->opened=true;m->page=0;m->diagram=false;}
 }else if(e->key==InputKeyBack){if(m->diagram)m->diagram=false;else m->opened=false;}
 else if(e->key==InputKeyOk && m->selected==0)m->diagram=!m->diagram;
 else if(!m->diagram && e->key==InputKeyUp && m->page)m->page--;
 else if(!m->diagram && e->key==InputKeyDown && (m->page+1)*3<pin_specs[m->selected].count)m->page++;
 view_commit_model(a->pins,true);return handled;
}

static uint32_t back_menu(void* ctx) {UNUSED(ctx);return 0;}
static uint32_t exit_app(void* ctx) {UNUSED(ctx);return VIEW_NONE;}
static void select_menu(void* ctx,uint32_t index) {App* a=ctx;if(index==6){PinModel* pm=view_get_model(a->pins);memset(pm,0,sizeof(*pm));view_commit_model(a->pins,true);view_dispatcher_switch_to_view(a->dispatcher,3);return;}if(index==5) {CalcModel* m=view_get_model(a->calc);memset(m,0,sizeof(*m));view_commit_model(a->calc,true);view_dispatcher_switch_to_view(a->dispatcher,2);return;}if(index==4) {Model* m=view_get_model(a->lookup);m->mode=3;m->result=true;m->row=UINT32_MAX;m->notice=NULL;history_load(a,m,-1);view_commit_model(a->lookup,true);view_dispatcher_switch_to_view(a->dispatcher,1);return;}if(index<=3) {Model* m=view_get_model(a->lookup); m->mode=index==3?0:index; strcpy(m->code,index==1?"00000000":index==2?"128P00000":"P0000"); m->pos=0;m->result=false;m->page=0;m->notice=NULL;view_commit_model(a->lookup,true);view_dispatcher_switch_to_view(a->dispatcher,1);}}

typedef struct {unsigned selected; bool welcome;} HomeModel;
static const char* home_labels[]={"OBD-II Codes","J1939 SPN/FMI","J1587 MID/PID/SID","Manufacturer Codes","Saved Faults","Auto Calculators","Connector Pinouts"};
static const char* home_sections[]={"FAULT LOOKUP","FAULT LOOKUP","FAULT LOOKUP","FAULT LOOKUP","HISTORY","SHOP TOOLS","SHOP TOOLS"};
#define HOME_COUNT (sizeof(home_labels)/sizeof(home_labels[0]))
static void home_draw(Canvas* c,void* context){
 HomeModel* m=context; canvas_clear(c);
 if(m->welcome){
  canvas_draw_frame(c,3,3,122,58);
  canvas_set_font(c,FontPrimary);canvas_draw_str(c,40,19,"CALVIN");
  canvas_draw_line(c,18,24,110,24);
  canvas_set_font(c,FontSecondary);canvas_draw_str(c,27,35,"Pocket Diagnostics");
  canvas_draw_str(c,39,46,"v0.8 | Offline");
  canvas_draw_str(c,33,56,"OK: Start");return;
 }
 canvas_set_font(c,FontPrimary);canvas_draw_str(c,2,9,"CALVIN");
 canvas_set_font(c,FontSecondary);char count[12];snprintf(count,sizeof(count),"%u/%u",m->selected+1,(unsigned)HOME_COUNT);canvas_draw_str(c,104,9,count);
 canvas_draw_line(c,0,12,127,12);canvas_draw_str(c,2,22,home_sections[m->selected]);
 unsigned start=(m->selected/3)*3;
 for(unsigned i=start;i<HOME_COUNT && i<start+3;i++){
  unsigned y=33+(i-start)*10;
  if(i==m->selected){canvas_draw_box(c,0,y-8,128,10);canvas_set_color(c,ColorWhite);}
  canvas_draw_str(c,4,y,home_labels[i]);
  canvas_set_color(c,ColorBlack);
 }
 canvas_draw_str(c,2,63,"^v Browse OK:Open Back");
}
static bool home_input(InputEvent* e,void* context){
 if(e->type!=InputTypeShort && e->type!=InputTypeRepeat)return false;
 App* a=context; HomeModel* m=view_get_model(a->home);bool handled=true,open=false;unsigned selected=m->selected;
 if(e->type==InputTypeRepeat && (e->key==InputKeyOk || e->key==InputKeyBack)){}
 else if(e->key==InputKeyBack)handled=false;
 else if(m->welcome){if(e->key==InputKeyOk)m->welcome=false;}
 else if(e->key==InputKeyUp)m->selected=(m->selected+HOME_COUNT-1)%HOME_COUNT;
 else if(e->key==InputKeyDown)m->selected=(m->selected+1)%HOME_COUNT;
 else if(e->key==InputKeyOk)open=true;
 view_commit_model(a->home,true);
 if(open)select_menu(a,selected);
 return handled;
}

int32_t calvin_pocket_app(void* p) {
    UNUSED(p); App a;
    Gui* gui=furi_record_open(RECORD_GUI); a.storage=furi_record_open(RECORD_STORAGE);
    a.dispatcher=view_dispatcher_alloc(); a.home=view_alloc();
    view_allocate_model(a.home,ViewModelTypeLocking,sizeof(HomeModel));
    HomeModel* hm=view_get_model(a.home);memset(hm,0,sizeof(*hm));hm->welcome=true;view_commit_model(a.home,false);
    view_set_context(a.home,&a);view_set_draw_callback(a.home,home_draw);view_set_input_callback(a.home,home_input);view_set_previous_callback(a.home,exit_app); a.lookup=view_alloc(); a.calc=view_alloc(); a.pins=view_alloc();
    view_allocate_model(a.pins,ViewModelTypeLocking,sizeof(PinModel));
    PinModel* pm=view_get_model(a.pins);memset(pm,0,sizeof(*pm));view_commit_model(a.pins,false);
    view_set_context(a.pins,&a);view_set_draw_callback(a.pins,pin_draw);view_set_input_callback(a.pins,pin_input);view_set_previous_callback(a.pins,back_menu);
    view_allocate_model(a.calc,ViewModelTypeLocking,sizeof(CalcModel));
    CalcModel* cm=view_get_model(a.calc);memset(cm,0,sizeof(*cm));view_commit_model(a.calc,false);
    view_set_context(a.calc,&a);view_set_draw_callback(a.calc,calc_draw);view_set_input_callback(a.calc,calc_input);view_set_previous_callback(a.calc,back_menu);
    view_allocate_model(a.lookup,ViewModelTypeLocking,sizeof(Model));
    Model* m=view_get_model(a.lookup); memset(m,0,sizeof(*m)); strcpy(m->code,"P0000"); m->row=UINT32_MAX; view_commit_model(a.lookup,false);
    view_set_context(a.lookup,&a);view_set_draw_callback(a.lookup,draw);view_set_input_callback(a.lookup,input);view_set_previous_callback(a.lookup,back_menu);
    
    
    
    
    view_dispatcher_add_view(a.dispatcher,0,a.home);view_dispatcher_add_view(a.dispatcher,1,a.lookup);view_dispatcher_add_view(a.dispatcher,2,a.calc);view_dispatcher_add_view(a.dispatcher,3,a.pins);
    view_dispatcher_attach_to_gui(a.dispatcher,gui,ViewDispatcherTypeFullscreen);view_dispatcher_switch_to_view(a.dispatcher,0);view_dispatcher_run(a.dispatcher);
    view_dispatcher_remove_view(a.dispatcher,3);view_free(a.pins);view_dispatcher_remove_view(a.dispatcher,2);view_free(a.calc);view_dispatcher_remove_view(a.dispatcher,1);view_dispatcher_remove_view(a.dispatcher,0);view_free(a.lookup);view_free(a.home);view_dispatcher_free(a.dispatcher);
    furi_record_close(RECORD_STORAGE);furi_record_close(RECORD_GUI);return 0;
}
