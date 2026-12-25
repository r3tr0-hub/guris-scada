/* One request per x86 process. The SCADA parent enforces an independent
   deadline. No device writes are replayed, even if an ACK is lost.

   Interfaces, slot byte offsets and preview parameters follow the previously
   tested client r3tr0-hub/videojet-dataflex-6330/windows/src/NativeClient.cs
   and windows/docs/abi_contracts.json (CLARiTYConfig x86). */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <ole2.h>
#include <bcrypt.h>
#include <wchar.h>
#include <limits.h>
#include "model.h"
#include "auto_readback.h"
#include "readback_report.h"
#include "params.h"

_Static_assert(sizeof(void*)==4,"ZBC2 must be hosted in a 32-bit process");
#define VJ_FILE_LIMIT (16*1024*1024)
#define COUNT(x) (sizeof(x)/sizeof *(x))
#define VCALL(obj,offset,type) ((type)(*(void***)(obj))[(offset)/4])
#define RELEASE(p) do { if (p) IUnknown_Release((IUnknown*)(p)); } while(0)
typedef HRESULT (WINAPI *GetClass)(REFCLSID,REFIID,void**);
typedef HRESULT (WINAPI *SetTcp)(void*,BSTR,LONG);
typedef HRESULT (WINAPI *GetInt)(void*,LONG*);
typedef HRESULT (WINAPI *GetShort)(void*,SHORT*);
typedef HRESULT (WINAPI *GetString)(void*,BSTR*);
typedef HRESULT (WINAPI *GetDate)(void*,DATE*);
typedef HRESULT (WINAPI *GetItem)(void*,LONG,void**);
typedef HRESULT (WINAPI *InfoReq)(void*,SHORT,LONG*,void*,LONG*);
typedef HRESULT (WINAPI *XmlReq)(void*,BSTR,void*,LONG*);
typedef HRESULT (WINAPI *CiffReq)(void*,BSTR,LONG,void*,LONG*);
typedef HRESULT (WINAPI *BmpReq)(void*,BSTR,LONG,SHORT,SHORT,SHORT,void*,LONG*);
typedef HRESULT (WINAPI *SaveFile)(void*,BSTR);
typedef HRESULT (WINAPI *Upload)(void*,LONG,BSTR,BSTR,void*,LONG*);
typedef HRESULT (WINAPI *SelectJob)(void*,BSTR,LONG,LONG,SHORT,BYTE*,void*,LONG*);

static GUID clsid_master,iid_master,iid_response,iid_error,iid_progress;
static GUID iid_info,iid_xml,iid_file,iid_missing,iid_tag,iid_status,iid_counts,iid_job;
static bool ids(void) {
#define VJ_ID(id,s) if (FAILED(CLSIDFromString(L"{" L##s L"}",&id))) return false
    VJ_ID(clsid_master,"c2545583-3cdd-4370-9f5c-40a3c838edcd");
    VJ_ID(iid_master,"65fe7e6e-6373-470a-b15f-7369171878a3");
    VJ_ID(iid_response,"0fd14bed-f388-49cf-bb37-4fbe3889793e");
    VJ_ID(iid_error,"30b58696-a83c-4a1d-a87f-f923c16e5d41");
    VJ_ID(iid_progress,"1c03f20e-07a9-4254-bbe4-ccced0649c8f");
    VJ_ID(iid_info,"016827a4-422d-483b-9b3f-323557fdfa11");
    VJ_ID(iid_xml,"69fe9248-7f94-405e-9c58-6c57f0b30ce2");
    VJ_ID(iid_file,"456a427e-5a2b-41cb-9dcb-66bb8399e6b0");
    VJ_ID(iid_missing,"8352f878-e0ce-40fa-a357-49c660250f7b");
    VJ_ID(iid_tag,"9ea3599c-164c-4f0b-95d6-89e468be6369");
    VJ_ID(iid_status,"8508eac2-f58a-4d66-a6e3-4ee3b032a9f0");
    VJ_ID(iid_counts,"d5da9a73-fece-48f6-8c9b-8911ae631b5c");
    VJ_ID(iid_job,"2443df83-9788-4e1a-8e27-eb04cbd8013c");
#undef VJ_ID
    return true;
}

static wchar_t base[MAX_PATH],dll_path[MAX_PATH],folder[MAX_PATH],tmp_path[MAX_PATH],bmp_path[MAX_PATH];
static VjInfo observed;
static VjParams live;
static char error[512]="";
static bool fields_sent=false, has_preview=false, file_verified=false;
static bool fail(const char *text) {
    if (!*error) snprintf(error,sizeof error,"%s",text);
    return false;
}
static bool check(HRESULT hr,const char *action) {
    if (SUCCEEDED(hr)) return true;
    if (!*error) snprintf(error,sizeof error,"%s (HRESULT 0x%08lx)",action,(unsigned long)hr);
    return false;
}

static bool paths(void) {
    DWORD n=GetModuleFileNameW(NULL,base,COUNT(base));
    if (!n || n>=COUNT(base)-70) return false;
    wchar_t *end=wcsrchr(base,L'\\');
    if (!end) return false;
    *end=0;
    wcscpy(dll_path,base); wcscat(dll_path,L"\\ZBC2.dll");
    wchar_t raw[MAX_PATH];
    wcscpy(raw,base); wcscat(raw,L"\\..\\..\\local\\cdek");
    n=GetFullPathNameW(raw,COUNT(folder),folder,NULL);
    if (!n || n>=COUNT(folder)-32) return false;
    wcscpy(bmp_path,folder); wcscat(bmp_path,L"\\preview.bmp");
    return true;
}

