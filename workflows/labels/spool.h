#ifndef CDEK_TSC_SPOOL_H
#define CDEK_TSC_SPOOL_H
#include "render.h"
#include <winspool.h>
#include <stddef.h>

/* Enumerate local installed queues, not arbitrary remote names supplied by a
   user. Opening a printer and calling the driver may block: child only. */
static int cdlb_supported(const PRINTER_INFO_2W *p) {
    if(!p->pPrinterName || !*p->pPrinterName || *p->pPrinterName==L'\\' ||
       !p->pPortName || !*p->pPortName || *p->pPortName==L'\\' || wcschr(p->pPortName,L',') ||
       !(p->Attributes&PRINTER_ATTRIBUTE_LOCAL) ||
       !_wcsicmp(p->pPortName,L"FILE:") || !_wcsicmp(p->pPortName,L"PORTPROMPT:") ||
       !_wcsicmp(p->pPortName,L"NUL:") || !_wcsicmp(p->pPortName,L"NUL")) return 0;
    return cdlb_te200(p->pDriverName);
}
static PRINTER_INFO_2W *cdlb_enum(DWORD *count,char *err,size_t cap) {
    DWORD bytes=0;
    *count=0;
    if(!EnumPrintersW(PRINTER_ENUM_LOCAL,NULL,2,NULL,0,&bytes,count) &&
         GetLastError()!=ERROR_INSUFFICIENT_BUFFER) goto failed;
    if(bytes>32u*1024u*1024u) goto failed;
    PRINTER_INFO_2W *p=calloc(1,bytes?bytes:sizeof(*p));
    if(!p) goto failed;
    if(!bytes || EnumPrintersW(PRINTER_ENUM_LOCAL,NULL,2,(LPBYTE)p,bytes,&bytes,count)) return p;
    free(p);
failed:
    cdlb_fail(err,cap,"Не удалось получить очереди принтеров. Проверьте службу печати Windows.");
    return NULL;
}
static int cdlb_queues(Buffer *b,char *err,size_t cap) {
    DWORD count=0;
    PRINTER_INFO_2W *p=cdlb_enum(&count,err,cap);
    if(!p) return 0;
    bf(b,"[");
    int emitted=0;
    for(DWORD i=0;i<count;i++) {
        char name[256];
        if(!cdlb_supported(&p[i]) || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,
             p[i].pPrinterName,-1,name,sizeof(name),NULL,NULL)) continue;
        if(emitted++) bf(b,",");
        bj(b,name);
    }
    bf(b,"]");
    free(p);
    if(b->failed) return cdlb_fail(err,cap,"Список очередей TE200 слишком длинный.");
    return 1;
}
static int cdlb_ready(const PRINTER_INFO_2W *p,char *err,size_t cap) {
    if((p->Attributes & PRINTER_ATTRIBUTE_WORK_OFFLINE) ||
       (p->Status & (PRINTER_STATUS_OFFLINE|PRINTER_STATUS_NOT_AVAILABLE|PRINTER_STATUS_PAUSED)))
        return cdlb_fail(err,cap,"Очередь TE200 приостановлена или принтер недоступен.");
    if(p->Status & (PRINTER_STATUS_PAPER_JAM|PRINTER_STATUS_PAPER_OUT|
                    PRINTER_STATUS_PAPER_PROBLEM|PRINTER_STATUS_DOOR_OPEN|PRINTER_STATUS_NO_TONER))
        return cdlb_fail(err,cap,"Проверьте этикетки, риббон и крышку TE200.");
    if(p->Status & (PRINTER_STATUS_ERROR|PRINTER_STATUS_PENDING_DELETION|
                    PRINTER_STATUS_MANUAL_FEED|PRINTER_STATUS_OUTPUT_BIN_FULL|
                    PRINTER_STATUS_PAGE_PUNT|PRINTER_STATUS_USER_INTERVENTION|
                    PRINTER_STATUS_OUT_OF_MEMORY|PRINTER_STATUS_SERVER_UNKNOWN))
        return cdlb_fail(err,cap,"Windows сообщает об ошибке TE200. Проверьте очередь печати.");
    return 1;
}
static HDC cdlb_open(const wchar_t *printer,char *err,size_t cap) {
    DWORD count=0;
    PRINTER_INFO_2W *p=cdlb_enum(&count,err,cap);
    if(!p) return NULL;
    int found=0,ready=0;
    for(DWORD i=0;i<count;i++)
        if(cdlb_supported(&p[i]) && !wcscmp(printer,p[i].pPrinterName)) {
            found=1;
            ready=cdlb_ready(&p[i],err,cap);
            break;
        }
    free(p);
    if(!found) cdlb_fail(err,cap,"Выбранная локальная очередь TSC TE200 не найдена.");
    if(!ready) return NULL;
    HANDLE h=NULL;
    HDC dc=NULL;
    if(OpenPrinterW((LPWSTR)printer,&h,NULL)) {
        LONG bytes=DocumentPropertiesW(NULL,h,(LPWSTR)printer,NULL,NULL,0);
        if(bytes>=(LONG)sizeof(DEVMODEW) && bytes<4*1024*1024) {
            DEVMODEW *mode=calloc(1,(size_t)bytes);
            if(mode && DocumentPropertiesW(NULL,h,(LPWSTR)printer,mode,NULL,DM_OUT_BUFFER)==IDOK &&
               mode->dmSize>=offsetof(DEVMODEW,dmCopies)+sizeof(mode->dmCopies) &&
               (LONG)mode->dmSize+mode->dmDriverExtra<=bytes) {
                mode->dmFields|=DM_COPIES;
                mode->dmCopies=1;
                /* Validate this job's copy count without changing printer defaults. */
                if(DocumentPropertiesW(NULL,h,(LPWSTR)printer,mode,mode,DM_IN_BUFFER|DM_OUT_BUFFER)==IDOK &&
                   (!(mode->dmFields&DM_COPIES) || mode->dmCopies==1))
                    dc=CreateDCW(L"WINSPOOL",printer,NULL,mode);
            }
            free(mode);
        }
        ClosePrinter(h);
    }
    if(!dc) cdlb_fail(err,cap,"Проверьте драйвер TSC TE200 и настройку «1 копия» в Windows.");
    return dc;
}
static int cdlb_print(const CdekLabel *v,CdlbKind kind,int submit,unsigned *id,char *err,size_t cap) {
    *id=0;
    wchar_t queue[256];
    if(!v || !cdlb_text(v->printer,sizeof(v->printer)) ||
       !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,v->printer,-1,queue,256))
        return cdlb_fail(err,cap,"Выберите очередь TE200.");
    CdlbPage page;
    if(!cdlb_render(v,kind,&page,err,cap)) return 0;
    HDC dc=cdlb_open(queue,err,cap);
    int ok=0;
    uint32_t *rotated=NULL;
    if(!dc) goto done;
    int w=GetDeviceCaps(dc,PHYSICALWIDTH),h=GetDeviceCaps(dc,PHYSICALHEIGHT);
    int dx=GetDeviceCaps(dc,LOGPIXELSX),dy=GetDeviceCaps(dc,LOGPIXELSY);
    int ox=GetDeviceCaps(dc,PHYSICALOFFSETX),oy=GetDeviceCaps(dc,PHYSICALOFFSETY);
    int orientation=cdlb_orientation(w,h,dx,dy);
    if(!orientation) {
        cdlb_fail(err,cap,"Задайте в драйвере TE200 этикетку 75 × 120 мм и 203 dpi.");
        goto done;
    }
    int right=w-ox-GetDeviceCaps(dc,HORZRES), bottom=h-oy-GetDeviceCaps(dc,VERTRES);
    if(ox<0 || oy<0 || ox>30 || oy>30 || right<0 || bottom<0 || right>30 || bottom>30) {
        cdlb_fail(err,cap,"Поля печати обрезают этикетку. Проверьте смещение носителя.");
        goto done;
    }
    int rw=CDLB_W,rh=CDLB_H;
    BITMAPINFO info=page.info;
    uint32_t *dots=page.pixels;
    if(orientation==2) {
        rotated=malloc(info.bmiHeader.biSizeImage);
        if(!rotated) {
            cdlb_fail(err,cap,"Не хватает памяти для поворота этикетки.");
            goto done;
        }
        cdlb_rotate(dots,rotated,rw,rh);
        dots=rotated;
        rw=CDLB_H; rh=CDLB_W;
        info.bmiHeader.biWidth=rw; info.bmiHeader.biHeight=-rh;
    }
    /* Preflight performs all deterministic checks before the parent reserves
       an immutable label, without starting a print job. */
    if(submit!=1) { ok=1; goto done; }
    DOCINFOW doc={0};
    doc.cbSize=sizeof(doc);
    doc.lpszDocName=kind==CDLB_AUTO?L"SCADA CDEK TEST AUTO":
                    kind==CDLB_DEMO?L"SCADA CDEK TEST TE200":L"SCADA CDEK";
    int job=StartDocW(dc,&doc);
    if(job<=0) {
        cdlb_fail(err,cap,"Windows не приняла задание в очередь TE200.");
        goto done;
    }
    *id=(unsigned)job;
    int started=StartPage(dc)>0;
    int lines=0;
    if(started && SetStretchBltMode(dc,COLORONCOLOR))
        lines=StretchDIBits(dc,-ox,-oy,w,h,0,0,rw,rh,dots,&info,DIB_RGB_COLORS,SRCCOPY);
    if(!started || lines<=0 || EndPage(dc)<=0) {
        AbortDoc(dc);
    } else if(EndDoc(dc)>0) {
        ok=1;
    }
    if(!ok) cdlb_fail(err,cap,"Результат не подтверждён. Сверьте выход принтера и очередь перед повтором.");
done:
    if(dc) DeleteDC(dc);
    free(rotated);
    cdlb_free_page(&page);
    return ok;
}
#endif
