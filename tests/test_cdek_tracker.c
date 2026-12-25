#define CDEK_ARCHIVE_REGRESSION 1
/* Offline test of the KP4 correlation rules. No printer connection, no PLC I/O. */
#include "../src/app.h"
#include "../src/http.h"
#include <assert.h>

static void check_cursor(void){
    CdekJob j={.id=6,.format=2,.line=4,.first=100000,.last=199999};
    /* Data File Count is one ahead of BatchCount in the observed snapshots.
       With 250 print starts and 0 packages in flight, the 250th serial has
       offset 249. For a lag of L, wait L additional starts for the same cut. */
    for(int lag=0;lag<=20;lag++){
        int starts=250+lag;
        assert(wf_cursor(&j,starts+1,lag)==100249);
        assert(wf_cursor(&j,starts,lag)==100248);
        assert(wf_cursor(&j,starts+2,lag)==100250);
        assert(wf_cursor(&j,lag+1,lag)<j.first); /* no completed cut */
        assert(wf_cursor(&j,lag+2,lag)==j.first);
    }
    assert(wf_cursor(&j,0,0)<0&&wf_cursor(&j,-1,0)<0);
    assert(wf_cursor(&j,251,-1)<0&&wf_cursor(&j,251,21)<0);
    assert(wf_cursor(&j,CDL_SIZE+1,0)<0&&wf_cursor(&j,INT_MAX,0)<0);
    j.first=999900000;j.last=999999999;
    assert(wf_cursor(&j,CDL_SIZE,0)==999999998);
    assert(wf_cursor(&j,CDL_SIZE,20)==999999978);
    assert(wf_cursor(&j,INT_MIN,20)<0);
}

static void check_serial(void){
    assert(wf_serial("000000000",1)==0);
    assert(wf_serial("999999999",5)==999999999);
    assert(wf_serial("000000000",0)<0&&wf_serial("[P16]16000000000",6)<0);
    assert(wf_serial("[P12]16000123456",INT_MAX)<0);
    for(int i=1;i<=5;i++){
        char code[]="[P11]16000123456";code[3]=(char)('0'+i);
        assert(wf_serial(code,i)==123456);
        assert(wf_serial(code,i%5+1)<0);
    }
    const char *invalid[]={NULL,"","00000001","0000000000","-00000001"," 00000001",
        "0000O0000","[P12]17000123456","[P12]1600012345","P1216000123456","[P13]16000123456"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(*invalid);i++)assert(wf_serial(invalid[i],2)<0);
}

static void rejected(WfTrack *r,WfAds a,int count,const char *sel,uint64_t t){
    WfTrack before=*r;
    assert(!wf_update(r,a,count,sel,t));
    assert(r->last_count==before.last_count&&r->last_total==before.last_total&&r->checked==before.checked);
}
static void check_correlation(void){
    const WfTrack initial={.armed=1,.job=6,.epoch=7,.base_count=251,.last_count=251,
        .base_total=10000,.last_total=10000,.selection="selection-A",.checked=20000};
    WfTrack r=initial;
    WfAds a={.total=10010,.epoch=7,.ok=1};
    assert(wf_update(&r,a,261,"selection-A",35000));
    assert(r.last_total==10010&&r.last_count==261&&r.checked==35000);
    rejected(&r,a,261,"selection-A",50001); /* stale by one millisecond */
    rejected(&r,a,261,"selection-A",34999); /* clock discontinuity */
    rejected(&r,a,261,"selection-B",35001); /* same template reselected */
    rejected(&r,a,261,"",35001);
    rejected(&r,a,260,"selection-A",35001); /* printer counter reset */
    a.total=10009;rejected(&r,a,261,"selection-A",35001);
    a.total=10010;a.ok=0;rejected(&r,a,261,"selection-A",35001);
    a.ok=1;a.epoch=8;rejected(&r,a,261,"selection-A",35001); /* ADS reconnected */
    a.epoch=7;r.armed=0;rejected(&r,a,261,"selection-A",35001);

    /* Limit cumulative drift since arming, even over multiple small steps. */
    r=initial;
    assert(wf_update(&r,a,251,"selection-A",20100)); /* +10 */
    a.total++;rejected(&r,a,251,"selection-A",20200); /* +11 */
    r=initial;a.total=10000;
    assert(wf_update(&r,a,261,"selection-A",20100)); /* -10 */
    rejected(&r,a,262,"selection-A",20200); /* -11 */
    a.total=INT_MAX;rejected(&r,a,262,"selection-A",20200);
    a.total=INT_MIN;rejected(&r,a,262,"selection-A",20200);
    r=initial;r.base_total=r.last_total=INT_MAX-5;
    a.total=INT_MAX;assert(wf_update(&r,a,256,"selection-A",20100));
    a.total=0;rejected(&r,a,257,"selection-A",20200);
}
static void check_ads(void){
    mutex_init(&app.mutex);
    app.connected=1;app.ads_status=5;app.epoch=42;
    Reading *s=&app.fields[F_TOTAL];
    s->quality=1;s->observed=now_ms();s->value=500;
    WfAds sample=wf_ads();assert(sample.ok&&sample.total==500&&sample.epoch==42);
    s->observed=now_ms()-1501;assert(!wf_ads().ok);
    s->observed=now_ms();s->quality=0;assert(!wf_ads().ok);
    s->quality=1;s->value=-1;assert(!wf_ads().ok);
    s->value=(double)INT_MAX+1;assert(!wf_ads().ok);
    s->value=500;app.ads_status=4;assert(!wf_ads().ok);
    app.ads_status=5;app.connected=0;assert(!wf_ads().ok);
}
static int save_profile(int format,int lag,int qty){
    char request[512];
    snprintf(request,sizeof(request),
        "{\"format\":%d,\"lag\":%d,\"qty\":%d,\"job\":\"CDEK_code128\",\"ip\":\"\","
        "\"printer\":\"\",\"sku\":\"\",\"title\":\"\",\"maker\":\"\",\"lot\":\"\","
        "\"date\":\"\",\"packer\":\"\",\"inspector\":\"\",\"shift\":\"\"}",format,lag,qty);
    Pair pairs[20];int n=json_pairs(request,pairs,20);assert(n>0);
    return wf_save(pairs,n,1);
}
static void check_profiles(void){
    assert(sqlite3_open(":memory:",&wf.l.db)==SQLITE_OK);
    assert(wf_init_tables());
    assert(save_profile(2,20,251)&&save_profile(4,0,425));
    assert(!save_profile(2,21,250)&&!save_profile(2,-1,250));
    assert(!save_profile(4,15,0)&&!save_profile(4,15,100001));
    assert(wf_init_tables()); /* load from SQLite again */
    assert(wf.profiles[1].lag==20&&wf.profiles[1].label.qty==251);
    assert(wf.profiles[3].lag==0&&wf.profiles[3].label.qty==425);
    assert(wf.profiles[2].lag==0&&wf.profiles[2].label.qty==500);
    cdl_shutdown(&wf.l);
}
int main(void){
    check_cursor();check_serial();check_correlation();check_ads();check_profiles();
    puts("PASS: CDEK cut calibration, format codes, counter drift, ADS quality, reselection and persistent profiles");
    return 0;
}
