#ifndef CDEK_TSC_LAYOUT_H
#define CDEK_TSC_LAYOUT_H
#include "../../src/cdek_label.h"
#include <wchar.h>
#include <wctype.h>

/* Design grid in dots. 120 × 75 mm in reading orientation, 8 dots/mm.
   The 4.75 mm quiet zone allows for hardware margins. */
enum { CDLB_W=960, CDLB_H=600, CDLB_M=38, CDLB_DIV=350,
       CDLB_SHIFT=880, CDLB_R=CDLB_W-CDLB_M, CDLB_B=CDLB_H-CDLB_M };
typedef enum { CDLB_PRODUCT, CDLB_AUTO, CDLB_DEMO } CdlbKind;
typedef enum { CDLB_INVALID, CDLB_PREVIEW, CDLB_CHECK, CDLB_PRINT } CdlbOp;
enum { CDLB_TEXT, CDLB_VERTICAL, CDLB_BANNER };
typedef int (*CdlbCell)(void *ctx, int x, int y, int w, int h,
                        int px, int bold, int style, int multi, const char *text);

/* The verb determines the label class. Do not infer this from user text or
   repurpose fields of the persisted 1344-byte production record. */
static CdlbOp cdlb_parse(const char *verb,CdlbKind *kind) {
    *kind=CDLB_PRODUCT;
    if(!strncmp(verb,"auto",4)){ *kind=CDLB_AUTO; verb+=4; }
    else if(!strncmp(verb,"demo",4)){ *kind=CDLB_DEMO; verb+=4; }
    if(!strcmp(verb,"preview")) return CDLB_PREVIEW;
    if(!strcmp(verb,"check")) return CDLB_CHECK;
    if(!strcmp(verb,"print")) return CDLB_PRINT;
    return CDLB_INVALID;
}
static int cdlb_range(const CdekLabel *v,CdlbKind kind) {
    return kind==CDLB_PRODUCT || ((kind==CDLB_AUTO || kind==CDLB_DEMO) &&
        v->format>=1 && v->format<=5 && v->first==12345 && v->last==12354 && v->qty==10);
}
static int cdlb_layout(const CdekLabel *v,CdlbKind kind,CdlbCell draw,void *ctx) {
    if(!cdlb_range(v,kind)) return 0;
    const int test=kind!=CDLB_PRODUCT;
    const char prefix=test?'T':'P';
    char amount[32], from[32], to[32], shift[96];
    snprintf(amount,sizeof(amount),"%d шт.",v->qty);
    snprintf(from,sizeof(from),"[%c%d]16%09d",prefix,10+v->format,v->first);
    snprintf(to,sizeof(to),"[%c%d]16%09d",prefix,10+v->format,v->last);
    snprintf(shift,sizeof(shift),"Номер смены «%s»",v->shift);
    const char *left[]={"Артикул СДЭК Товара","Наименование Товара",
        "Данные о производителе","Кол-во в ГК, в штуках","Номер партии",
        "Дата производства","Упаковщик",v->packer,"Начало диапазона","Конец диапазона"};
    const char *right[]={v->sku,v->title,v->maker,amount,v->lot,v->date,
        "Контролер",v->inspector,from,to};
    const int heights[]={44,44,74,42,42,42,42,42,76,76};
    const int short_heights[]={41,41,68,40,40,40,40,40,60,60};
    int y=CDLB_M;
    if(test) {
        int split=618;
        if(!draw(ctx,CDLB_M,y,split-CDLB_M,54,38,1,CDLB_BANNER,0,"ТЕСТ · НЕ ДЛЯ ОТГРУЗКИ") ||
           !draw(ctx,split,y,CDLB_SHIFT-split,54,26,1,CDLB_BANNER,0,
                 kind==CDLB_AUTO?"ТИРАЖ AUTO":"ОБРАЗЕЦ TE200")) return 0;
        y+=54;
    }
    for(int row=0; row<10; row++) {
        int h=test?short_heights[row]:heights[row];
        if(!draw(ctx,CDLB_M,y,CDLB_DIV-CDLB_M,h,26,0,CDLB_TEXT,row==2,left[row])) return 0;
        if(!draw(ctx,CDLB_DIV,y,CDLB_SHIFT-CDLB_DIV,h,row>=8?48:26,
                 row<2 || row>=8,CDLB_TEXT,row==2,right[row])) return 0;
        y+=h;
    }
    return y==CDLB_B && draw(ctx,CDLB_SHIFT,CDLB_M,CDLB_R-CDLB_SHIFT,
                            CDLB_B-CDLB_M,26,1,CDLB_VERTICAL,0,shift);
}

