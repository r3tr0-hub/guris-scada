#define CDEK_ARCHIVE_REGRESSION 1
/* Script the two child-process replies; exercise the real database, scheduling
 * and print-intent path. There is deliberately no emulator in the shipping host. */
#include "../src/app.h"
#include "../src/cdek_host.h"
#include <assert.h>
static int cursor=1,prints,lose;
static CdekLabel labels[8];
static int fake_device(const char *exe,const char *action,char *dst,size_t cap,unsigned timeout){
    assert(timeout>0);
    if(!strcmp(exe,"videojet/Videojet")){
        assert(!strncmp(action,"status ",7));
        snprintf(dst,cap,"{\"ok\":true,\"ready\":true,\"product\":12,\"supplier\":16,"
           "\"selectedAt\":\"session-A\",\"dataCount\":%d,\"job\":\"jobA\"}",cursor);
        return 1;
    }
    assert(!strcmp(exe,"labels/Label"));
    if(!strcmp(action,"print")){
        FILE *f=fopen("local/cdek/label.bin","rb");assert(f&&prints<8);
        assert(fread(&labels[prints],1,sizeof(*labels),f)==sizeof(*labels));fclose(f);prints++;
        assert(cdl_test(&wf.l,"SELECT count(*)=1 FROM wf_boxes WHERE state='sending'"));
        if(lose)return wf_error("simulated timeout");
    }else assert(!strcmp(action,"check"));
    snprintf(dst,cap,"{\"ok\":true,\"spoolId\":%d}",prints);return 1;
}
#define wf_child fake_device
#include "../src/http.h"
#undef wf_child
static int action(const char *body){
    Pair p[24];int n=json_pairs(body,p,24);assert(n>0);
    /* Regression coverage for archived box data, outside the AUTO endpoint. */
    return wf_core_action(p,n,1);
}
static void snapshot(int n){
    cursor=n;app.fields[F_TOTAL]=(Reading){.value=n+500,.quality=1,.observed=now_ms()};
}
int main(int argc,char **argv){
    assert(argc==2&&chdir(argv[1])==0&&getcwd(app.base,sizeof(app.base)));
    assert(make_dir("local")&&make_dir("local/cdek"));mutex_init(&app.mutex);
    app.connected=1;app.ads_status=5;app.epoch=42;
    assert(cdl_init(&wf.l)&&wf_init_tables());
    assert(action("{\"action\":\"setup\",\"a1\":0,\"a2\":100000,\"a3\":0,\"a4\":0,\"a5\":0}"));
    assert(action("{\"action\":\"open\",\"format\":2,\"operatorId\":1,\"first\":100000}"));
    CdekJob j={0};assert(cdl_export_begin(&wf.l,1,&j));memset(j.sha256,'a',64);
    assert(cdl_export_end(&wf.l,&j,1,"")&&cdl_active(&wf.l,&j));
    assert(action("{\"action\":\"save\",\"job\":\"jobA\",\"ip\":\"192.0.2.1\",\"format\":2,"
       "\"qty\":250,\"lag\":7,\"printer\":\"TE200\",\"sku\":\"001\",\"title\":\"A2\","
       "\"maker\":\"Test\",\"lot\":\"A\",\"date\":\"11.11.2026\",\"packer\":\"P\",\"inspector\":\"I\",\"shift\":\"2\"}"));
    snapshot(58);
    assert(!action("{\"action\":\"arm\",\"serial\":\"[P13]16000100000\",\"id\":1,\"format\":2,\"confirmed\":1}"));
    assert(action("{\"action\":\"arm\",\"serial\":\"[P12]16000100000\",\"id\":1,\"format\":2,\"confirmed\":1}"));
    assert(wf.run.armed&&!prints);
    snapshot(257);assert(wf_tick(&j,0,0)&&!prints);
    snapshot(258);assert(wf_tick(&j,0,0)&&prints==1);
    assert(labels[0].first==100000&&labels[0].last==100249&&labels[0].qty==250);
    assert(wf_tick(&j,0,0)&&prints==1);
    snapshot(512);assert(wf_tick(&j,0,0)&&prints==2);
    assert(labels[1].first==100250&&labels[1].last==100499);
    snapshot(758);lose=1;assert(!wf_tick(&j,0,0));wf_stop(NULL);
    assert(prints==3&&cdl_test(&wf.l,"SELECT state='unknown' FROM wf_boxes WHERE id=3"));
    assert(!action("{\"action\":\"arm\",\"serial\":\"000100500\",\"id\":1,\"format\":2,\"confirmed\":1}"));
    lose=0;
    assert(action("{\"action\":\"reprint\",\"box\":3,\"id\":1,\"format\":2}"));
    assert(prints==4&&!memcmp(&labels[2],&labels[3],sizeof(CdekLabel))&&wf_minimum(&j)==100750);
    snapshot(805);
    assert(action("{\"action\":\"arm\",\"serial\":\"000100750\",\"id\":1,\"format\":2,\"confirmed\":1}"));
    snapshot(420);assert(!wf_tick(&j,0,0)&&prints==4);wf_stop(NULL);
    assert(action("{\"action\":\"manual\",\"format\":2,\"id\":1,\"serial\":\"000100750\",\"end\":\"000100799\",\"actual\":50}"));
    assert(prints==5&&labels[4].qty==50&&wf_minimum(&j)==100800);
    assert(action("{\"action\":\"close\",\"id\":1}"));
    assert(!action("{\"action\":\"reprint\",\"box\":3,\"id\":1,\"format\":2}"));
    assert(prints==5);cdl_shutdown(&wf.l);
    puts("PASS: CDEK boxes, no duplicate, spool uncertainty, deliberate repeat, drift, partial and closed boxes");
    return 0;
}
