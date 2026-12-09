#pragma once
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern void host_path(const char *,char *,size_t);
typedef enum { RESOURCE_OK, RESOURCE_MISSING, RESOURCE_OUTSIDE_ROOT,
               RESOURCE_INVALID_HEADER, RESOURCE_IO_ERROR } ResourceState;

// Only fixed base resource names. Use the actual runtime path resolver,
// reject paths outside the selected Data directory, and read only a header.
static const char *const base_resources[]={
    "Skyrim.esm","Update.esm","Skyrim - Meshes.bsa","Skyrim - Textures.bsa",
    "Skyrim - Interface.bsa","Skyrim - Sounds.bsa"
};
#define BASE_RESOURCE_COUNT (sizeof base_resources/sizeof base_resources[0])

static ResourceState check_runtime_resource(const char *root,unsigned i) {
    if(!root||i>=BASE_RESOURCE_COUNT)return RESOURCE_IO_ERROR;
    char data[PATH_MAX],canonical[PATH_MAX],mapped[PATH_MAX],resolved[PATH_MAX],win[256];
    int len=snprintf(data,sizeof data,"%s/Data",root);
    if(len<0||(size_t)len>=sizeof data)return RESOURCE_IO_ERROR;
    struct stat st;
    if(lstat(data,&st)!=0)return RESOURCE_MISSING;
    if(!S_ISDIR(st.st_mode)||!realpath(data,canonical))return RESOURCE_OUTSIDE_ROOT;
    snprintf(win,sizeof win,"C:\\Skyrim\\Data\\%s",base_resources[i]);
    mapped[0]=0;
    host_path(win,mapped,sizeof mapped);
    if(!mapped[0]||lstat(mapped,&st)!=0)return RESOURCE_MISSING;
    if(!S_ISREG(st.st_mode)||!realpath(mapped,resolved))return RESOURCE_OUTSIDE_ROOT;
    size_t prefix=strlen(canonical);
    if(strncmp(resolved,canonical,prefix)||resolved[prefix]!='/'||
       strchr(resolved+prefix+1,'/'))return RESOURCE_OUTSIDE_ROOT;
    int fd=open(resolved,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return RESOURCE_IO_ERROR;
    unsigned char h[12]={0};
    int ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode);
    ssize_t got=ok?pread(fd,h,sizeof h,0):-1;
    close(fd);
    if(got<0)return RESOURCE_IO_ERROR;
    if(got!=(ssize_t)sizeof h)return RESOURCE_INVALID_HEADER;
    if(i<2)return memcmp(h,"TES4",4)==0?RESOURCE_OK:RESOURCE_INVALID_HEADER;
    return !memcmp(h,"BSA\0",4)&&h[4]==104&&!h[5]&&!h[6]&&!h[7]?
        RESOURCE_OK:RESOURCE_INVALID_HEADER;
}
static const char *resource_state_name(ResourceState s) {
    switch(s){
        case RESOURCE_OK:return "ok";
        case RESOURCE_MISSING:return "missing";
        case RESOURCE_OUTSIDE_ROOT:return "outside_root_or_not_regular";
        case RESOURCE_INVALID_HEADER:return "invalid_header";
        default:return "io_error";
    }
}