/* Match a model token in the driver name, never the editable queue name. */
static int cdlb_te200(const wchar_t *driver) {
    if(!driver) return 0;
    for(const wchar_t *s=driver;*s;s++) {
        if((s!=driver && iswalnum(s[-1])) || towupper(s[0])!=L'T' || towupper(s[1])!=L'E') continue;
        const wchar_t *model=s+2;
        if(*model==L'-' || *model==L' ') model++;
        if(!wcsncmp(model,L"200",3) && !iswalnum(model[3])) return 1;
    }
    return 0;
}

/* Raster rotated clockwise if the driver exposes a 75 mm paper width.
   Reject any paper size mismatches before creating a spool job. */
static int cdlb_orientation(int width, int height, int dx, int dy) {
    if(dx<198 || dx>208 || dy<198 || dy>208 || width<=0 || height<=0) return 0;
    double mmw=25.4*width/dx, mmh=25.4*height/dy;
    if(fabs(mmw-120)<=1.0 && fabs(mmh-75)<=1.0) return 1;
    if(fabs(mmw-75)<=1.0 && fabs(mmh-120)<=1.0) return 2;
    return 0;
}

typedef struct {
    int w,h,dx,dy;      /* PHYSICALWIDTH/HEIGHT and LOGPIXELSX/Y */
    int ox,oy,pw,ph;    /* PHYSICALOFFSETX/Y and HORZRES/VERTRES */
} CdlbCaps;
typedef struct { int orientation,x,y,w,h; } CdlbTarget;

/* GDI origin is the printable area's top left. Some drivers describe the
   stock as the die-cut label plus two strips of exposed liner. In that case
   the printable rectangle is already the label. Never scale to the liner or
   subtract its offset twice. Do not treat a gap along the feed as liner. */
static int cdlb_target(CdlbCaps g,CdlbTarget *out,char *err,size_t cap) {
    *out=(CdlbTarget){0};
    if(g.dx<198 || g.dx>208 || g.dy<198 || g.dy>208) {
        snprintf(err,cap,"TE200 передал %d × %d dpi. Требуется 203 dpi.",g.dx,g.dy);
        return 0;
    }
    int64_t right=(int64_t)g.w-g.ox-g.pw,bottom=(int64_t)g.h-g.oy-g.ph;
    if(g.pw<=0 || g.ph<=0 || g.ox<0 || g.oy<0 || g.ox>30 || g.oy>30 ||
       right<0 || bottom<0 || right>30 || bottom>30) {
        snprintf(err,cap,"TE200 · проверьте поля. Лист %d×%d, печать %d×%d, смещение %d×%d точек.",
                 g.w,g.h,g.pw,g.ph,g.ox,g.oy);
        return 0;
    }
    int paper=cdlb_orientation(g.w,g.h,g.dx,g.dy);
    if(paper) {
        /* Physical label with nonprintable edges inside the quiet zone. */
        *out=(CdlbTarget){paper,-g.ox,-g.oy,g.w,g.h};
        return 1;
    }
    int face=cdlb_orientation(g.pw,g.ph,g.dx,g.dy);
    if((face==2 && g.h==g.ph && g.ox>0 && right>0 && llabs(right-g.ox)<=1) ||
       (face==1 && g.w==g.pw && g.oy>0 && bottom>0 && llabs(bottom-g.oy)<=1)) {
        *out=(CdlbTarget){face,0,0,g.pw,g.ph};
        return 1;
    }
    snprintf(err,cap,"TE200 · нужна этикетка 75×120 мм. Лист %d×%d, печать %d×%d точек, %d×%d dpi.",
             g.w,g.h,g.pw,g.ph,g.dx,g.dy);
    return 0;
}

static void cdlb_rotate(const uint32_t *source, uint32_t *dest, int w, int h) {
    for(int y=0;y<h;y++)
        for(int x=0;x<w;x++) dest[x*h+h-1-y]=source[y*w+x];
}
/* BMP rows are 32-bit aligned and store the left pixel in the high bit.
   Width is a multiple of 32. The rendered page is already black/white. */
_Static_assert(CDLB_W % 32 == 0,"BMP rows require 4-byte alignment");
static void cdlb_mono(const uint32_t *src,unsigned char dst[CDLB_W/8]) {
    memset(dst,0,CDLB_W/8);
    for(int x=0;x<CDLB_W;x++)
        if(src[x]&0x80) dst[x/8]|=(unsigned char)(0x80u>>(x%8));
}
#endif
