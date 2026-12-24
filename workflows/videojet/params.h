/* XmlLite consumes the UTF-16 BSTR directly via a memory stream.
   No DTDs, fetching external resources, string search or preview fallback. */
#include <shlwapi.h>
#include <xmllite.h>

static bool utf8(char *dst, int cap, const wchar_t *s) {
    if (!s) { *dst=0; return true; }
    return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,dst,cap,NULL,NULL)>0;
}
static bool parse_params(BSTR doc, VjParams *out) {
    static const GUID reader_id = {0x7279fc81,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0x0d,0x90,0x30}};
    if (!doc || !*doc || SysStringByteLen(doc)>2*1024*1024) return false;
    IStream *stream=SHCreateMemStream((const BYTE *)doc,SysStringByteLen(doc));
    if (!stream) return false;
    IXmlReader *reader=NULL;
    IXmlReaderInput *input=NULL;
    HRESULT hr=CreateXmlReader(&reader_id,(void**)&reader,NULL);
    bool ok=false, params=false;
    VjParams p;
    reset_params(&p);
    if (FAILED(hr) || FAILED(IXmlReader_SetProperty(reader,XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) ||
        FAILED(IXmlReader_SetProperty(reader,XmlReaderProperty_MaxElementDepth,32)) ||
        FAILED(CreateXmlReaderInputWithEncodingCodePage((IUnknown*)stream,NULL,1200,FALSE,NULL,&input)) ||
        FAILED(IXmlReader_SetInput(reader,input))) goto done;

    XmlNodeType node;
    char path[2048]="";
    size_t ends[34]={0};
    while ((hr=IXmlReader_Read(reader,&node))==S_OK) {
        UINT depth;
        if (FAILED(IXmlReader_GetDepth(reader,&depth)) || depth>=33) goto done;
        const wchar_t *text;
        if (node==XmlNodeType_Element) {
            if (IXmlReader_GetLocalName(reader,&text,NULL)!=S_OK) goto done;
            if (depth==0) {
                if (wcscmp(text,L"Params")) goto done;
                params=true;
            }
            path[ends[depth]]=0;
            HRESULT attr=IXmlReader_MoveToAttributeByName(reader,L"id",NULL);
            if (attr==S_OK) {
                char segment[512];
                if (IXmlReader_GetValue(reader,&text,NULL)!=S_OK || !utf8(segment,sizeof segment,text)) goto done;
                if (*segment) {
                    if (strlen(path)+strlen(segment)+2>sizeof path) goto done;
                    if (*path) strcat(path,"/");
                    strcat(path,segment);
                }
                if (IXmlReader_MoveToElement(reader)!=S_OK) goto done;
            } else if (FAILED(attr)) goto done;
            ends[depth+1]=strlen(path);
        } else if (node==XmlNodeType_Text || node==XmlNodeType_CDATA) {
            char value[512];
            if (IXmlReader_GetValue(reader,&text,NULL)!=S_OK) goto done;
            path[ends[depth]]=0;
            if (!utf8(value,sizeof value,text)) continue;
            if (!param(&p,path,value)) goto done;
        }
    }
    if (hr==S_FALSE && params) { *out=p; ok=true; }
done:
    if (reader) IXmlReader_Release(reader);
    if (input) IUnknown_Release(input);
    IStream_Release(stream);
    return ok;
}
