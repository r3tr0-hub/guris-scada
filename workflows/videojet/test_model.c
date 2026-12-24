/* Compile with a native C11 compiler. This never loads the vendor DLL. */
#include "model.h"
#include <assert.h>

static void fallback_fixture(VjParams *p) {
    assert(param(p,"Imaging/Job","DEMO"));
    assert(param(p,"Imaging/UserFields/2-1/Value","12"));
    assert(param(p,"Imaging/UserFields/4-1/Value","16"));
    assert(param(p,"Imaging/UserFields/5-1-1/Value","000000000"));
    assert(param(p,"Imaging/UserFields/5-1-1/Type","5"));
    assert(param(p,"Imaging/CLARiTY Data File/Count","201"));
    assert(param(p,"Imaging/CLARiTY Data File/State","1"));
    assert(param(p,"Imaging/CLARiTY Data File/Status","2"));
    assert(param(p,"Imaging/CLARiTY Data File/Progress","100"));
    assert(param(p,"Imaging/CLARiTY Data File/Exhausted","0"));
    assert(param(p,"Imaging/CLARiTY Data File/Load","\\Hard Disk/CLARiTY Data File.txt"));
}
int main(int argc,char **argv) {
    VjParams p;
    reset_params(&p);
    if (argc==2) {
        FILE *f=fopen(argv[1],"r");
        assert(f);
        char s[4096];
        while (fgets(s,sizeof s,f)) {
            s[strcspn(s,"\r\n")]=0;
            char *v=strchr(s,'\t');
            assert(v); *v++=0;
            assert(param(&p,s,v));
        }
        assert(feof(f)); fclose(f);
    } else fallback_fixture(&p);
    VjInfo i={0};
    strcpy(i.name,p.job);
    i.has_job=i.has_state=i.has_counts=true;
    strcpy(i.selected,"1.0"); i.flags=2;
    assert(ready(&i,&p));
    printf("ready %s %d %d %d\n",i.name,p.product,p.supplier,p.count);
    assert(param(&p,"Imaging/Preview/UserFields/2-1/Value","00"));
    assert(ready(&i,&p));
    assert(!param(&p,"Imaging/UserFields/2-1/Value","11"));
    assert(!changing_format(&i,&p,p.product));
    assert(!changing_format(&i,&p,10));
    assert(changing_format(&i,&p,p.product==15?14:15));
    VjParams bad=p;
    bad.progress=99; assert(!ready(&i,&bad));
    bad=p; bad.count=-1; assert(!ready(&i,&bad));
    bad=p; bad.count=100001; assert(!ready(&i,&bad));
    bad=p; bad.supplier=15; assert(!ready(&i,&bad));
    bad=p; bad.has_counter=false; assert(!ready(&i,&bad));
    bad=p; bad.file=false; assert(!ready(&i,&bad));
    bad=p; bad.exhausted=1; assert(!ready(&i,&bad));
    bad=p; bad.status=0; assert(!ready(&i,&bad));
    bad=p; bad.state=0; assert(!ready(&i,&bad));
    bad=p; strcpy(bad.job,"Other"); assert(!ready(&i,&bad));
    VjInfo next=i;
    assert(stationary(&i,&next));
    next.fault_type=1; assert(!stationary(&i,&next)); assert(!ready(&next,&p));
    next=i; next.total++; assert(!stationary(&i,&next));
    next=i; next.flags=0x22; assert(!stationary(&i,&next)); assert(ready(&next,&p));
    next=i; strcpy(next.selected,"1.1"); assert(!same_selection(&i,&next));
    next=i; next.selected[0]=0; assert(!ready(&next,&p));
    next=i; next.flags=0; assert(!ready(&next,&p));
    next=i; next.flags=6; assert(!ready(&next,&p));
    next=i; next.has_job=false; assert(!ready(&next,&p));
    assert(decimal("120abc")==-1);
    assert(decimal("")==-1);
    char xml[256];
    assert(make_selection(xml,sizeof xml,"Demo_ABC-2","14"));
    assert(!strcmp(xml,"<ImageData ReferenceCiff=\"Demo_ABC-2\"><Field Name=\"2\">14</Field>"
        "<Field Name=\"4\">16</Field></ImageData>"));
    assert(!make_selection(xml,10,"Demo","14"));
    assert(!make_selection(xml,sizeof xml,"Demo","16"));
    assert(!make_selection(xml,sizeof xml,"Demo","10"));
    assert(!make_selection(xml,sizeof xml,"Demo","012"));
    assert(!make_selection(xml,sizeof xml,"Demo","1;"));
    assert(!make_selection(xml,sizeof xml,"../Demo","14"));
    assert(!make_selection(xml,sizeof xml,"Demo\"","14"));
    assert(!make_selection(xml,sizeof xml,"Demo.ciff","14"));
    assert(!make_selection(xml,sizeof xml,"","14"));
    return 0;
}
