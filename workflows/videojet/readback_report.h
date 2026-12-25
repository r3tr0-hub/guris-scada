#ifndef VJ_READBACK_REPORT_H
#define VJ_READBACK_REPORT_H
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "miniz.h"

/* This ZIP is never an input to verification. Only the diagnostic worker's
   fixed filenames are used, never a path supplied by ZBC2. */
enum { VJ_REPORT_TEXT_MAX=16384, VJ_REPORT_DATA_MAX=65536, VJ_REPORT_ZIP_MAX=98304 };
static const char vj_report_mark[]="GurisSCADA.Videojet.AUTO.readback.v1";

static bool ciff_report_pack(const char *text,const unsigned char *data,size_t length,
                             void **out,size_t *size) {
    *out=NULL; *size=0;
    if (!text || !*text || strlen(text)>VJ_REPORT_TEXT_MAX) return false;
    mz_zip_archive z={0};
    if (!mz_zip_writer_init_heap(&z,0,0)) return false;
    bool ok=mz_zip_writer_add_mem_ex(&z,"report.txt",text,strlen(text),vj_report_mark,
        (mz_uint16)(sizeof vj_report_mark-1),MZ_BEST_SPEED,0,0);
    if (ok && data && length && length<=VJ_REPORT_DATA_MAX)
        ok=mz_zip_writer_add_mem(&z,"AUTO-Save.bin",data,length,MZ_BEST_SPEED);
    if (ok) ok=mz_zip_writer_finalize_heap_archive(&z,out,size);
    mz_zip_writer_end(&z);
    return ok && *out && *size && *size<=VJ_REPORT_ZIP_MAX;
}

/* Do not overwrite another ZIP that happens to have the same name.
   Inspect only bounded central-directory metadata, never extract the old ZIP. */
static bool ciff_report_owned(const void *p,size_t n) {
    mz_zip_archive z={0};
    if (!p || !n || n>VJ_REPORT_ZIP_MAX || !mz_zip_reader_init_mem(&z,p,n,0)) return false;
    mz_uint count=mz_zip_reader_get_num_files(&z);
    mz_zip_archive_file_stat s;
    bool ok=(count==1 || count==2) && mz_zip_reader_file_stat(&z,0,&s) &&
        !strcmp(s.m_filename,"report.txt") && s.m_uncomp_size && s.m_uncomp_size<=VJ_REPORT_TEXT_MAX &&
        s.m_comment_size==sizeof vj_report_mark-1 && !memcmp(s.m_comment,vj_report_mark,sizeof vj_report_mark-1);
    if (ok && count==2)
        ok=mz_zip_reader_file_stat(&z,1,&s) && !strcmp(s.m_filename,"AUTO-Save.bin") &&
            s.m_uncomp_size && s.m_uncomp_size<=VJ_REPORT_DATA_MAX;
    mz_zip_reader_end(&z);
    return ok;
}

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#include <stdio.h>
static bool ciff_report_target(const wchar_t *path,bool *replace) {
    *replace=false;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    BY_HANDLE_FILE_INFORMATION s;
    if (GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&s) &&
        !(s.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY)) &&
        s.nNumberOfLinks==1 && !s.nFileSizeHigh && s.nFileSizeLow && s.nFileSizeLow<=VJ_REPORT_ZIP_MAX) {
        DWORD got=0;
        void *bytes=malloc(s.nFileSizeLow);
        *replace=bytes && ReadFile(h,bytes,s.nFileSizeLow,&got,NULL) && got==s.nFileSizeLow &&
            ciff_report_owned(bytes,got);
        free(bytes);
    }
    CloseHandle(h);
    return *replace;
}

static bool write_ciff_report(const wchar_t *folder,const char *report,
                              const unsigned char *data,size_t length) {
    if (!folder || !*folder || wcslen(folder)>MAX_PATH-32 || !report ||
        strlen(report)>VJ_REPORT_TEXT_MAX || !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,report,-1,NULL,0))
        return false;
    wchar_t path[MAX_PATH],tmp[MAX_PATH];
    if (swprintf(path,MAX_PATH,L"%ls\\AUTO_read_last.zip",folder)<=0 ||
        swprintf(tmp,MAX_PATH,L"%ls\\vja-%08lx-%08lx.tmp",folder,GetCurrentProcessId(),GetTickCount())<=0)
        return false;
    HANDLE dir=CreateFileW(folder,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,NULL);
    if (dir==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION s;
    void *payload=NULL; size_t len=0;
    bool ok=GetFileInformationByHandle(dir,&s) && (s.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) &&
        !(s.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && ciff_report_pack(report,data,length,&payload,&len);
    if (ok) {
        HANDLE f=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        ok=f!=INVALID_HANDLE_VALUE;
        if (ok) {
            DWORD written=0;
            bool replace=false;
            ok=WriteFile(f,payload,(DWORD)len,&written,NULL) && written==len && FlushFileBuffers(f);
            if (!CloseHandle(f)) ok=false;
            /* Same directory, same volume. Never delete the previous report on failure. */
            if (ok) ok=ciff_report_target(path,&replace) &&
                MoveFileExW(tmp,path,MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0));
            if (!ok) DeleteFileW(tmp);
        }
    }
    mz_free(payload);
    CloseHandle(dir);
    return ok;
}
#endif
#endif
