#include "MenuArchiveProbe.h"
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
static void put32(unsigned char *p,uint32_t n){for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(n>>(8*i));}
static void test_menu(void){
    // One folder, one named entry and four synthetic payload bytes.
    unsigned char b[96]={0};
    memcpy(b,"BSA",3);put32(b+4,104);put32(b+8,36);put32(b+12,3);
    put32(b+16,1);put32(b+20,1);put32(b+24,10);put32(b+28,13);
    put32(b+44,1);put32(b+48,65);
    b[52]=10;memcpy(b+53,"interface",10);
    put32(b+71,4);put32(b+75,92);
    memcpy(b+79,"mainmenu.swf",13);
    FILE *f=tmpfile();assert(f);assert(fwrite(b,1,sizeof b,f)==sizeof b);assert(!fflush(f));
    MenuArchiveProbe m=menu_archive_probe_fd(fileno(f));
    assert(m.index_valid&&m.folders==1&&m.files==1&&m.swf_files==1&&m.main_menu==1);
    put32(b+75,95);
    rewind(f);assert(fwrite(b,1,sizeof b,f)==sizeof b);assert(!fflush(f));
    assert(!menu_archive_probe_fd(fileno(f)).index_valid);
    fclose(f);
}
int main(void){
    test_menu();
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
