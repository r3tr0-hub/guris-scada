/* No hardware or production data required. No test ever calls cdlb_print. */
#include "../workflows/labels/layout.h"
#include <assert.h>

typedef struct {
    int index, format, dump;
    char expected_first[32], expected_last[32];
} Case;
static int check_cell(void *ctx,int x,int y,int w,int h,int px,int bold,
                      int vertical,int multi,const char *s) {
    Case *t=ctx;
    assert(x>=CDLB_M && y>=CDLB_M && x+w<=CDLB_R && y+h<=CDLB_B);
    assert(*s && px>=16 && w>0 && h>0);
    if(t->index==17) {
        assert(!strcmp(s,t->expected_first));
        assert(strlen(s)==16 && bold && px>=40);
    }
    if(t->index==19) {
        assert(!strcmp(s,t->expected_last));
        assert(strlen(s)==16 && bold && px>=40);
    }
    if(t->index==20) assert(vertical && strstr(s,"2А"));
    else assert(!vertical);
    if(t->dump) printf("%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n",
                       x,y,w,h,px,bold,vertical,multi,s);
    t->index++;
    return 1;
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
        assert(cdlb_layout(&label,check_cell,&sample) && sample.index==21);
        return 0;
    }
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
        assert(cdlb_layout(&label,check_cell,&t) && t.index==21);
    }
    label.first=999999999; label.last=999999999; label.qty=1;
    Case last={.expected_first="[P15]16999999999",.expected_last="[P15]16999999999"};
    assert(cdlb_validate(&label,reason,sizeof(reason)));
    assert(cdlb_layout(&label,check_cell,&last) && last.index==21);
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
    CHECK_REJECT(memset(bad.inspector,'x',sizeof(bad.inspector)));
#undef CHECK_REJECT
    check_rotation();
    puts("TSC TE200: layout, UTF-8 fields, date, limits, media, rotation OK");
    return 0;
}
