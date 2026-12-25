#ifndef CDEK_TSC_RENDER_H
#define CDEK_TSC_RENDER_H
#include "layout.h"

typedef struct {
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ original;
    uint32_t *pixels;
    BITMAPINFO info;
} CdlbPage;

static void cdlb_free_page(CdlbPage *p) {
    if(p->dc && p->original) SelectObject(p->dc,p->original);
    if(p->bmp) DeleteObject(p->bmp);
    if(p->dc) DeleteDC(p->dc);
    memset(p,0,sizeof(*p));
}
static int cdlb_page(CdlbPage *p,int w,int h) {
    memset(p,0,sizeof(*p));
    BITMAPINFOHEADER *bi=&p->info.bmiHeader;
    bi->biSize=sizeof(*bi); bi->biWidth=w; bi->biHeight=-h;
    bi->biPlanes=1; bi->biBitCount=32; bi->biCompression=BI_RGB;
    bi->biSizeImage=(DWORD)(4*w*h);
    bi->biXPelsPerMeter=bi->biYPelsPerMeter=8000;
    p->dc=CreateCompatibleDC(NULL);
    if(!p->dc) return 0;
    p->bmp=CreateDIBSection(p->dc,&p->info,DIB_RGB_COLORS,(void **)&p->pixels,NULL,0);
    if(p->bmp && (p->original=SelectObject(p->dc,p->bmp))!=NULL &&
       SetBkMode(p->dc,TRANSPARENT) && PatBlt(p->dc,0,0,w,h,WHITENESS)) return 1;
    cdlb_free_page(p);
    return 0;
}

/* Fit full strings, never use ellipses or silently truncate the number.
   DrawText with DT_CALCRECT may widen the rect on unbreakable words.
   Insist the measured extent fits in both directions. */
static int cdlb_text_fit(HDC dc,int x,int y,int w,int h,int px,int bold,
                         int inverted,int multi,const char *text) {
    wchar_t ws[512];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,ws,512)) return 0;
    UINT flags=DT_NOPREFIX | (multi?DT_WORDBREAK:DT_SINGLELINE);
    if(SetTextColor(dc,inverted?RGB(255,255,255):RGB(0,0,0))==CLR_INVALID) return 0;
    for(int size=px;size>=16;size--) {
        HFONT font=CreateFontW(-size,0,0,0,bold?FW_BOLD:FW_NORMAL,0,0,0,
               DEFAULT_CHARSET,OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,
               DEFAULT_PITCH|FF_SWISS,L"Arial");
        if(!font) return 0;
        HGDIOBJ prev=SelectObject(dc,font);
        if(!prev) { DeleteObject(font); return 0; }
        RECT r={0,0,w,h};
        int ok=DrawTextW(dc,ws,-1,&r,flags|DT_CALCRECT)>0;
        int fits=ok && r.right<=w && r.bottom<=h;
        if(fits) {
            RECT dest={x,y+(h-r.bottom)/2,x+w,y+h};
            ok=DrawTextW(dc,ws,-1,&dest,flags)>0;
        }
        SelectObject(dc,prev);
        DeleteObject(font);
        if(!ok || fits) return ok;
    }
    return 0;
}
static int cdlb_cell(void *ctx,int x,int y,int w,int h,int px,int bold,
                     int style,int multi,const char *text) {
    CdlbPage *p=(CdlbPage *)ctx;
    if(style==CDLB_BANNER)
        return PatBlt(p->dc,x,y,w,h,BLACKNESS) &&
               cdlb_text_fit(p->dc,x+8,y+3,w-16,h-6,px,bold,1,0,text);
    if(style==CDLB_VERTICAL) {
        CdlbPage band;
        if(!cdlb_page(&band,h,w)) return 0;
        int ok=PatBlt(band.dc,0,0,h,w,BLACKNESS) &&
               cdlb_text_fit(band.dc,16,2,h-32,w-4,px,bold,1,0,text) && GdiFlush();
        if(ok) {
            for(int i=0;i<h;i++)
                for(int j=0;j<w;j++)
                    p->pixels[(y+i)*CDLB_W+x+j]=band.pixels[(w-1-j)*h+i];
        }
        cdlb_free_page(&band);
        return ok;
    }
    return PatBlt(p->dc,x,y,w,2,BLACKNESS) &&
           PatBlt(p->dc,x,y,2,h,BLACKNESS) &&
           (y+h!=CDLB_B || PatBlt(p->dc,x,y+h-2,w,2,BLACKNESS)) &&
           cdlb_text_fit(p->dc,x+8,y+3,w-16,h-6,px,bold,0,multi,text);
}
static int cdlb_render(const CdekLabel *v,CdlbKind kind,CdlbPage *p,char *err,size_t cap) {
    if(!cdlb_validate(v,err,cap)) return 0;
    if(!cdlb_range(v,kind))
        return cdlb_fail(err,cap,"Проверьте тестовый диапазон 000012345–000012354 и количество 10.");
    if(!cdlb_page(p,CDLB_W,CDLB_H))
        return cdlb_fail(err,cap,"Не удалось выделить растр этикетки.");
    if(cdlb_layout(v,kind,cdlb_cell,p) && GdiFlush()) return 1;
    cdlb_free_page(p);
    return cdlb_fail(err,cap,"Не удалось отрисовать этикетку. Проверьте длину полей и шрифт Arial.");
}

/* Write in reading orientation even if the driver needs a rotated copy. */
static int cdlb_preview(const CdekLabel *v,CdlbKind kind,const char *path,char *err,size_t cap) {
    wchar_t filename[2600],tmp[2620];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,filename,2600))
        return cdlb_fail(err,cap,"Путь к изображению этикетки слишком длинный.");
    swprintf(tmp,2620,L"%ls.tmp",filename);
    CdlbPage page;
    if(!cdlb_render(v,kind,&page,err,cap)) return 0;
    BITMAPFILEHEADER f={0};
    BITMAPINFOHEADER bi=page.info.bmiHeader;
    const RGBQUAD colors[2]={{0,0,0,0},{255,255,255,0}};
    unsigned char row[CDLB_W/8];
    bi.biBitCount=1;
    bi.biHeight=CDLB_H;
    bi.biSizeImage=sizeof(row)*CDLB_H;
    bi.biClrUsed=bi.biClrImportant=2;
    f.bfType=0x4D42;
    f.bfOffBits=sizeof(f)+sizeof(bi)+sizeof(colors);
    f.bfSize=f.bfOffBits+bi.biSizeImage;
    FILE *stream=_wfopen(tmp,L"wb");
    int ok=stream && fwrite(&f,1,sizeof(f),stream)==sizeof(f) &&
        fwrite(&bi,1,sizeof(bi),stream)==sizeof(bi) &&
        fwrite(colors,1,sizeof(colors),stream)==sizeof(colors);
    for(int y=CDLB_H-1; y>=0 && ok; y--) {
        cdlb_mono(page.pixels+y*CDLB_W,row);
        ok=fwrite(row,1,sizeof(row),stream)==sizeof(row);
    }
    if(stream && fclose(stream)) ok=0;
    cdlb_free_page(&page);
    if(ok && MoveFileExW(tmp,filename,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return 1;
    DeleteFileW(tmp);
    return cdlb_fail(err,cap,"Не удалось сохранить предпросмотр этикетки.");
}
#endif
