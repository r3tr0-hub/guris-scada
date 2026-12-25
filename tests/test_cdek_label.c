/* No hardware or production data required. No test ever calls cdlb_print. */
#include "../workflows/labels/layout.h"
#include <assert.h>

typedef struct {
    int index, dump;
    CdlbKind kind;
    char expected_first[32], expected_last[32];
} Case;
static int check_cell(void *ctx,int x,int y,int w,int h,int px,int bold,
                      int style,int multi,const char *s) {
    Case *t=ctx;
    assert(x>=CDLB_M && y>=CDLB_M && x+w<=CDLB_R && y+h<=CDLB_B);
    assert(*s && px>=16 && w>0 && h>0);
    int row=t->index-(t->kind==CDLB_PRODUCT?0:2);
    if(t->kind!=CDLB_PRODUCT) {
        assert(!strstr(s,"[P"));
        if(row==-2) assert(!strcmp(s,"ТЕСТ · НЕ ДЛЯ ОТГРУЗКИ") && px>=36);
        if(row==-1) assert(!strcmp(s,t->kind==CDLB_AUTO?"ТИРАЖ AUTO":"ОБРАЗЕЦ TE200"));
        if(row==7) assert(!strcmp(s,"10 шт."));
    }
    if(row==17) {
        assert(!strcmp(s,t->expected_first));
        assert(strlen(s)==16 && bold && px>=40);
    }
    if(row==19) {
        assert(!strcmp(s,t->expected_last));
        assert(strlen(s)==16 && bold && px>=40);
    }
    if(row<0) assert(style==CDLB_BANNER && y==CDLB_M && bold);
    else if(row==20) assert(style==CDLB_VERTICAL && strstr(s,"2А"));
    else assert(style==CDLB_TEXT);
    if(t->dump) printf("%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n",
                       x,y,w,h,px,bold,style,multi,s);
    t->index++;
    return 1;
}
static void check_modes(CdekLabel label,CdlbKind kind,int dump) {
    label.first=12345; label.last=12354; label.qty=10;
    for(int f=1;f<=5;f++){
        label.format=f;
        snprintf(label.title,sizeof(label.title),"Пакет курьерский Эконом А%d (белый)",f);
        Case t={.kind=kind,.dump=dump && f==2};
        snprintf(t.expected_first,sizeof(t.expected_first),"[T1%d]16000012345",f);
        snprintf(t.expected_last,sizeof(t.expected_last),"[T1%d]16000012354",f);
        assert(cdlb_layout(&label,kind,check_cell,&t) && t.index==23);
    }
    assert(!cdlb_range(&label,(CdlbKind)123));
    label.first--; assert(!cdlb_range(&label,kind)); label.first++;
    label.last++; assert(!cdlb_range(&label,kind)); label.last--;
    label.qty++; assert(!cdlb_range(&label,kind)); label.qty--;
    label.format=0; assert(!cdlb_range(&label,kind));
    label.format=6; assert(!cdlb_range(&label,kind));
}
static void check_commands(void) {
    CdlbKind k;
    assert(cdlb_parse("print",&k)==CDLB_PRINT && k==CDLB_PRODUCT);
    assert(cdlb_parse("preview",&k)==CDLB_PREVIEW && k==CDLB_PRODUCT);
    assert(cdlb_parse("check",&k)==CDLB_CHECK && k==CDLB_PRODUCT);
    assert(cdlb_parse("demoprint",&k)==CDLB_PRINT && k==CDLB_DEMO);
    assert(cdlb_parse("demopreview",&k)==CDLB_PREVIEW && k==CDLB_DEMO);
    assert(cdlb_parse("democheck",&k)==CDLB_CHECK && k==CDLB_DEMO);
    assert(cdlb_parse("autoprint",&k)==CDLB_PRINT && k==CDLB_AUTO);
    assert(cdlb_parse("autopreview",&k)==CDLB_PREVIEW && k==CDLB_AUTO);
    assert(cdlb_parse("autocheck",&k)==CDLB_CHECK && k==CDLB_AUTO);
    assert(!cdlb_parse("demoprint ",&k) && !cdlb_parse("autodemo",&k));
    assert(!cdlb_parse("AUTOPRINT",&k) && !cdlb_parse("reprint",&k));
    assert(!cdlb_parse("print\033",&k) && !cdlb_parse("",&k));
    assert(cdlb_te200(L"TSC TE200 (203 dpi)"));
    assert(cdlb_te200(L"te-200") && cdlb_te200(L"TE 200 TSPL"));
    assert(!cdlb_te200(NULL) && !cdlb_te200(L"TE20") && !cdlb_te200(L"TE2000"));
    assert(!cdlb_te200(L"TSC TE210") && !cdlb_te200(L"otherTE200") && !cdlb_te200(L"TE200X"));
}
static void check_media(void) {
    char err[512]={0};
    CdlbTarget t;
    /* KP4, TE200, Seagull 12.9: 75 mm die cut with an extra 10 dots
       of liner on each side. Draw at the printable origin, pixel for pixel. */
    CdlbCaps kp4={620,960,203,203,10,0,600,960};
    assert(!cdlb_orientation(kp4.w,kp4.h,kp4.dx,kp4.dy));
    assert(cdlb_target(kp4,&t,err,sizeof(err)));
    assert(t.orientation==2 && !t.x && !t.y && t.w==600 && t.h==960);
    assert(cdlb_target((CdlbCaps){960,620,203,203,0,10,960,600},&t,err,sizeof(err)));
    assert(t.orientation==1 && !t.x && !t.y && t.w==960 && t.h==600);
    assert(cdlb_target((CdlbCaps){621,960,203,203,10,0,600,960},&t,err,sizeof(err)));
    assert(t.orientation==2 && !t.x && !t.y && t.w==600 && t.h==960);
    /* Existing stock profiles and physical page with hardware margins. */
    assert(cdlb_target((CdlbCaps){600,960,203,203,10,0,580,960},&t,err,sizeof(err)));
    assert(t.orientation==2 && t.x==-10 && !t.y && t.w==600 && t.h==960);
    assert(cdlb_target((CdlbCaps){960,600,203,203,0,0,960,600},&t,err,sizeof(err)));
    assert(t.orientation==1 && !t.x && !t.y && t.w==960 && t.h==600);
    const CdlbCaps bad[]={
        {832,1218,203,203,10,0,812,1218}, /* actual machine-wide default */
        {620,960,203,203,0,0,620,960},    /* no corroborating margins */
        {620,960,203,203,0,0,600,960},
        {620,960,203,203,8,0,600,960},
        {620,984,203,203,10,12,600,960},  /* extra feed, not liner */
        {984,620,203,203,12,10,960,600},
        {662,960,203,203,31,0,600,960},
        {620,960,300,203,10,0,600,960},
        {620,960,203,0,10,0,600,960},
        {600,960,203,203,0,0,601,960},
        {600,960,203,203,-1,0,600,960},
        {600,960,203,203,0,0,0,960},
        {INT32_MIN,INT32_MAX,203,203,INT32_MAX,0,INT32_MAX,960}
    };
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++){
        err[0]=0;
        assert(!cdlb_target(bad[i],&t,err,sizeof(err)) && *err);
        assert(!t.orientation && !t.w && !t.h);
    }
}
static void check_rotation(void) {
    const uint32_t src[]={1,2,3,4,5,6};
    const uint32_t clockwise[]={4,1,5,2,6,3};
    uint32_t out[6]={0};
    cdlb_rotate(src,out,3,2);
    assert(!memcmp(out,clockwise,sizeof(out)));
    uint32_t source[CDLB_W]={0};
    unsigned char row[CDLB_W/8];
    source[0]=source[3]=source[CDLB_W-1]=0x00ffffff;
    cdlb_mono(source,row);
    assert(row[0]==0x90 && row[1]==0 && row[CDLB_W/8-1]==1);
    assert(cdlb_orientation(600,960,203,203)==2);
    assert(cdlb_orientation(960,600,203,203)==1);
    assert(cdlb_orientation(599,959,203,203)==2);
    assert(cdlb_orientation(800,1200,203,203)==0);
    assert(cdlb_orientation(600,960,300,300)==0);
    assert(cdlb_orientation(0,0,0,0)==0);
}
int main(int argc,char **argv) {
    CdekLabel label={.format=4,.first=100000,.last=100499,.qty=500,
        .sku="001234",.title="Пакет курьерский Эконом А4 (белый)",
        .maker="ООО «Пример», 000000, г. Пример, Промышленная улица, 100с1",
        .lot="КП-А42П 12345",.date="29.02.2028",.packer="Упаковщик А. А.",
        .inspector="Контролер Б. Б.",.shift="2А"};
    char reason[512]={0};
    assert(cdlb_validate(&label,reason,sizeof(reason)));
    if(argc==2 && !strcmp(argv[1],"--layout")) {
        Case sample={.dump=1,.expected_first="[P14]16000100000",.expected_last="[P14]16000100499"};
        assert(cdlb_layout(&label,CDLB_PRODUCT,check_cell,&sample) && sample.index==21);
        return 0;
    }
    check_commands();
    check_modes(label,CDLB_AUTO,argc==2 && !strcmp(argv[1],"--auto"));
    check_modes(label,CDLB_DEMO,argc==2 && !strcmp(argv[1],"--demo"));
    if(argc==2 && (!strcmp(argv[1],"--auto") || !strcmp(argv[1],"--demo"))) return 0;
    assert(cdlb_date("29.02.2000") && !cdlb_date("29.02.2100"));
    assert(!cdlb_date("31.04.2026") && !cdlb_date("01-01-2027"));
    assert(!cdlb_date("01.00.2026") && !cdlb_date("00.12.2026"));
    assert(!cdlb_date("29.02.2026") && !cdlb_date("31.13.2026"));
    assert(!cdlb_validate(NULL,reason,sizeof(reason)));
    for(int f=1;f<=5;f++) {
        label.format=f; label.first=0; label.last=499;
        Case t={0};
        snprintf(t.expected_first,sizeof(t.expected_first),"[P1%d]16000000000",f);
        snprintf(t.expected_last,sizeof(t.expected_last),"[P1%d]16000000499",f);
        assert(cdlb_validate(&label,reason,sizeof(reason)));
        assert(cdlb_layout(&label,CDLB_PRODUCT,check_cell,&t) && t.index==21);
    }
    label.first=999999999; label.last=999999999; label.qty=1;
    Case last={.expected_first="[P15]16999999999",.expected_last="[P15]16999999999"};
    assert(cdlb_validate(&label,reason,sizeof(reason)));
    assert(cdlb_layout(&label,CDLB_PRODUCT,check_cell,&last) && last.index==21);
#define CHECK_REJECT(change) do { CdekLabel bad=label; change; reason[0]=0; \
    assert(!cdlb_validate(&bad,reason,sizeof(reason)) && reason[0]); } while(0)
    CHECK_REJECT(bad.first=-1);
    CHECK_REJECT(bad.last=1000000000);
    CHECK_REJECT(bad.last--);
    CHECK_REJECT(bad.format=0);
    CHECK_REJECT(bad.format=6);
    CHECK_REJECT(bad.qty=0);
    CHECK_REJECT(bad.qty=100001);
    CHECK_REJECT(bad.shift[0]=0);
    CHECK_REJECT(strcpy(bad.sku,"  "));
    CHECK_REJECT(strcpy(bad.date,"31.09.2025"));
    CHECK_REJECT(strcpy(bad.maker,"test\rdata"));
    CHECK_REJECT(strcpy(bad.title,"label\033command"));
    CHECK_REJECT(memset(bad.inspector,'x',sizeof(bad.inspector)));
#undef CHECK_REJECT
    check_media();
    check_rotation();
    puts("TSC TE200: AUTO and sample labels, commands, model, UTF-8 fields, dates, limits, media, rotation OK");
    return 0;
}
