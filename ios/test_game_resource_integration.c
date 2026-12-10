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
    unsigned char b[107]={0};
    memcpy(b,"BSA",3);put32(b+4,104);put32(b+8,36);put32(b+12,3);
    put32(b+16,1);put32(b+20,1);put32(b+24,10);put32(b+28,14);
    put32(b+44,1);put32(b+48,65);
    b[52]=10;memcpy(b+53,"interface",10);
    put32(b+71,14);put32(b+75,93);
    memcpy(b+79,"startmenu.swf",14);
    memcpy(b+93,"FWS",3);b[96]=9;put32(b+97,14);
    FILE *f=tmpfile();assert(f);assert(fwrite(b,1,sizeof b,f)==sizeof b);assert(!fflush(f));
    MenuArchiveProbe m=menu_archive_probe_fd(fileno(f));
    assert(m.index_valid&&m.folders==1&&m.files==1&&m.swf_files==1&&m.main_menu==1);
    assert(m.menu_payload_checked&&m.menu_payload_valid&&m.menu_swf_version==9&&m.menu_uncompressed_bytes==14);
    unsigned char compressed[128]={0};memcpy(compressed,"CWS",3);compressed[3]=9;put32(compressed+4,14);
    uLongf n=sizeof compressed-8;assert(compress(compressed+8,&n,b+101,6)==Z_OK);
    MenuArchiveProbe cws={0};assert(menu_swf_header(compressed,n+8,&cws));
    assert(!menu_swf_header(compressed,9,&cws));
    unsigned char wrapped[128]={0};put32(wrapped,14);uLongf wn=sizeof wrapped-4;
    assert(compress(wrapped+4,&wn,b+93,14)==Z_OK);
    FILE *z=tmpfile();assert(z);assert(fwrite(wrapped,1,wn+4,z)==wn+4);assert(!fflush(z));
    MenuArchiveProbe zip={0};menu_check_payload(fileno(z),wn+4,0,(uint32_t)wn+4,4,&zip);
    assert(zip.menu_payload_checked&&zip.menu_payload_valid);fclose(z);
    put32(b+75,105);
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
