#pragma once
#include "GameResourceIntegration.h"
#include <stdint.h>
#include <strings.h>

typedef struct {
    unsigned folders,files,swf_files,main_menu;
    int index_valid;
} MenuArchiveProbe;
static uint32_t menu_u32(const unsigned char *p){
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static int menu_read(int fd,uint64_t limit,uint64_t off,void *out,size_t n){
    return off<=limit&&n<=limit-off&&pread(fd,out,n,(off_t)off)==(ssize_t)n;
}
// Skyrim LE BSA v104: inspect the directory and filename tables, not the
// copyrighted payload. No extraction, execution or modification of assets.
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
    if(!is_interface||!names)goto done;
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
            is_interface[ordinal++]=(unsigned char)interface_folder;
            cursor+=16;
        }
    }
    if(ordinal!=files||seen_names!=folder_names||cursor!=names_start||
       !menu_read(fd,length,names_start,names,file_names))goto done;
    size_t pos=0;unsigned swfs=0,main_menu=0;
    for(uint32_t i=0;i<files;i++){
        if(pos>=file_names)goto done;
        const unsigned char *p=names+pos,*end=memchr(p,0,file_names-pos);
        if(!end||end==p)goto done;
        size_t n=(size_t)(end-p);
        if(n>=4&&!strcasecmp((const char *)p+n-4,".swf"))swfs++;
        if(is_interface[i]&&!strcasecmp((const char *)p,"mainmenu.swf"))main_menu++;
        pos+=n+1;
    }
    if(pos!=file_names)goto done;
    r=(MenuArchiveProbe){folders,files,swfs,main_menu,1};
done:
    free(is_interface);free(names);return r;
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