static bool file_digest(HANDLE f,char hex[65]) {
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_HASH_HANDLE hash=NULL;
    bool ok=false;
    BYTE block[8192],digest[32];
    LARGE_INTEGER size,start={0};
    if (!GetFileSizeEx(f,&size) || size.QuadPart<=0 || size.QuadPart>VJ_FILE_LIMIT ||
        !SetFilePointerEx(f,start,NULL,FILE_BEGIN) ||
        BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0 ||
        BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0)<0) goto finish;
    for (;;) {
        DWORD got;
        if (!ReadFile(f,block,sizeof block,&got,NULL)) goto finish;
        if (!got) break;
        if (BCryptHashData(hash,block,got,0)<0) goto finish;
    }
    if (BCryptFinishHash(hash,digest,sizeof digest,0)<0) goto finish;
    for (unsigned i=0;i<32;++i) snprintf(hex+i*2,3,"%02x",(unsigned)digest[i]);
    ok=true;
finish:
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
static bool file_hash(HANDLE f,const char *expected) {
    char hex[65];
    return file_digest(f,hex) && !strcmp(hex,expected);
}
/* Return the locked file, no delete/share-write during hash and loading. */
static HANDLE verified_dll(void) {
    HANDLE f=CreateFileW(dll_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,NULL);
    if (f!=INVALID_HANDLE_VALUE && !file_hash(f,VJ_HASH)) { CloseHandle(f); return INVALID_HANDLE_VALUE; }
    return f;
}

static void *qi(void *p, REFIID iface) {
    IUnknown *obj=p;
    void *result=NULL;
    if (obj && SUCCEEDED(IUnknown_QueryInterface(obj,iface,&result))) return result;
    return NULL;
}
static bool get_int(void *p,int offset,LONG *v) {
    return p && SUCCEEDED(VCALL(p,offset,GetInt)(p,v));
}
static bool get_text(void *p,int offset,char *dest,int capacity) {
    BSTR s=NULL;
    bool ok=p && SUCCEEDED(VCALL(p,offset,GetString)(p,&s)) &&
        (!s || SysStringLen(s)==wcslen(s)) && utf8(dest,capacity,s);
    SysFreeString(s);
    return ok;
}

static bool read_tag(void *obj,VjInfo *info) {
    LONG id;
    void *tag=qi(obj,&iid_tag);
    bool ok=get_int(tag,12,&id);
    RELEASE(tag);
    if (!ok) return false;
    LONG a,b;
    SHORT fault;
    DATE selected;
    switch (id) {
        case 1:
            tag=qi(obj,&iid_status);
            ok=get_int(tag,16,&a) && SUCCEEDED(VCALL(tag,24,GetShort)(tag,&fault)) &&
                get_text(tag,28,info->fault,sizeof info->fault);
            if (ok) { info->has_state=true; info->flags=(uint32_t)a; info->fault_type=fault; }
            break;
        case 2:
            tag=qi(obj,&iid_counts);
            ok=get_int(tag,16,&a) && get_int(tag,20,&b);
            if (ok) { info->has_counts=true; info->batch=(uint32_t)a; info->total=(uint32_t)b; }
            break;
        case 3: case 8:
            tag=qi(obj,&iid_job);
            ok=get_text(tag,16,info->name,sizeof info->name) &&
                SUCCEEDED(VCALL(tag,28,GetDate)(tag,&selected));
            if (ok) {
                info->has_job=true;
                /* Retain the raw tag for diagnostics and conflict checks.
                   On KP4 it contains zeroes even for a limited job. */
                info->has_allocation=get_int(tag,20,&a) && get_int(tag,24,&b);
                if (info->has_allocation) { info->job_flags=(uint32_t)a; info->remaining=(uint32_t)b; }
                if (selected>0 && selected<3000000)
                    snprintf(info->selected,sizeof info->selected,"%.17g",selected);
            }
            break;
        default: return true;
    }
    RELEASE(tag);
    return ok;
}
static bool read_info(void *p,VjInfo *info) {
    LONG n=0;
    if (!get_int(p,12,&n) || n<1 || n>1024) return false;
    for (LONG i=0; i<n; ++i) {
        void *tag=NULL;
        if (FAILED(VCALL(p,16,GetItem)(p,i,&tag))) return false;
        bool ok=read_tag(tag,info);
        RELEASE(tag);
        if (!ok) return false;
    }
    return info->has_state && info->has_counts && info->has_job;
}

/* One request per process. Keep the actual Save bytes for a local diagnostic
   only if the expected CIFF name and type were both verified. */
static struct {
    bool requested, received, exact_name, upload_called, selection_called;
    HRESULT request_hr, size_hr, name_hr, save_hr, upload_hr, select_hr;
    DWORD win_error, actual;
    LONG declared;
    char sha[65], body_sha[65], size_error[150];
    AutoHeader header;
    BYTE bytes[VJ_AUTO_MAX];
} audit={.request_hr=E_PENDING,.size_hr=E_PENDING,.name_hr=E_PENDING,.save_hr=E_PENDING,
    .upload_hr=E_PENDING,.select_hr=E_PENDING,.declared=-1};

static bool digest_bytes(BYTE *bytes,DWORD n,char hex[65]) {
    BYTE digest[32];
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_HASH_HANDLE hash=NULL;
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)>=0 &&
        BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0)>=0 &&
        BCryptHashData(hash,bytes,n,0)>=0 &&
        BCryptFinishHash(hash,digest,sizeof digest,0)>=0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    if (!ok) return false;
    for (unsigned i=0;i<32;++i) snprintf(hex+i*2,3,"%02x",(unsigned)digest[i]);
    return true;
}

