#ifndef CDEK_AUTO_STATUS_FIXTURE_H
#define CDEK_AUTO_STATUS_FIXTURE_H
/* Synthetic response matching Videojet.exe status. No live printer data. */
static void sample_status(char *out,size_t cap,int count,int value,int fault){
    int n=snprintf(out,cap,
        "{\"ok\":true,\"ready\":false,\"preview\":false,\"fieldsSent\":false,\"action\":\"status\","
        "\"job\":\"" WF_TEST_JOB "\",\"fileVerified\":false,\"testActive\":true,\"testVerified\":%s,"
        "\"limitVerified\":%s,\"selectedAt\":\"46381.5\",\"fault\":\"%s\",\"flags\":%d,\"jobFlags\":0,"
        "\"allocationTotal\":10,\"allocationPrinted\":%d,\"remaining\":%d,\"counterValue\":%d,"
        "\"testPrefix\":true,\"counterText\":\"%09d\",\"queueEmpty\":1,\"queueFull\":0,"
        "\"resetLimitOnStartup\":1,\"transmitMode\":0,\"faultType\":%d,\"batch\":%d,\"total\":%d,"
        "\"product\":12,\"supplier\":16,\"dataCount\":null,\"dataState\":null,\"dataStatus\":null,"
        "\"exhausted\":null,\"error\":\"\"}",
        fault?"false":"true",fault?"true":"false",fault?"PrintLimitReached":"",
        fault?4:2,count,10-count,value,value,fault?1:0,count,87800000+count);
    assert(n>0&&(size_t)n<cap);
}
#endif
