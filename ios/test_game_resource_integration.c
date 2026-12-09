#include "GameResourceIntegration.h"
#include <assert.h>
static char route[PATH_MAX];
void host_path(const char *win,char *out,size_t n){
    assert(!strncmp(win,"C:\\Skyrim\\Data\\",15));
    snprintf(out,n,"%s",route);
}
static void fixture(const char *path,const unsigned char *h){
    FILE *f=fopen(path,"wb");assert(f);
    assert(fwrite(h,1,12,f)==12);assert(!fclose(f));
}
int main(void){
    char temp[]="/tmp/skyrim-resource-XXXXXX";assert(mkdtemp(temp));
    char dir[PATH_MAX],outside[PATH_MAX],linkpath[PATH_MAX];
    snprintf(dir,sizeof dir,"%s/Data",temp);assert(!mkdir(dir,0700));
    snprintf(route,sizeof route,"%s/Data/Skyrim.esm",temp);
    assert(check_runtime_resource(temp,0)==RESOURCE_MISSING);
    unsigned char esm[12]={'T','E','S','4'},bsa[12]={'B','S','A',0,104};
    fixture(route,esm);assert(check_runtime_resource(temp,0)==RESOURCE_OK);
    assert(check_runtime_resource(temp,2)==RESOURCE_INVALID_HEADER);
    fixture(route,bsa);assert(check_runtime_resource(temp,2)==RESOURCE_OK);
    assert(!unlink(route));
    snprintf(outside,sizeof outside,"%s/outside.esm",temp);fixture(outside,esm);
    snprintf(route,sizeof route,"%s",outside);
    assert(check_runtime_resource(temp,0)==RESOURCE_OUTSIDE_ROOT);
    snprintf(linkpath,sizeof linkpath,"%s/Data/Skyrim.esm",temp);
    assert(!symlink(outside,linkpath));snprintf(route,sizeof route,"%s",linkpath);
    assert(check_runtime_resource(temp,0)==RESOURCE_OUTSIDE_ROOT);
    assert(!unlink(linkpath));assert(!unlink(outside));assert(!rmdir(dir));assert(!rmdir(temp));
    puts("PASS: local resource routing, missing files, header validation and root containment");
    return 0;
}