static const char *check_ciff(void *p) {
    if (!audit.requested || audit.received) return "Неожиданный ответ CIFF";
    audit.received=true;
    /* Use the same accessor order as Check_AUTO.exe on KP4. */
    audit.size_hr=VCALL(p,16,GetInt)(p,&audit.declared);
    BSTR remote=NULL;
    audit.name_hr=VCALL(p,20,GetString)(p,&remote);
    const wchar_t filename[]=L"CDEK_code128_AUTO.ciff";
    audit.exact_name=audit.name_hr==S_OK && remote &&
        SysStringLen(remote)==COUNT(filename)-1 && !wcscmp(remote,filename);
    SysFreeString(remote);
    if (!audit.exact_name) return "Videojet не подтвердил имя CDEK_code128_AUTO.ciff";
    if (audit.size_hr!=S_OK) {
        snprintf(audit.size_error,sizeof audit.size_error,
            "ZBC2 не сообщила размер CIFF (0x%08lx)",(unsigned long)audit.size_hr);
        return audit.size_error;
    }
    if (audit.declared<=0 || audit.declared>VJ_AUTO_MAX) {
        snprintf(audit.size_error,sizeof audit.size_error,
            "Недопустимый размер ответа CIFF (%ld байт)",audit.declared);
        return audit.size_error;
    }
    if (!*tmp_path) return "Не задан временный файл для сверки AUTO";
    BSTR name=SysAllocString(tmp_path);
    audit.save_hr=name?VCALL(p,28,SaveFile)(p,name):E_OUTOFMEMORY;
    SysFreeString(name);
    if (audit.save_hr!=S_OK) return "ZBC2 не сохранила ответ CIFF в Windows";
    HANDLE f=CreateFileW(tmp_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (f==INVALID_HANDLE_VALUE) {
        audit.win_error=GetLastError();
        return "Windows не открыла временный CIFF";
    }
    BY_HANDLE_FILE_INFORMATION stat;
    DWORD got=0;
    bool ok=GetFileType(f)==FILE_TYPE_DISK && GetFileInformationByHandle(f,&stat) &&
        !(stat.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
        stat.nNumberOfLinks==1 && !stat.nFileSizeHigh && stat.nFileSizeLow>0 &&
        stat.nFileSizeLow<=sizeof audit.bytes &&
        ReadFile(f,audit.bytes,stat.nFileSizeLow,&got,NULL) && got==stat.nFileSizeLow;
    if (!ok) audit.win_error=GetLastError();
    CloseHandle(f);
    if (!ok) return "Не удалось безопасно прочитать временный CIFF";
    audit.actual=got;
    if (!digest_bytes(audit.bytes,got,audit.sha)) return "Ошибка контрольной суммы CIFF";
    if (got!=(DWORD)audit.declared) {
        snprintf(audit.size_error,sizeof audit.size_error,
            "Размер CIFF расходится. ZBC2 %ld байт, в файле %lu",audit.declared,(unsigned long)got);
        return audit.size_error;
    }
    if (!auto_header(audit.bytes,got,&audit.header)) return "Неизвестный заголовок CIFF";
    size_t off=audit.header.body_at;
    if (!digest_bytes(audit.bytes+off,got-(DWORD)off,audit.body_sha))
        return "Ошибка контрольной суммы макета AUTO";
    if (!auto_body_match(audit.body_sha)) return "Содержимое макета AUTO отличается от эталона";
    return NULL;
}

static bool check_bmp(void *p) {
    LONG size;
    if (!*tmp_path || !get_int(p,16,&size) ||
        size<54 || size>VJ_FILE_LIMIT) return false;
    BSTR name=SysAllocString(tmp_path);
    bool ok=name && SUCCEEDED(VCALL(p,28,SaveFile)(p,name));
    SysFreeString(name);
    if (!ok) return false;
    HANDLE f=CreateFileW(tmp_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (f==INVALID_HANDLE_VALUE) return false;
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    DWORD got;
    ok=GetFileSize(f,NULL)==(DWORD)size &&
        ReadFile(f,&fh,sizeof fh,&got,NULL) && got==sizeof fh &&
        ReadFile(f,&ih,sizeof ih,&got,NULL) && got==sizeof ih &&
        fh.bfType==0x4d42 && fh.bfSize==(DWORD)size && fh.bfOffBits>=54 &&
        fh.bfOffBits<(DWORD)size && ih.biSize>=40 && ih.biWidth>0 && ih.biWidth<=8192 &&
        ih.biHeight!=0 && ih.biHeight>=-8192 && ih.biHeight<=8192 && ih.biPlanes==1;
    CloseHandle(f);
    return ok;
}

#include "replies.h"
static ReplyWindow replies;
static CRITICAL_SECTION mutex;
static volatile LONG monitor_refs=1;
static void *response_object, *progress_object;
static void begin_reply(int kind) {
    EnterCriticalSection(&mutex);
    reply_begin(&replies,kind);
    LeaveCriticalSection(&mutex);
}
static ULONG WINAPI on_add(void *self) { (void)self; return InterlockedIncrement(&monitor_refs); }
static ULONG WINAPI on_release(void *self) { (void)self; return InterlockedDecrement(&monitor_refs); }
static HRESULT WINAPI on_query(void *self,REFIID iid,void **result) {
    if (!result) return E_POINTER;
    *result=NULL;
    if (IsEqualIID(iid,&IID_IUnknown) || IsEqualIID(iid,&iid_response) || IsEqualIID(iid,&iid_error))
        *result=&response_object;
    else if (IsEqualIID(iid,&iid_progress)) *result=&progress_object;
    else return E_NOINTERFACE;
    on_add(self);
    return S_OK;
}
static HRESULT WINAPI on_progress(void *self,LONG id,double percent) {
    (void)self; (void)id; (void)percent;
    return S_OK;
}
static HRESULT WINAPI on_error(void *self,LONG id) {
    (void)self;
    EnterCriticalSection(&mutex);
    Reply *r=reply_lookup(&replies,id);
    if (r) strcpy(r->problem,"Потеря связи с Videojet");
    LeaveCriticalSection(&mutex);
    return S_OK;
}
static HRESULT WINAPI on_protocol(void *self,LONG id,LONG reason) {
    (void)self;
    EnterCriticalSection(&mutex);
    Reply *r=reply_lookup(&replies,id);
    if (r) snprintf(r->problem,sizeof r->problem,"Принтер отклонил запрос (код %ld)",reason);
    LeaveCriticalSection(&mutex);
    return S_OK;
}
static HRESULT WINAPI on_ack(void *self,LONG id) {
    (void)self;
    EnterCriticalSection(&mutex);
    Reply *r=reply_lookup(&replies,id);
    if (r) r->seen|=ACK;
    LeaveCriticalSection(&mutex);
    return S_OK;
}
static HRESULT WINAPI on_message(void *self,LONG id,REFIID iid,void *msg) {
    (void)self;
    VjInfo info={0};
    VjParams params;
    reset_params(&params);
    if (!iid || !msg) return E_POINTER;
    /* Do not call into COM while holding the mutex. Claim the payload first,
       especially for file messages, whose Save method has side effects. */
    EnterCriticalSection(&mutex);
    unsigned generation=replies.generation;
    int expected=replies.expected;
    Reply *r=reply_lookup(&replies,id);
    if (r && IsEqualIID(iid,&iid_missing)) strcpy(r->problem,"Принтер не нашёл файл");
    bool accept=r && !*r->problem && !r->reading && !(r->seen & ~ACK);
    if (accept) r->reading=true;
    LeaveCriticalSection(&mutex);
    if (!accept) return S_OK;
    const char *ciff_problem=NULL;
    int kind=0;
    bool ok=false;
    void *obj=qi(msg,iid);
    if (obj && IsEqualIID(iid,&iid_info)) {
        kind=INFO;
        ok=read_info(obj,&info);
    } else if (obj && IsEqualIID(iid,&iid_xml)) {
        kind=XML;
        BSTR xml=NULL;
        ok=SUCCEEDED(VCALL(obj,12,GetString)(obj,&xml)) && parse_params(xml,&params);
        SysFreeString(xml);
    } else if (obj && IsEqualIID(iid,&iid_file)) {
        LONG type;
        if (get_int(obj,12,&type) && (type==1 || type==3)) {
            kind=type==1?CIFF:BMP;
            if (kind==CIFF && expected==CIFF) {
                ciff_problem=check_ciff(obj);
                ok=ciff_problem==NULL;
            } else if (kind==BMP && expected==BMP) ok=check_bmp(obj);
        }
    }
    RELEASE(obj);
    EnterCriticalSection(&mutex);
    r=generation==replies.generation?reply_lookup(&replies,id):NULL;
    if (r) {
        r->reading=false;
        if (ciff_problem) snprintf(r->problem,sizeof r->problem,"%s",ciff_problem);
        else if (!ok || kind!=expected) strcpy(r->problem,"Не удалось проверить ответ Videojet");
        else {
            if (kind==INFO) r->info=info;
            if (kind==XML) r->params=params;
            r->seen|=kind;
        }
    }
    LeaveCriticalSection(&mutex);
    return S_OK;
}
static void *response_vtable[]={on_query,on_add,on_release,on_error,on_protocol,on_ack,on_message};
static void *progress_vtable[]={on_query,on_add,on_release,on_progress};

static void pump(DWORD ms) {
    ULONGLONG until=GetTickCount64()+ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    } while (GetTickCount64()<until);
}
static bool wait_for(LONG id,int kind,DWORD timeout) {
    ULONGLONG until=GetTickCount64()+timeout;
    for (;;) {
        EnterCriticalSection(&mutex);
        Reply *r=reply_bind(&replies,id,kind);
        bool complete=reply_ready(&replies,r);
        if (!r) fail("Не удалось сопоставить ответ Videojet с текущим запросом");
        else if (*r->problem) fail(r->problem);
        else if (complete) {
            if (kind==INFO) observed=r->info;
            if (kind==XML) live=r->params;
        } else if (GetTickCount64()>=until)
            fail("Истекло время ожидания Videojet. Проверьте состояние на принтере");
        if (*error || complete) reply_end(&replies);
        LeaveCriticalSection(&mutex);
        if (*error) return false;
        if (complete) return true;
        pump(10);
    }
}

static void *session;
static bool open_dll(void) {
    HANDLE lock=verified_dll();
    if (lock==INVALID_HANDLE_VALUE) return fail("Нет штатной x86 ZBC2.dll рядом с Videojet.exe или не совпадает SHA-256");
    HMODULE module=LoadLibraryExW(dll_path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    CloseHandle(lock);
    if (!module) return fail("Не удалось загрузить ZBC2.dll");
    /* Leave mapped until process termination, late callbacks may still arrive. */
    GetClass get_class=(GetClass)GetProcAddress(module,"DllGetClassObject");
    if (!get_class) return fail("Нет DllGetClassObject в ZBC2.dll");
    IClassFactory *factory=NULL;
    if (!check(get_class(&clsid_master,&IID_IClassFactory,(void**)&factory),"DllGetClassObject") ||
        !factory) return false;
    HRESULT hr=IClassFactory_CreateInstance(factory,NULL,&iid_master,&session);
    IClassFactory_Release(factory);
    if (!check(hr,"CreateInstance") || !session) return false;
    return true;
}
static bool connect_dll(const wchar_t *address) {
    if (!open_dll()) return false;
    BSTR ip=SysAllocString(address);
    if (!ip) return fail("Нет памяти");
    HRESULT hr=VCALL(session,16,SetTcp)(session,ip,3001);
    SysFreeString(ip);
    if (!check(hr,"SetTCPIPConnection")) return false;
    ULONGLONG until=GetTickCount64()+5000;
    do {
        LONG state;
        if (!get_int(session,20,&state)) return fail("Нет статуса соединения ZBC2");
        if (state==2) return true;
        pump(30);
    } while (GetTickCount64()<until);
    return fail("Нет соединения с Videojet. Проверьте адрес и порт 3001");
}
static bool information(void) {
    LONG tags[]={1,2,4,6,7,8},id=0;
    begin_reply(INFO);
    HRESULT hr=VCALL(session,40,InfoReq)(session,(SHORT)COUNT(tags),tags,&response_object,&id);
    return check(hr,"RequestInformation") && wait_for(id,INFO,3500);
}
static bool parameters(void) {
    LONG id=0;
    BSTR request=SysAllocString(L"<Params><Col id=\"Imaging\" getFlags=\"10\" getDepth=\"-1\"/></Params>");
    if (!request) return fail("Нет памяти");
    begin_reply(XML);
    HRESULT hr=VCALL(session,112,XmlReq)(session,request,&response_object,&id);
    SysFreeString(request);
    return check(hr,"SendXML") && wait_for(id,XML,4500);
}
static bool preview(void) {
    if (!*observed.name) return fail("Нет активного задания для предпросмотра");
    VjInfo before=observed;
    if (!GetTempFileNameW(folder,L"vjp",0,tmp_path))
        return fail("Папка local/cdek недоступна для записи");
    /* Save on the native side expects a fresh path. */
    if (!DeleteFileW(tmp_path)) return fail("Нет доступа к временному BMP");
    BSTR name=SysAllocString(L"CurrentImage.bmp");
    if (!name) return fail("Нет памяти");
    LONG id=0;
    begin_reply(BMP);
    HRESULT hr=VCALL(session,56,BmpReq)(session,name,0x0f,1,0,0,&response_object,&id);
    SysFreeString(name);
    if (!check(hr,"RequestBitmap") || !wait_for(id,BMP,9000) || !information()) return false;
    if (!same_selection(&before,&observed)) return fail("Во время предпросмотра сменилось задание");
    if (!MoveFileExW(tmp_path,bmp_path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        return fail("Не удалось сохранить предпросмотр");
    *tmp_path=0;
    has_preview=true;
    return true;
}
/* A previous upload ACK cannot establish which file is stored now. Verify
   the bytes returned by RequestCIFFFile in the selection session as well.
   The local filename of the response is generated here, never by the peer. */
static bool verify_remote(BSTR name) {
    if (!GetTempFileNameW(folder,L"vjc",0,tmp_path) || !DeleteFileW(tmp_path))
        return fail("Нужен доступ к local/cdek для сверки CIFF");
    LONG id=0;
    audit.requested=true;
    begin_reply(CIFF);
    HRESULT hr=VCALL(session,44,CiffReq)(session,name,0,&response_object,&id);
    audit.request_hr=hr;
    if (!check(hr,"RequestCIFFFile") || !wait_for(id,CIFF,8000)) return false;
    if (!DeleteFileW(tmp_path)) return fail("Не удалось удалить временный CIFF");
    *tmp_path=0;
    file_verified=true;
    return true;
}
static bool transfer(const wchar_t *job,bool test,bool sending) {
    wchar_t file[MAX_PATH],remote[72];
    if (wcslen(folder)+wcslen(job)+14>=COUNT(file)) return fail("Слишком длинный путь CIFF");
    wcscpy(remote,job); wcscat(remote,L".ciff");
    wcscpy(file,folder); wcscat(file,L"\\jobs\\"); wcscat(file,remote);
    HANDLE f=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (f==INVALID_HANDLE_VALUE) return fail("Не удалось открыть выбранный CIFF в local/cdek/jobs");
    BY_HANDLE_FILE_INFORMATION stat;
    char hex[65];
    bool ok=false;
    if (!GetFileInformationByHandle(f,&stat) ||
        (stat.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
        stat.nFileSizeHigh || !stat.nFileSizeLow || stat.nFileSizeLow>VJ_FILE_LIMIT) {
        fail("Некорректный файл CIFF");
    } else if (!file_digest(f,hex)) {
        fail("Не удалось проверить файл CIFF. Загрузка отменена");
    } else if (test && strcmp(hex,VJ_AUTO_HASH)) {
        fail("Нет совпадения с тестовым шаблоном из комплекта SCADA");
    } else if (!test && (!strcmp(hex,VJ_AUTO_HASH) || !strcmp(hex,VJ_AUTO_ROLLOVER_HASH) ||
                         !strcmp(hex,VJ_AUTO_037_HASH) || !strcmp(hex,VJ_AUTO_LEGACY_HASH))) {
        fail("Тестовый шаблон нельзя загружать как рабочий");
    } else {
        LONG id=0;
        BSTR source=SysAllocString(file),name=SysAllocString(remote);
        if (source && name) {
            ok=true;
            if (sending) {
                begin_reply(ACK);
                HRESULT hr=VCALL(session,64,Upload)(session,1,name,source,&response_object,&id);
                if (test) { audit.upload_called=true; audit.upload_hr=hr; }
                ok=check(hr,"SendFile") && wait_for(id,ACK,16000);
            }
            if (ok && test) ok=verify_remote(name);
        } else fail("Нет памяти");
        SysFreeString(source); SysFreeString(name);
    }
    CloseHandle(f);
    return ok;
}
static bool select_job(const wchar_t *job,const char *xml,const char *expected,int product,bool test) {
    VjInfo before=observed;
    if (test && !transfer(job,true,false)) return false;
    if (!parameters()) return false;
    if (test && !test_queue_clear(&live))
        return fail("Не подтверждена пустая очередь. Активация не отправлена. Проверьте очередь на Videojet");
    if (test && live.line_select) return fail("При выборе задания по линии тест заблокирован");
    if (!test && !data_loaded(&live)) return fail("Не подтверждена готовность CLARiTY Data File");
    if (!test && !_stricmp(observed.name,expected) &&
        !changing_format(&observed,&live,product))
        return fail("Задание уже активно. Повторный выбор запрещён без подтверждённой смены формата");
    if (!information() || !stationary(&before,&observed)) return fail("Состояние изменилось до выбора задания");
    if (test && (!file_verified || !test_can_replace(&observed,&live)))
        return fail("Тест отменён. Проверьте текущий тираж и очередь");
    LONG id=0;
    BSTR name=SysAllocString(job);
    if (!name) return fail("Нет памяти");
    /* ZBC2 4.4.0.3 x86 slot 84: name, lJobFlags, lProductLimit, cMax in bytes.
       No follow-up selection, fault clearing, PRN or online command. */
    begin_reply(ACK);
    HRESULT hr=VCALL(session,84,SelectJob)(session,name,test?VJ_PRODLIMIT:0,test?VJ_TEST_LIMIT:0,
        (SHORT)strlen(xml),(BYTE*)xml,&response_object,&id);
    SysFreeString(name);
    if (test) { audit.selection_called=true; audit.select_hr=hr; }
    if (!check(hr,"SelectJob") || !wait_for(id,ACK,6000)) return false;
    fields_sent=true;
    /* ACK covers enqueueing. Only read requests may be repeated. */
    ULONGLONG until=GetTickCount64()+9000;
    do {
        pump(250);
        if (!information()) return false;
        if (_stricmp(observed.name,expected)) continue;
        if (observed.fault_type || (observed.flags&5))
            return fail("После выбора задания принтер сообщает об ошибке");
        if (!parameters()) return false;
        if (test) {
            VjInfo snapshot=observed;
            if (!information() || !stationary(&snapshot,&observed))
                return fail("Печать или смена задания во время проверки. Сверьте очередь на панели");
            if (test_started(&before,&observed,&live,product)) return true;
        } else if (!strcmp(live.job,observed.name) && live.product==product && live.supplier==16 &&
                   live.has_counter && data_loaded(&live)) return true;
    } while (GetTickCount64()<until);
    if (test) {
        char message[sizeof error];
        return fail(test_timeout_message(&before,&observed,&live,product,message,sizeof message));
    }
    return fail("Выбор принят, но задание, поля или файл не подтверждены. Проверьте принтер");
}

/* An engineer can reconcile a pending trial after checking the panel.
   This path can only read. Require two complete, consistent observations
   spanning the CIFF read, not a local report or an ACK from an earlier run. */
static bool recover_test(const wchar_t *job,int product) {
    VjInfo start=observed;
    if (strcmp(start.name,VJ_TEST_JOB) || !*start.selected)
        return fail("Не запускайте КП4. На принтере не подтверждён выбор AUTO");
    for (int pass=0;pass<2;++pass) {
        if (!parameters() || !information()) return false;
        if (!stationary(&start,&observed))
            return fail("Изменилось задание или счётчики. Не запускайте КП4");
        if (!test_at_start(&observed,&live,product)) {
            char message[sizeof error];
            return fail(test_timeout_message(NULL,&observed,&live,product,message,sizeof message));
        }
        if (!pass && !transfer(job,true,false)) return false;
    }
    return file_verified && !fields_sent;
}

/* Local Windows acceptance check. Verify COM activation and the production XML
   reader without configuring a transport or sending any request to a device. */
static bool verify_installation(void) {
    if (!ids() || !paths() || !open_dll()) return fail("Не удалось создать клиент ZBC2");
    BSTR fixture=SysAllocString(
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?><Params><Col id=\"\"><Col id=\"Imaging\">"
        L"<Str id=\"Job\"><![CDATA[Demo]]></Str><Col id=\"Preview\"><Str id=\"Job\">Wrong</Str></Col>"
        L"<Num id=\"TotalPrintAllocation\">10</Num><Num id=\"PrintAllocationPrinted\">0</Num>"
        L"<Num id=\"PrintAllocationRemaining\">10</Num>"
        L"<Col id=\"TransmittedField\"><Sta id=\"TriggerMode\">2</Sta></Col>"
        L"<Col id=\"UserFields\"><Col id=\"1-1\"><Str id=\"Value\"><![CDATA[[T]]></Str></Col>"
        L"<Col id=\"2-1\"><Str id=\"Value\"><![CDATA[12]]></Str></Col>"
        L"<Col id=\"4-1\"><Str id=\"Value\">16</Str></Col><Col id=\"5-1-1\">"
        L"<Sta id=\"Type\">5</Sta><Str id=\"Value\">000012345</Str></Col></Col>"
        L"<Col id=\"CLARiTY Data File\"><Str id=\"Load\">CLARiTY Data File.txt</Str>"
        L"<Sta id=\"State\">1</Sta><Num id=\"Count\">201</Num><Sta id=\"Status\">2</Sta>"
        L"<Num id=\"Progress\">100</Num><Sta id=\"Exhausted\">0</Sta></Col></Col></Col></Params>");
    VjParams sample;
    bool ok=fixture && parse_params(fixture,&sample) && data_loaded(&sample) &&
        sample.allocation_total==10 && sample.allocation_printed==0 && sample.allocation_left==10 &&
        sample.has_counter && !strcmp(sample.job,"Demo") && sample.product==12 &&
        sample.supplier==16 && sample.count==201 && sample.test_prefix && sample.transmit_mode==2 &&
        !strcmp(sample.counter_text,"000012345") && sample.counter_value==VJ_TEST_FIRST;
    SysFreeString(fixture);
    return ok || fail("Локальная проверка чтения параметров не пройдена");
}

static char action[16]="";
static bool run(int argc,wchar_t **argv) {
    if (argc==2 && !wcscmp(argv[1],L"verifytest")) {
        strcpy(action,"verifytest");
        if (!verify_installation()) return false;
        wchar_t file[MAX_PATH];
        const wchar_t suffix[]=L"\\jobs\\CDEK_code128_AUTO.ciff";
        if (wcslen(folder)+COUNT(suffix)>COUNT(file)) return fail("Слишком длинный путь тестового CIFF");
        wcscpy(file,folder);wcscat(file,suffix);
        HANDLE f=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        if (f==INVALID_HANDLE_VALUE) return fail("Нет CDEK_code128_AUTO.ciff в local/cdek/jobs");
        bool ok=file_hash(f,VJ_AUTO_HASH);
        CloseHandle(f);
        char xml[256];
        return (ok && make_test_selection(xml,sizeof xml,VJ_TEST_JOB,"12")) ||
            fail("Проверьте тестовый шаблон из комплекта SCADA");
    }
    if (argc==2 && !wcscmp(argv[1],L"verify")) {
        strcpy(action,"verify");
        return verify_installation();
    }
    if (argc<3 || !utf8(action,sizeof action,argv[1])) return fail("Ожидается операция и IPv4");
    bool verifying=!strcmp(action,"testverify");
    bool recovering=!strcmp(action,"testrecover");
    bool test=recovering || verifying || !strcmp(action,"testupload") || !strcmp(action,"testselect");
    bool uploading=!strcmp(action,"upload") || !strcmp(action,"testupload");
    bool selecting=!strcmp(action,"select") || !strcmp(action,"testselect");
    bool reading=!strcmp(action,"status"), previewing=!strcmp(action,"preview");
    bool has_job=uploading || selecting || verifying || recovering;
    if ((!has_job && !reading && !previewing) || (has_job?argc!=5:argc!=3)) return fail("Неверные параметры операции");
    IN_ADDR ip;
    if (InetPtonW(AF_INET,argv[2],&ip)!=1 || ip.S_un.S_un_b.s_b1==0 ||
        ip.S_un.S_un_b.s_b1==127 || ip.S_un.S_un_b.s_b1>=224)
        return fail("Укажите IPv4 принтера");
    char job[64],product[8],xml[256];
    if (has_job && (!utf8(job,sizeof job,argv[3]) ||
        !utf8(product,sizeof product,argv[4]) ||
        !(test?make_test_selection(xml,sizeof xml,job,product):make_selection(xml,sizeof xml,job,product))))
        return fail("Неверное имя CIFF или код продукта");
    if (!ids() || !paths()) return fail("Не удалось подготовить Videojet");
    if (previewing && !DeleteFileW(bmp_path) && GetLastError()!=ERROR_FILE_NOT_FOUND)
        return fail("Не удалось убрать старый предпросмотр");
    if (!connect_dll(argv[2]) || !information()) return false;
    if (reading || previewing) {
        VjInfo start=observed;
        if (!parameters() || !information()) return false;
        if (!same_selection(&start,&observed) || observed.batch<start.batch || observed.total<start.total)
            return fail("Во время опроса сменилось задание или сброшен счётчик");
        if (previewing) return preview();
        return true;
    }
    VjInfo first=observed;
    if (!test && uploading && !_stricmp(observed.name,job)) return fail("Задание активно. Замена CIFF запрещена");
    pump(1500);
    if (!information() || !stationary(&first,&observed))
        return fail("Обнаружена печать, ошибка или смена задания. Остановите печать и проверьте Videojet");
    if (recovering) return recover_test(argv[3],decimal(product));
    /* An exhausted test may remain selected on the panel. In that case the
       first step checks the active file without overwriting it. */
    if (verifying && (!*observed.name || test_job(observed.name)))
        return fail("Сверьте активное задание на панели. Повторный выбор AUTO заблокирован");
    if (((uploading || verifying) && test) || (selecting && test_job(observed.name))) {
        VjInfo before=observed;
        if (!parameters() || !test_queue_clear(&live))
            return fail("Сначала проверьте очередь. Нет подтверждения, что она пуста");
        if (!information() || !stationary(&before,&observed))
            return fail("Состояние изменилось до сверки CIFF. Проверьте принтер");
        if (!test_can_replace(&observed,&live))
            return fail("Проверьте на панели остаток тиража и очередь. Перед сменой завершите текущую пробу");
    }
    if (verifying) {
        VjInfo before=observed;
        /* Read-only recovery after an upload for which selection was never
           attempted. No fallback to a write on any failure. */
        if (!transfer(argv[3],true,false)) return false;
        if (!information() || !stationary(&before,&observed))
            return fail("Состояние изменилось во время сверки CIFF. Проверьте принтер");
        return file_verified;
    }
    if (uploading) return transfer(argv[3],test,!(test && test_job(observed.name)));
    if (!selecting) return fail("Неизвестная операция Videojet");
    return select_job(argv[3],xml,job,decimal(product),test);
}
static void json_text(const char *s) {
    putchar('"');
    for (const unsigned char *p=(const unsigned char*)s; *p; ++p) {
        if (*p=='"' || *p=='\\') { putchar('\\'); putchar(*p); }
        else if (*p<32) printf("\\u%04x",*p);
        else putchar(*p);
    }
    putchar('"');
}
static void field(const char *key,const char *value) {
    putchar(','); json_text(key); putchar(':'); json_text(value);
}
static void number(const char *key,bool known,uint32_t value) {
    putchar(','); json_text(key); putchar(':');
    if (known) printf("%lu",(unsigned long)value);
    else printf("null");
}
/* Run after COM teardown, never from a callback. No extra printer requests.
   The report is local and is never used to approve the next activation. */
static void report_trial_error(void) {
    SYSTEMTIME t; GetLocalTime(&t);
    char text[4096];
    int n=snprintf(text,sizeof text,
        "\xef\xbb\xbfGuris SCADA 0.1.43 / AUTO\r\n"
        "local_time=%04u-%02u-%02uT%02u:%02u:%02u\r\n"
        "action=%s active=%s flags=0x%08lx fault=%d\r\n"
        "upload.called=%d hr=0x%08lx\r\n"
        "request.called=%d hr=0x%08lx received=%d\r\n"
        "size.hr=0x%08lx declared=%ld\r\n"
        "name.hr=0x%08lx expected_name=%d\r\n"
        "save.hr=0x%08lx win32=%lu disk.length=%lu\r\n"
        "Save.sha256=%s\r\nversion_chars=%lu date_chars=%lu body_at=%lu\r\n"
        "body.sha256=%s fileVerified=%d\r\n"
        "select.called=%d hr=0x%08lx ack=%d\r\n"
        "queue.empty=%d queue.full=%d line_select=%d\r\n"
        "product=%d supplier=%d testPrefix=%d counter=%s hasType=%d\r\n"
        "jobTag.read=%d flags=0x%08lx remaining=%lu\r\n"
        "selectedAt=%s batch=%lu total=%lu imaging.jobMatches=%d counterType5=%d\r\n"
        "imaging.allocation.total=%d printed=%d remaining=%d consistent=%d resetOnStartup=%d\r\n"
        "error=%s\r\n",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,action,observed.name,
        (unsigned long)observed.flags,observed.fault_type,
        audit.upload_called,(unsigned long)audit.upload_hr,
        audit.requested,(unsigned long)audit.request_hr,audit.received,
        (unsigned long)audit.size_hr,audit.declared,(unsigned long)audit.name_hr,audit.exact_name,
        (unsigned long)audit.save_hr,(unsigned long)audit.win_error,(unsigned long)audit.actual,
        audit.sha,(unsigned long)audit.header.version_chars,(unsigned long)audit.header.date_chars,
        (unsigned long)audit.header.body_at,audit.body_sha,file_verified,
        audit.selection_called,(unsigned long)audit.select_hr,fields_sent,
        live.queue_empty,live.queue_full,live.line_select,live.product,live.supplier,live.test_prefix,
        live.counter_text,live.has_type,observed.has_allocation,(unsigned long)observed.job_flags,
        (unsigned long)observed.remaining,observed.selected,(unsigned long)observed.batch,
        (unsigned long)observed.total,!strcmp(live.job,observed.name),live.has_counter,
        live.allocation_total,live.allocation_printed,live.allocation_left,
        allocation_valid(&observed,&live),live.reset_limit,error);
    bool wrote=n>0 && n<(int)sizeof text && write_ciff_report(folder,text,
        audit.exact_name ? audit.bytes:NULL,audit.actual);
    const char *suffix=wrote?". Отчёт в local/cdek/AUTO_read_last.zip":". Отчёт не записан";
    if (strlen(error)+strlen(suffix)<sizeof error) strcat(error,suffix);
}

static void emit(bool ok) {
    if (!ok && !*error) fail("Операция Videojet не завершена");
    printf("{\"ok\":%s,\"ready\":%s,\"preview\":%s,\"fieldsSent\":%s",
        ok?"true":"false",ok&&ready(&observed,&live)?"true":"false",
        has_preview?"true":"false",fields_sent?"true":"false");
    field("action",action); field("job",observed.name);
    printf(",\"fileVerified\":%s,\"testActive\":%s,\"testVerified\":%s",
        file_verified?"true":"false",test_job(observed.name)?"true":"false",
        ok&&test_verified(&observed,&live)?"true":"false");
    printf(",\"limitVerified\":%s",ok && !strcmp(action,"status") &&
        test_limit_verified(&observed,&live)?"true":"false");
    field("selectedAt",observed.selected); field("fault",observed.fault);
    number("flags",observed.has_state,observed.flags);
    number("jobFlags",observed.has_allocation,observed.job_flags);
    bool valid=ok && allocation_valid(&observed,&live) && live.allocation_total>0;
    number("allocationTotal",valid,(uint32_t)live.allocation_total);
    number("allocationPrinted",valid,(uint32_t)live.allocation_printed);
    number("remaining",valid,(uint32_t)live.allocation_left);
    number("counterValue",live.counter_value>=0,live.counter_value);
    printf(",\"testPrefix\":%s,\"counterText\":",live.test_prefix?"true":"false");
    if (*live.counter_text) json_text(live.counter_text); else printf("null");
    number("queueEmpty",live.queue_empty>=0 && live.queue_empty<=1,live.queue_empty);
    number("queueFull",live.queue_full>=0 && live.queue_full<=1,live.queue_full);
    number("resetLimitOnStartup",live.reset_limit>=0 && live.reset_limit<=1,live.reset_limit);
    number("transmitMode",ok && live.transmit_mode>=0 && live.transmit_mode<=2,live.transmit_mode);
    number("faultType",observed.has_state,(uint16_t)observed.fault_type);
    number("batch",observed.has_counts,observed.batch);
    number("total",observed.has_counts,observed.total);
    number("product",live.product>=0,live.product);
    number("supplier",live.supplier>=0,live.supplier);
    number("dataCount",live.count>=0,live.count);
    number("dataState",live.state>=0,live.state);
    number("dataStatus",live.status>=0,live.status);
    number("exhausted",live.exhausted>=0,live.exhausted);
    field("error",error);
    puts("}");
    fflush(stdout);
}
int wmain(int argc,wchar_t **argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    SetDllDirectoryW(L"");
    reset_params(&live);
    response_object=response_vtable;
    progress_object=progress_vtable;
    InitializeCriticalSection(&mutex);
    HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    bool ok=check(hr,"CoInitializeEx") && run(argc,argv);
    RELEASE(session);
    if (SUCCEEDED(hr)) CoUninitialize();
    if (*tmp_path) DeleteFileW(tmp_path);
    if (!ok && *folder && (!strcmp(action,"testverify") || !strcmp(action,"testupload") ||
                           !strcmp(action,"testselect") || !strcmp(action,"testrecover"))) {
        if (!*error) fail("Нет подтверждения от Videojet");
        report_trial_error();
    }
    emit(ok);
    return ok?0:1;
}
