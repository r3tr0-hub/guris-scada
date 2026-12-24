/* One invocation per operation. The parent sets a deadline even for a stuck USB driver. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define EX_POOL 100000
#define LENGTH (11*EX_POOL-2)
static char content[LENGTH+1];
static int render(int first, int count) {
    if(first<0 || count<1 || count>EX_POOL || first>1000000000-count)return 0;
    char *p=content;
    for(int i=0;i<count;i++){
        if(i){*p++='\r';*p++='\n';}
        int v=first+i;
        for(int k=8;k>=0;k--,v/=10)p[k]='0'+v%10;
        p+=9;
    }
    *p=0;return (int)(p-content);
}
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
static void digest(char *data, DWORD size,char out[65]){
    BCRYPT_ALG_HANDLE alg=0; UCHAR hash[32]; out[0]=0;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0))return;
    BCRYPT_HASH_HANDLE ctx=NULL;
    if(!BCryptCreateHash(alg,&ctx,NULL,0,NULL,0,0)&&
       !BCryptHashData(ctx,(PUCHAR)data,size,0)&&!BCryptFinishHash(ctx,hash,sizeof(hash),0))
        for(int i=0;i<32;i++)sprintf(out+i*2,"%02x",(unsigned)hash[i]);
    if(ctx)BCryptDestroyHash(ctx);
    BCryptCloseAlgorithmProvider(alg,0);
}
static int fail(const char *msg){
    printf("{\"ok\":false,\"error\":\"%s\"}\n",msg);return 1;
}
static char old[2097152];
static int prior(const char *name,char out[65]){
    HANDLE f=CreateFileA(name,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(f==INVALID_HANDLE_VALUE){
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return 0;
        strcpy(out,"empty");return 1;
    }
    BY_HANDLE_FILE_INFORMATION info;DWORD read=0;
    int ok=GetFileInformationByHandle(f,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
        &&!info.nFileSizeHigh&&info.nFileSizeLow<=sizeof(old)
        &&ReadFile(f,old,info.nFileSizeLow,&read,NULL)&&read==info.nFileSizeLow;
    CloseHandle(f);
    if(!ok)return 0;
    digest(old,read,out);
    return out[0]!=0;
}
static int describe(char letter,char root[64],char path[160],char hash[65]){
    char mount[]="E:\\";mount[0]=letter;
    if(letter<'D'||letter>'Z'||GetDriveTypeA(mount)!=DRIVE_REMOVABLE||
        !GetVolumeNameForVolumeMountPointA(mount,root,64))return 0;
    sprintf(path,"%sCLARiTY Data File.txt",root);
    return prior(path,hash);
}
int main(int argc,char **v){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX);
    char root[64],path[160],hash[65],id[128];
    if(argc==2&&!strcmp(v[1],"list")){
        int n=0;
        printf("{\"ok\":true,\"drives\":[");
        for(char d='D';d<='Z';d++)if(describe(d,root,path,hash)){
            printf("%s{\"letter\":\"%c\",\"id\":\"%.36s\",\"prior\":\"%s\"}",n++?",":"",d,root+11,hash);
        }
        puts("]}");return 0;
    }
    if(argc!=6||strcmp(v[1],"write")||strlen(v[2])!=1||!describe(*v[2],root,path,hash))
        return fail("Накопитель недоступен. Обновите список USB.");
    snprintf(id,sizeof(id),"%.36s",root+11);
    if(strcmp(id,v[3])||strcmp(hash,v[4]))return fail("Флешка или файл изменились. Проверьте носитель.");
    char *tail;long first=strtol(v[5],&tail,10);
    if(!*v[5]||*tail||render(first,EX_POOL)!=LENGTH)return fail("Некорректный диапазон.");
    char tmp[180];snprintf(tmp,sizeof(tmp),"%scdek-%lu-%llu.tmp",root,GetCurrentProcessId(),GetTickCount64());
    HANDLE f=CreateFileA(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_FLAG_WRITE_THROUGH,NULL);
    if(f==INVALID_HANDLE_VALUE)return fail("Не удалось создать временный файл на USB.");
    DWORD wrote=0;int ok=WriteFile(f,content,LENGTH,&wrote,NULL)&&wrote==LENGTH&&FlushFileBuffers(f);
    if(!CloseHandle(f))ok=0;
    char h2[65],again[64];
    if(!ok||!describe(*v[2],again,path,h2)||strcmp(again,root)||strcmp(h2,hash)||
        !MoveFileExA(tmp,path,MOVEFILE_WRITE_THROUGH|(!strcmp(hash,"empty")?0:MOVEFILE_REPLACE_EXISTING))){
        DeleteFileA(tmp);return fail("Запись USB прервана. Проверьте носитель и повторите выгрузку этого задания.");
    }
    digest(content,LENGTH,hash);
    if(!prior(path,h2)||!*hash||strcmp(hash,h2)||memcmp(content,old,LENGTH))
        return fail("Файл не прошёл обратную проверку. Не используйте его для печати.");
    printf("{\"ok\":true,\"sha256\":\"%s\"}\n",hash);return 0;
}
#else
/* Offline byte-level tests, no access to media. */
int main(int argc,char **argv){
    if(argc!=3)return 1;
    int n=render(atoi(argv[1]),atoi(argv[2]));
    return !n||fwrite(content,1,n,stdout)!=(size_t)n;
}
#endif
