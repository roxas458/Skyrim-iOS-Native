#pragma once
#include "GameResourceIntegration.h"
#include <stdint.h>
#include <strings.h>
#include <zlib.h>

typedef struct {
    unsigned folders,files,swf_files,main_menu;
    int index_valid;
    unsigned menu_payload_valid,menu_swf_version,menu_uncompressed_bytes;
    unsigned menu_payload_checked;
} MenuArchiveProbe;
static uint32_t menu_u32(const unsigned char *p){
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static int menu_read(int fd,uint64_t limit,uint64_t off,void *out,size_t n){
    return off<=limit&&n<=limit-off&&pread(fd,out,n,(off_t)off)==(ssize_t)n;
}
// Inspect locally owned menu bytes without exporting or modifying them.
#define MENU_MAX_BYTES (32u*1024u*1024u)
static int menu_swf_header(const unsigned char *p,size_t n,MenuArchiveProbe *r){
    if(n<8||memcmp(p+1,"WS",2)||p[3]==0||p[3]>50)return 0;
    uint32_t declared=menu_u32(p+4);
    if(declared<8||declared>MENU_MAX_BYTES)return 0;
    if(p[0]=='F'){
        if(n!=declared)return 0;
    }else if(p[0]=='C'){
        if(p[3]<6||declared==8)return 0;
        unsigned char *out=malloc(declared-8u);if(!out)return 0;
        uLongf got=declared-8u;
        int ok=uncompress(out,&got,p+8,(uLong)(n-8))==Z_OK&&got==declared-8u;
        free(out);if(!ok)return 0;
    }else return 0;
    r->menu_swf_version=p[3];r->menu_uncompressed_bytes=declared;return 1;
}
static void menu_check_payload(int fd,uint64_t length,uint32_t at,uint32_t raw,uint32_t flags,MenuArchiveProbe *r){
    uint32_t n=raw&0x3fffffffu;
    r->menu_payload_checked=1;
    if(!n||n>MENU_MAX_BYTES)return;
    unsigned char *stored=malloc(n),*decoded=NULL;
    if(!stored)return;
    if(!menu_read(fd,length,at,stored,n))goto done;
    unsigned char *p=stored;size_t size=n;
    // v104 optional embedded filename prefix.
    if(flags&0x100u){
        size_t skip=1u+p[0];if(skip>=size)goto done;
        p+=skip;size-=skip;
    }
    if(((flags&4u)!=0)^((raw&0x40000000u)!=0)){
        if(size<5)goto done;
        uint32_t decoded_size=menu_u32(p);
        if(!decoded_size||decoded_size>MENU_MAX_BYTES)goto done;
        decoded=malloc(decoded_size);if(!decoded)goto done;
        uLongf got=decoded_size;
        if(uncompress(decoded,&got,p+4,(uLong)(size-4))!=Z_OK||got!=decoded_size)goto done;
        p=decoded;size=decoded_size;
    }
    r->menu_payload_valid=menu_swf_header(p,size,r);
done:
    free(decoded);free(stored);
}
// Skyrim LE BSA v104: check directory, filenames and a bounded main menu entry.
static MenuArchiveProbe menu_archive_probe_fd(int fd){
    MenuArchiveProbe r={0};
    struct stat st;unsigned char h[36];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<36)return r;
    uint64_t length=(uint64_t)st.st_size;
    if(!menu_read(fd,length,0,h,sizeof h)||memcmp(h,"BSA\0",4)||menu_u32(h+4)!=104)return r;
    uint32_t offset=menu_u32(h+8),flags=menu_u32(h+12),folders=menu_u32(h+16),files=menu_u32(h+20),
        folder_names=menu_u32(h+24),file_names=menu_u32(h+28);
    if(offset<36||(flags&3)!=3||!folders||folders>65536||!files||files>250000||
       !file_names||file_names>16u*1024u*1024u||folder_names>16u*1024u*1024u)return r;
    uint64_t cursor=(uint64_t)offset+16ull*folders;
    uint64_t names_start=cursor+folders+(uint64_t)folder_names+16ull*files;
    if(names_start>length||file_names>length-names_start)return r;
    unsigned char *is_interface=calloc(files,1),*names=malloc(file_names);
    uint32_t *positions=calloc(files,sizeof *positions),*sizes=calloc(files,sizeof *sizes);
    if(!is_interface||!names||!positions||!sizes)goto done;
    uint32_t ordinal=0;uint64_t seen_names=0;
    for(uint32_t f=0;f<folders;f++){
        unsigned char rec[16],n=0,folder[256];
        if(!menu_read(fd,length,(uint64_t)offset+16ull*f,rec,16))goto done;
        uint32_t count=menu_u32(rec+8);
        if(count>files-ordinal||!menu_read(fd,names_start,cursor,&n,1)||!n)goto done;
        cursor++;
        if(!menu_read(fd,names_start,cursor,folder,n)||folder[n-1]||memchr(folder,0,n-1))goto done;
        cursor+=n;seen_names+=n;
        int interface_folder=!strcasecmp((const char *)folder,"interface");
        for(uint32_t k=0;k<count;k++){
            unsigned char file[16];
            if(!menu_read(fd,names_start,cursor,file,16))goto done;
            uint32_t size=menu_u32(file+8)&0x3fffffffu,at=menu_u32(file+12);
            if(at<names_start+file_names||at>length||size>length-at)goto done;
            positions[ordinal]=at;sizes[ordinal]=menu_u32(file+8);
            is_interface[ordinal++]=(unsigned char)interface_folder;
            cursor+=16;
        }
    }
    if(ordinal!=files||seen_names!=folder_names||cursor!=names_start||
       !menu_read(fd,length,names_start,names,file_names))goto done;
    size_t pos=0;unsigned swfs=0,main_menu=0,menu_index=0;
    for(uint32_t i=0;i<files;i++){
        if(pos>=file_names)goto done;
        const unsigned char *p=names+pos,*end=memchr(p,0,file_names-pos);
        if(!end||end==p)goto done;
        size_t n=(size_t)(end-p);
        if(n>=4&&!strcasecmp((const char *)p+n-4,".swf"))swfs++;
        if(is_interface[i]&&!strcasecmp((const char *)p,"startmenu.swf")){main_menu++;menu_index=i;}
        pos+=n+1;
    }
    if(pos!=file_names)goto done;
    r=(MenuArchiveProbe){.folders=folders,.files=files,.swf_files=swfs,.main_menu=main_menu,.index_valid=1};
    if(main_menu==1)menu_check_payload(fd,length,positions[menu_index],sizes[menu_index],flags,&r);
done:
    free(is_interface);free(names);free(positions);free(sizes);return r;
}
static MenuArchiveProbe menu_archive_probe(const char *root){
    MenuArchiveProbe invalid={0};
    if(!root)return invalid;
    char data[PATH_MAX],canonical[PATH_MAX],mapped[PATH_MAX],resolved[PATH_MAX];
    int n=snprintf(data,sizeof data,"%s/Data",root);
    struct stat st;
    if(n<0||(size_t)n>=sizeof data||lstat(data,&st)||!S_ISDIR(st.st_mode)||!realpath(data,canonical))return invalid;
    mapped[0]=0;
    host_path("C:\\Skyrim\\Data\\Skyrim - Interface.bsa",mapped,sizeof mapped);
    if(!mapped[0]||lstat(mapped,&st)||!S_ISREG(st.st_mode)||!realpath(mapped,resolved))return invalid;
    size_t prefix=strlen(canonical);
    if(strncmp(resolved,canonical,prefix)||resolved[prefix]!='/'||strchr(resolved+prefix+1,'/'))return invalid;
    int fd=open(resolved,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return invalid;
    MenuArchiveProbe r=menu_archive_probe_fd(fd);close(fd);return r;
}
