#ifndef SCADA_CDEK_LABEL_H
#define SCADA_CDEK_LABEL_H
/* Shared parent/child contract. Do not call the Windows spooler from SCADA's
   ADS or HTTP thread. All text is UTF-8. Never store this struct in the repo. */
#include "platform.h"
#include "json.h"

typedef struct {
    int format, first, last, qty;
    char printer[256], sku[64], title[192], maker[384], lot[128], date[16];
    char packer[128], inspector[128], shift[32];
} CdekLabel;
_Static_assert(sizeof(CdekLabel) == 1344, "CdekLabel IPC layout changed");

static int cdlb_fail(char *err, size_t cap, const char *why) {
    copy_s(err, cap, why);
    return 0;
}
static int cdlb_text(const char *s, size_t size) {
    if (!memchr(s, 0, size)) return 0;
    int has_text = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p < 32 || *p == 127) return 0;
        if (*p != ' ') has_text = 1;
    }
    return has_text;
}
static int cdlb_date(const char *s) {
    if (strlen(s)!=10 || s[2]!='.' || s[5]!='.') return 0;
    for (int i=0; i<10; i++)
        if (i!=2 && i!=5 && (s[i]<'0' || s[i]>'9')) return 0;
    int d=(s[0]-'0')*10+s[1]-'0', m=(s[3]-'0')*10+s[4]-'0', y=atoi(s+6);
    static const int days[13]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    return y>=2000 && m>=1 && m<=12 && d>=1 &&
           d <= days[m]+(m==2 && !(y%4) && (y%100 || !(y%400)));
}
static int cdlb_validate(const CdekLabel *v, char *err, size_t cap) {
    if (!v || v->format<1 || v->format>5 || v->qty<1 || v->qty>100000 ||
        v->first<0 || v->last<v->first || v->last>999999999)
        return cdlb_fail(err,cap,"Проверьте формат, количество и диапазон номеров.");
#define CDLB_REQUIRE(k,msg) if(!cdlb_text(v->k,sizeof(v->k))) return cdlb_fail(err,cap,msg)
    CDLB_REQUIRE(sku,"Укажите артикул СДЭК.");
    CDLB_REQUIRE(title,"Укажите наименование товара.");
    CDLB_REQUIRE(maker,"Заполните данные производителя и адрес.");
    CDLB_REQUIRE(lot,"Заполните номер партии на этикетке.");
    CDLB_REQUIRE(date,"Укажите дату производства.");
    CDLB_REQUIRE(packer,"Укажите упаковщика.");
    CDLB_REQUIRE(inspector,"Укажите контролёра.");
    CDLB_REQUIRE(shift,"Укажите номер смены.");
#undef CDLB_REQUIRE
    if(!cdlb_date(v->date))
        return cdlb_fail(err,cap,"Дата производства должна быть в формате ДД.ММ.ГГГГ.");
    return 1;
}
#endif
