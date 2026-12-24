#ifndef CDEK_TSC_LAYOUT_H
#define CDEK_TSC_LAYOUT_H
#include "../../src/cdek_label.h"

/* Design grid in dots. 120 × 75 mm in reading orientation, 8 dots/mm.
   The 4.75 mm quiet zone allows for hardware margins. */
enum { CDLB_W=960, CDLB_H=600, CDLB_M=38, CDLB_DIV=350,
       CDLB_SHIFT=880, CDLB_R=CDLB_W-CDLB_M, CDLB_B=CDLB_H-CDLB_M };
typedef int (*CdlbCell)(void *ctx, int x, int y, int w, int h,
                        int px, int bold, int vertical, int multi, const char *text);

static int cdlb_layout(const CdekLabel *v, CdlbCell draw, void *ctx) {
    char amount[32], from[32], to[32], shift[96];
    snprintf(amount,sizeof(amount),"%d шт.",v->qty);
    snprintf(from,sizeof(from),"[P%d]16%09d",10+v->format,v->first);
    snprintf(to,sizeof(to),"[P%d]16%09d",10+v->format,v->last);
    snprintf(shift,sizeof(shift),"Номер смены «%s»",v->shift);
    const char *left[]={"Артикул СДЭК Товара","Наименование Товара",
        "Данные о производителе","Кол-во в ГК, в штуках","Номер партии",
        "Дата производства","Упаковщик",v->packer,"Начало диапазона","Конец диапазона"};
    const char *right[]={v->sku,v->title,v->maker,amount,v->lot,v->date,
        "Контролер",v->inspector,from,to};
    const int heights[]={44,44,74,42,42,42,42,42,76,76};
    int y=CDLB_M;
    for(int row=0; row<10; row++) {
        int h=heights[row];
        if(!draw(ctx,CDLB_M,y,CDLB_DIV-CDLB_M,h,26,0,0,row==2,left[row])) return 0;
        if(!draw(ctx,CDLB_DIV,y,CDLB_SHIFT-CDLB_DIV,h,row>=8?48:26,
                 row<2 || row>=8,0,row==2,right[row])) return 0;
        y+=h;
    }
    return y==CDLB_B && draw(ctx,CDLB_SHIFT,CDLB_M,CDLB_R-CDLB_SHIFT,
                            CDLB_B-CDLB_M,26,1,1,0,shift);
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
