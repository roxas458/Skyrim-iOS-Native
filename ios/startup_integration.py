#!/usr/bin/env python3
"""Bounded PE32 startup plan and native iOS preparation, with no guest execution."""
import hashlib
import json
import re
import struct

from dependency_audit import import_items
from pe_metadata import PE32

MAX_IMAGE = 128 * 1024 * 1024

def startup_plan(pe):
    if not 0 < pe.headers <= pe.size_image <= MAX_IMAGE or pe.base < 0x10000 or pe.base + pe.size_image > 0x10000000:
        raise ValueError("Unsupported image range")
    if any(va < pe.headers for _, va, extent, _, _, _ in pe.sections if extent):
        raise ValueError("Section overlaps PE headers")
    executable = [(va, va+extent) for _,va,extent,_,_,flags in pe.sections if flags & 0x20000000 and extent]
    if not any(a <= pe.entry < b for a,b in executable):
        raise ValueError("Entry not executable")
    image = bytearray(pe.size_image)
    image[:pe.headers] = pe.data[:pe.headers]
    sections = [(0,0,pe.headers)]
    for _,va,extent,rp,rs,_ in pe.sections:
        if rs:
            image[va:va+rs] = pe.data[rp:rp+rs]
            sections.append((va,rp,rs))
    def range_ok(address,size):
        rva = address - pe.base
        return 0 <= rva <= pe.size_image and 0 <= size <= pe.size_image-rva
    tls = dict(start=0,size=0,zero=0,index=0,callbacks=[])
    rva,size = pe.directory(9)
    if rva or size:
        if not rva or size < 24 or not range_ok(pe.base+rva,24):
            raise ValueError("Invalid TLS directory")
        pe.mapped(rva,24)
        start,end,index,callbacks,zero,_=struct.unpack_from("<6I",image,rva)
        if end < start or end-start+zero > 16*1024*1024 or not range_ok(start,end-start) or not range_ok(index,4):
            raise ValueError("Invalid TLS template or index")
        tls.update(start=start,size=end-start,zero=zero,index=index)
        if callbacks:
            for i in range(4096):
                slot=callbacks+i*4
                if not range_ok(slot,4): raise ValueError("TLS callback table out of image")
                target=struct.unpack_from("<I",image,slot-pe.base)[0]
                if not target: break
                if not any(a<=target-pe.base<b for a,b in executable):
                    raise ValueError("TLS callback is not executable")
                tls["callbacks"].append(target)
            else: raise ValueError("Unterminated TLS callbacks")
    imports=import_items(pe)
    auth=[(kind,dll,name) for kind,dll,name in imports if dll.startswith("steam_api")]
    # Map the normal import address table layout, not the original functions.
    slots=[]
    rva,size=pe.directory(1)
    if rva:
        for i in range(min(size//20,4096)):
            off=pe.mapped(rva+i*20,20)
            lookup,stamp,chain,dll_rva,iat=struct.unpack_from("<5I",pe.data,off)
            if not any((lookup,stamp,chain,dll_rva,iat)): break
            dll=pe.string(dll_rva).casefold()
            if not iat: raise ValueError("Missing IAT")
            for k in range(4096):
                val=pe.u32(pe.mapped((lookup or iat)+k*4,4))
                if not range_ok(pe.base+iat+k*4,4): raise ValueError("IAT outside image")
                if not val: break
                name="#"+str(val&65535) if val&0x80000000 else pe.string(val+2)
                slots.append((pe.base+iat+k*4,dll,name))
                if len(slots)>4096: raise ValueError("Too many IAT slots")
            else: raise ValueError("Unterminated IAT")
        else: raise ValueError("Unterminated import descriptors")
    if len({a for a,_,_ in slots})!=len(slots): raise ValueError("Duplicate IAT slots")
    # Only non-executable writable image regions; split around every IAT slot.
    excluded=sorted({a for a,_,_ in slots}|({tls["index"]} if tls["index"] else set()))
    writable=[]
    for _,va,extent,_,_,flags in pe.sections:
        if not extent or not (flags&0x80000000) or flags&0x20000000: continue
        a,b=pe.base+va,pe.base+va+extent
        for slot in excluded:
            if slot+4<=a or slot>=b: continue
            if a<slot:writable.append((a,slot))
            a=max(a,slot+4)
        if a<b:writable.append((a,b))
    if len(writable)>256: raise ValueError("Too many writable startup ranges")
    return dict(base=pe.base,image_size=pe.size_image,entry=pe.base+pe.entry,
                writable=writable,
                file_size=len(pe.data),file_sha256=hashlib.sha256(pe.data).hexdigest(),
                sections=sections,tls=tls,iat_slots=slots,authentication_import_count=len(auth),
                delay_import_present=bool(pe.directory(13)[0]))

def header(plan):
    t=plan["tls"]
    lines=["#pragma once",
           f'#define STARTUP_FILE_SHA "{plan["file_sha256"]}"',
           f'#define STARTUP_FILE_SIZE {plan["file_size"]}u',
           f'#define STARTUP_IMAGE_BASE {plan["base"]}u',
           f'#define STARTUP_IMAGE_SIZE {plan["image_size"]}u',
           f'#define STARTUP_TLS_START {t["start"]}u',
           f'#define STARTUP_TLS_SIZE {t["size"]}u',
           f'#define STARTUP_TLS_ZERO {t["zero"]}u',
           f'#define STARTUP_TLS_INDEX {t["index"]}u',
           f'#define STARTUP_CALLBACK_COUNT {len(t["callbacks"])}u',
           f'#define STARTUP_AUTH_IMPORT_COUNT {plan["authentication_import_count"]}u',
           f'#define STARTUP_DELAY_IMPORT {int(plan["delay_import_present"])}',
           "static const uint32_t startup_sections[][3]={"]
    lines += ["{"+",".join(str(v)+"u" for v in row)+"}," for row in plan["sections"]]
    lines += ["};","static const uint32_t startup_writable[][2]={"]
    lines += ["{"+",".join(str(v)+"u" for v in row)+"}," for row in plan["writable"]]
    lines += ["{0,0}};","static const uint32_t startup_callbacks[]={"]
    lines += [str(v)+"u," for v in t["callbacks"]]
    lines += ["0};","static const NativeImportSlot startup_slots[]={"]
    for address,dll,name in plan["iat_slots"]:
        if not re.fullmatch(r"[A-Za-z0-9_.-]+",dll) or not re.fullmatch(r"[A-Za-z0-9_@?$.#-]+",name):
            raise ValueError("Invalid import spelling")
        lines.append("{"+str(address)+"u,"+json.dumps(dll)+","+json.dumps(name)+"},")
    lines += ["{0,0,0}};",""]
    return "\n".join(lines)

NATIVE = r'''
#import <CommonCrypto/CommonDigest.h>
#import <Metal/Metal.h>
#import "FNVGuestMemory.h"
#include "RuntimeEntryPreparation.h"
#include "MenuArchiveProbe.h"
extern int host_probe_original_entry(CPU *,uint32_t,uint32_t *);
extern unsigned host_entry_probe_trace(uint32_t *,unsigned);
extern int host_entry_probe_static_import_supported(const char *,const char *);
extern unsigned host_entry_probe_returns(uint32_t *,unsigned);
extern unsigned host_entry_probe_native_count(void);
extern const char *host_entry_probe_stop_reason(void);
extern const char *host_entry_probe_requested_export(void);
extern const char *host_entry_probe_export_at(unsigned);
extern void host_entry_probe_image(uint32_t,uint32_t);
extern int host_entry_probe_writable(uint32_t,uint32_t);
extern int fnv_startup_graphics_probe(unsigned *,unsigned *);
static NSDictionary *entryImportDescription(uint32_t addr){
    if(addr>=IMPORT_THUNK_BASE && !((addr-IMPORT_THUNK_BASE)%4u)){
        unsigned index=(addr-IMPORT_THUNK_BASE)/4u;
        if(index<(unsigned)host_import_count && index<MAX_IMPORTS){
            HostImport *h=&host_imports[index];
            return @{@"address":@(addr),@"index":@(index),@"dll":@(h->dll),@"name":@(h->name)};
        }
    }
    return @{@"address":@(addr),@"kind":@"unresolved_or_nonimport_dispatch"};
}
#include "StartupInventory.h"
#include <stdlib.h>
#include <stdio.h>
#include <sys/stat.h>

// Check the local base resource headers without reading or uploading assets.
static NSArray<NSString *> *missingBaseResources(NSURL *gameRoot) {
    NSURL *folder=[gameRoot URLByAppendingPathComponent:@"Data" isDirectory:YES];
    NSArray *required=@[@"skyrim.esm",@"update.esm",@"skyrim - meshes.bsa",
        @"skyrim - textures.bsa",@"skyrim - interface.bsa",@"skyrim - sounds.bsa"];
    NSMutableDictionary *files=[NSMutableDictionary new];
    NSMutableSet *duplicates=[NSMutableSet new];
    struct stat directory;
    if(!lstat(folder.fileSystemRepresentation,&directory)&&S_ISDIR(directory.st_mode)){
        for(NSURL *url in [NSFileManager.defaultManager contentsOfDirectoryAtURL:folder
            includingPropertiesForKeys:nil options:0 error:nil]){
            NSString *key=url.lastPathComponent.lowercaseString;
            if(![required containsObject:key])continue;
            if(files[key])[duplicates addObject:key];
            else files[key]=url;
        }
    }
    NSMutableArray *bad=[NSMutableArray new];
    for(NSString *key in required){
        NSURL *url=files[key];
        struct stat st;
        if(!url||[duplicates containsObject:key]||lstat(url.fileSystemRepresentation,&st)||
            !S_ISREG(st.st_mode)||st.st_size<12){[bad addObject:key];continue;}
        FILE *stream=fopen(url.fileSystemRepresentation,"rb");
        unsigned char h[12]={0};
        size_t got=stream?fread(h,1,sizeof h,stream):0;
        if(stream)fclose(stream);
        BOOL ok=got==sizeof h&&([key hasSuffix:@".esm"]?
            !memcmp(h,"TES4",4):(!memcmp(h,"BSA\0",4)&&h[4]==104&&!h[5]&&!h[6]&&!h[7]));
        if(!ok)[bad addObject:key];
    }
    return bad;
}

// Independent Metal smoke test, not the original game's D3D9 renderer.
static NSDictionary *metalStartupCheck(void){
    id<MTLDevice> d=MTLCreateSystemDefaultDevice();
    id<MTLCommandQueue> q=[d newCommandQueue];
    id<MTLBuffer> b=[d newBufferWithLength:64 options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
    desc.usage=MTLTextureUsageRenderTarget;
    id<MTLTexture> t=[d newTextureWithDescriptor:desc];
    id<MTLCommandBuffer> cmd=[q commandBuffer];
    id<MTLBlitCommandEncoder> enc=[cmd blitCommandEncoder];
    BOOL ok=NO;
    if(b&&enc){[enc fillBuffer:b range:NSMakeRange(0,64) value:0x5a];[enc endEncoding];
        [cmd commit];[cmd waitUntilCompleted];
        if(cmd.status==MTLCommandBufferStatusCompleted){
            const unsigned char *bytes=b.contents;ok=bytes!=NULL;
            for(unsigned i=0;ok&&i<64;i++)if(bytes[i]!=0x5a)ok=NO;
        }
    }else if(enc)[enc endEncoding];
    return @{@"device":@(d!=nil),@"command_queue":@(q!=nil),@"render_target":@(t!=nil),
        @"gpu_buffer_roundtrip":@(ok),@"original_game_renderer_verified":@NO};
}
static NSDictionary *prepareOriginalImage(NSURL *gameRoot) {
    NSMutableDictionary *r=[@{@"schema":@1,@"version":@"0.10.0-probe",
        @"image_mapped":@NO,@"thread_prepared":@NO,@"tls_template_verified":@NO,
        @"tls_callbacks_executed":@NO,@"original_game_executed":@NO,
        @"authentication_verified":@NO,@"game_build_ready":@NO,
        @"steam_import_count":@(STARTUP_AUTH_IMPORT_COUNT),
        @"delay_import_present":@(STARTUP_DELAY_IMPORT!=0),
        @"runtime_import_tests_passed":@NO,@"entry_stack_prepared":@NO} mutableCopy];
    r[@"metal_preflight"]=metalStartupCheck();
    MenuArchiveProbe menu=menu_archive_probe(gameRoot.fileSystemRepresentation);
    r[@"menu_resources"]=@{@"index_valid":@(menu.index_valid!=0),@"folders":@(menu.folders),
        @"files":@(menu.files),@"swf_files":@(menu.swf_files),@"mainmenu_entries":@(menu.main_menu),
        @"payload_checked":@(menu.menu_payload_checked!=0),@"swf_header_valid":@(menu.menu_payload_valid!=0),
        @"swf_version":@(menu.menu_swf_version),@"swf_uncompressed_bytes":@(menu.menu_uncompressed_bytes),
        @"scaleform_initialized":@NO,@"original_menu_rendered":@NO};
    NSArray *missing=missingBaseResources(gameRoot);
    r[@"missing_or_invalid_base_resources"]=missing;
    r[@"base_resource_headers_passed"]=@(missing.count==0);
    NSMutableDictionary *resourceStates=[NSMutableDictionary new];
    unsigned routed=0;
    for(unsigned i=0;i<BASE_RESOURCE_COUNT;i++){
        ResourceState state=check_runtime_resource(gameRoot.fileSystemRepresentation,i);
        resourceStates[@(base_resources[i])]=@(resource_state_name(state));
        if(state==RESOURCE_OK)routed++;
    }
    r[@"runtime_resource_states"]=resourceStates;
    r[@"runtime_resource_count"]=@(BASE_RESOURCE_COUNT);
    r[@"runtime_resources_readable"]=@(routed);
    r[@"runtime_resource_routing_passed"]=@(routed==BASE_RESOURCE_COUNT&&missing.count==0);
    r[@"entry_preparation_passed"]=@NO;
    r[@"original_entry_called"]=@NO;
    NSURL *exe=[gameRoot URLByAppendingPathComponent:@"TESV.exe"];
    struct stat st;
    if(lstat(exe.fileSystemRepresentation,&st)||!S_ISREG(st.st_mode)||st.st_size!=STARTUP_FILE_SIZE) {
        r[@"error"]=@"Select your matching local TESV.exe in the Skyrim folder."; return r;
    }
    NSData *bytes=[NSData dataWithContentsOfURL:exe options:0 error:nil];
    if(bytes.length!=STARTUP_FILE_SIZE) { r[@"error"]=@"Executable read failed";return r; }
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(bytes.bytes,(CC_LONG)bytes.length,digest);
    char hex[65];
    for(unsigned i=0;i<sizeof digest;i++)snprintf(hex+2*i,3,"%02x",digest[i]);
    if(strcmp(hex,STARTUP_FILE_SHA)) {r[@"error"]=@"Executable does not match the compiled build";return r;}
    if(MEM||host_import_count) {r[@"error"]=@"Restart the application before preparing another image";return r;}
    uint8_t *guest=fnv_reserve_guest();
    if(guest==MAP_FAILED){r[@"error"]=@"Guest memory reservation failed";return r;}
    // The layout was range-checked at build time and the complete local file
    // hash must match. Still check the copy ranges before every copy.
    for(unsigned i=0;i<sizeof startup_sections/sizeof startup_sections[0];i++) {
        uint64_t va=startup_sections[i][0],off=startup_sections[i][1],len=startup_sections[i][2];
        if(va+len>STARTUP_IMAGE_SIZE||off+len>bytes.length){
            munmap(guest,1ull<<32);r[@"error"]=@"Invalid section bounds";return r;
        }
        memcpy(guest+STARTUP_IMAGE_BASE+va,(const uint8_t*)bytes.bytes+off,len);
    }
    uint8_t *tls=NULL;
    if(STARTUP_TLS_INDEX){
        tls=calloc(1,STARTUP_TLS_SIZE+STARTUP_TLS_ZERO+1u);
        if(!tls){munmap(guest,1ull<<32);r[@"error"]=@"TLS allocation failed";return r;}
        memcpy(tls,guest+STARTUP_TLS_START,STARTUP_TLS_SIZE);
    }
    MEM=guest;host_image_base=STARTUP_IMAGE_BASE;
    host_entry_probe_image(STARTUP_IMAGE_BASE,STARTUP_IMAGE_SIZE);
    unsigned writableCount=0;
    for(unsigned i=0;startup_writable[i][0];i++){
        if(!host_entry_probe_writable(startup_writable[i][0],startup_writable[i][1])){
            r[@"error"]=@"Writable startup range rejected";return r;
        }
        writableCount++;
    }
    r[@"startup_writable_ranges"]=@(writableCount);
    r[@"image_mapped"]=@YES;
    host_tls_template=tls;host_tls_template_size=STARTUP_TLS_SIZE;
    host_tls_block_size=STARTUP_TLS_SIZE+STARTUP_TLS_ZERO;
    if(STARTUP_TLS_INDEX)P32(STARTUP_TLS_INDEX,0);
    // Prepare the real host thread and validate the resulting TEB/TLS state.
    // No guest function, including TLS callbacks or entry point, is invoked.
    char exeName[]="TESV.exe";
    char *args[]={exeName,NULL};
    host_init_args(1,args);
    static CPU cpu;
    host_thread_init(&cpu,1u<<20);
    uint32_t teb=REG(&cpu,272);
    BOOL threadOK=teb && G32(teb+0x18)==teb && REG(&cpu,R_ESP)>=G32(teb+8) &&
                  REG(&cpu,R_ESP)<G32(teb+4);
    r[@"thread_prepared"]=@(threadOK);
    BOOL tlsOK=!STARTUP_TLS_INDEX;
    if(threadOK&&STARTUP_TLS_INDEX) {
        uint32_t array=G32(teb+0x2c),block=array?G32(array):0;
        tlsOK=block && !memcmp(MEM+block,tls,STARTUP_TLS_SIZE);
        if(tlsOK)for(unsigned i=0;i<STARTUP_TLS_ZERO;i++)if(MEM[block+STARTUP_TLS_SIZE+i]){tlsOK=NO;break;}
    }
    r[@"tls_template_verified"]=@(tlsOK);
    unsigned missingCallbacks=0,missingImports=0,steamSlots=0;
    for(unsigned i=0;i<STARTUP_CALLBACK_COUNT;i++)if(!rt_has_fn(startup_callbacks[i]))missingCallbacks++;
    for(unsigned i=0;startup_slots[i].address;i++){
        if(!strncmp(startup_slots[i].dll,"steam_api",9)){steamSlots++;continue;}
        if(!host_find_shim(startup_slots[i].dll,startup_slots[i].name))missingImports++;
    }
    r[@"tls_callbacks"]=@(STARTUP_CALLBACK_COUNT);
    r[@"missing_tls_callbacks"]=@(missingCallbacks);
    r[@"missing_nonsteam_import_registrations"]=@(missingImports);
    // Inventory all static imports up front instead of mistaking the first
    // stopped import for the only remaining compatibility task.
    NSMutableArray *pendingImports=[NSMutableArray new];
    unsigned admitted=0;
    for(unsigned i=0;startup_slots[i].address;i++){
        const NativeImportSlot *slot=&startup_slots[i];
        if(!strncasecmp(slot->dll,"steam_api",9))continue;
        if(host_entry_probe_static_import_supported(slot->dll,slot->name))admitted++;
        else [pendingImports addObject:@{@"dll":@(slot->dll),@"name":@(slot->name),
                  @"registered":@(host_find_shim(slot->dll,slot->name)!=NULL)}];
    }
    r[@"startup_static_import_coverage"]=@{@"allowed_by_policy":@(admitted),
        @"outside_probe_policy":@(pendingImports.count),@"pending_imports":pendingImports,
        @"scope":@"static import inventory; not a claim of runtime correctness"};
    r[@"steam_iat_slots_unmodified"]=@(steamSlots);
    r[@"iat_bound"]=@NO;
    r[@"nonsteam_iat_bound"]=@NO;
    r[@"nonsteam_iat_bound_count"]=@0;
    r[@"entry_symbol_present"]=@(rt_has_fn(PRODUCTION_ENTRY));
    if(!threadOK||!tlsOK||missingCallbacks||missingImports||STARTUP_DELAY_IMPORT){
        r[@"error"]=@"Startup preparation incomplete; no imports changed";return r;
    }
    uint32_t protectedBefore[STARTUP_AUTH_IMPORT_COUNT+1]={0};
    unsigned protectedSaved=0;
    for(unsigned i=0;startup_slots[i].address;i++){
        if(!strncasecmp(startup_slots[i].dll,"steam_api",9)){
            if(protectedSaved>=STARTUP_AUTH_IMPORT_COUNT){r[@"error"]=@"Protected import inventory mismatch";return r;}
            protectedBefore[protectedSaved++]=G32(startup_slots[i].address);
        }
    }
    if(protectedSaved!=STARTUP_AUTH_IMPORT_COUNT){r[@"error"]=@"Protected import count mismatch";return r;}
    NativeBindingResult binding=native_bind_imports(startup_slots,
        sizeof startup_slots/sizeof startup_slots[0]-1,
        STARTUP_IMAGE_BASE,STARTUP_IMAGE_SIZE);
    r[@"nonsteam_iat_bound"]=@(binding.verified!=0);
    r[@"nonsteam_iat_bound_count"]=@(binding.bound);
    r[@"protected_iat_slots_preserved"]=@(binding.verified!=0 && binding.protected_count==steamSlots);
    r[@"missing_binding_registrations"]=@(binding.missing);
    if(!binding.verified){
        r[@"error"]=@"Native import binding validation failed";return r;
    }
    RuntimeEntryResult runtime=runtime_prepare_entry(startup_slots,
        sizeof startup_slots/sizeof startup_slots[0]-1,&cpu,PRODUCTION_ENTRY);
    r[@"entry_symbol_present"]=@(runtime.entry_present!=0);
    r[@"entry_stack_prepared"]=@(runtime.stack_prepared!=0);
    r[@"runtime_import_tests"]=@(runtime.tested);
    r[@"runtime_import_tests_successful"]=@(runtime.passed);
    r[@"runtime_import_tests_failed"]=@(runtime.failed);
    r[@"runtime_import_tests_passed"]=@(runtime.tested>0&&runtime.tested==runtime.passed&&!runtime.failed);
    r[@"entry_preparation_passed"]=@(runtime.entry_present&&runtime.stack_prepared&&
        runtime.tested>0&&runtime.tested==runtime.passed&&!runtime.failed&&binding.verified&&
        [r[@"runtime_resource_routing_passed"] boolValue]&&tlsOK);
    r[@"entry_probe_attempted"]=@NO;
    if([r[@"entry_preparation_passed"] boolValue] && STARTUP_CALLBACK_COUNT==0 &&
       [r[@"protected_iat_slots_preserved"] boolValue]){
        uint32_t sp=REG(&cpu,R_ESP);
        uint32_t teb=REG(&cpu,272);
        if(sp>=G32(teb+8)+4u && sp<G32(teb+4)){
            NSURL *docs=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
            NSURL *journal=[docs URLByAppendingPathComponent:@"EngineRuntimeProbe.json"];
            NSDictionary *pending=@{@"version":@"0.10.0-probe",@"stage":@"entry_probe_pending",
                @"authentication_verified":@NO,@"game_build_ready":@NO};
            NSData *data=[NSJSONSerialization dataWithJSONObject:pending options:NSJSONWritingPrettyPrinted error:nil];
            if(docs&&data&&[data writeToURL:journal options:NSDataWritingAtomic error:nil]){
                CPU scratch=cpu;
                uint32_t saved=G32(sp-4);
                P32(sp-4,HOST_EXIT_THUNK);SETREG(&scratch,R_ESP,sp-4);
                ST(scratch.r+4256,0x027F,2);
                uint32_t stop=0;
                r[@"entry_probe_attempted"]=@YES;
                int code=host_probe_original_entry(&scratch,PRODUCTION_ENTRY,&stop);
                P32(sp-4,saved);
                unsigned checked=0,unchanged=0;
                for(unsigned i=0;startup_slots[i].address;i++){
                    if(!strncasecmp(startup_slots[i].dll,"steam_api",9)){
                        if(checked<protectedSaved&&G32(startup_slots[i].address)==protectedBefore[checked])unchanged++;
                        checked++;
                    }
                }
                r[@"protected_iat_post_entry_checked"]=@(checked);
                r[@"protected_iat_post_entry_unchanged"]=@(unchanged);
                r[@"protected_iat_post_entry_preserved"]=@(checked==protectedSaved&&unchanged==checked);
                r[@"entry_probe_status"]=@(code);
                r[@"entry_probe_stop_address"]=@(stop);
                uint32_t trace[512]={0};
                unsigned count=host_entry_probe_trace(trace,512);
                NSMutableArray *completed=[NSMutableArray arrayWithCapacity:count];
                uint32_t returns[512]={0};
                unsigned returned=host_entry_probe_returns(returns,512);
                for(unsigned i=0;i<count;i++){
                    NSMutableDictionary *call=[entryImportDescription(trace[i]) mutableCopy];
                    if(i<returned)call[@"return_eax"]=@(returns[i]);
                    const char *requested=host_entry_probe_export_at(i);
                    if(requested&&*requested)call[@"requested_export"]=@(requested);
                    [completed addObject:call];
                }
                r[@"entry_native_dispatch_count"]=@(host_entry_probe_native_count());
                r[@"entry_stop_reason"]=@(host_entry_probe_stop_reason());
                const char *blockedExport=host_entry_probe_requested_export();
                if(blockedExport&&*blockedExport)r[@"entry_requested_export"]=@(blockedExport);
                uint32_t stopSp=REG(&scratch,R_ESP);
                if(code==90 && stopSp>=G32(teb+8) && (uint64_t)stopSp+4u<=G32(teb+4)){
                    NSMutableArray *arguments=[NSMutableArray array];
                    for(unsigned i=0;i<4;i++){
                        if((uint64_t)stopSp+8u+4u*i>G32(teb+4))break;
                        [arguments addObject:@(G32(stopSp+4u+4u*i))];
                    }
                    r[@"entry_stop_stack_words"]=arguments;
                }
                r[@"entry_imports_completed"]=completed;
                r[@"entry_imports_completed_count"]=@(count);
                r[@"entry_import_limit"]=@512;
                if(code==90||code==92)r[@"entry_stop_target"]=entryImportDescription(stop);
                r[@"entry_probe_boundary_reached"]=@(code==90);
                r[@"original_entry_called"]=@(code>=0);
                r[@"original_game_executed"]=@NO;
                r[@"game_build_ready"]=@NO;
                r[@"error"]=![r[@"protected_iat_post_entry_preserved"] boolValue]?@"Protected import integrity check failed; launch blocked":code==90?@"Original startup probe stopped at an unapproved dispatch or limit.":
                    @"Original entry probe ended; no game launch verified.";
                NSData *final=[NSJSONSerialization dataWithJSONObject:r options:NSJSONWritingPrettyPrinted error:nil];
                if(final)[final writeToURL:journal options:NSDataWritingAtomic error:nil];
                return r;
            }
        }
    }
    r[@"error"]=@"Entry probe not attempted: preparation or journal incomplete.";
    return r;
}
'''

def adapt_app(app):
    anchor="extern const int rt_fn_count;"
    if app.count(anchor)!=1: raise ValueError("Unexpected production app")
    app=app.replace(anchor,anchor+"\n"+NATIVE)
    app=app.replace('Skyrim Native 0.8.2','Skyrim Native 0.10.0-probe')
    anchor="    self.status.text=message;"
    if app.count(anchor)!=1: raise ValueError("Unexpected status anchor")
    app=app.replace(anchor,anchor+r'''
    UIButton *prepare=[UIButton buttonWithType:UIButtonTypeSystem];
    [prepare setTitle:@"Test original runtime startup" forState:UIControlStateNormal];
    prepare.translatesAutoresizingMaskIntoConstraints=NO;
    [prepare addTarget:self action:@selector(prepareEngine:) forControlEvents:UIControlEventTouchUpInside];
    prepare.enabled=paths&&dispatchOK;
    [self.view addSubview:prepare];
    [NSLayoutConstraint activateConstraints:@[
        [prepare.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [prepare.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor constant:-12]
    ]];
''')
    anchor="\n@end\n@interface ProductionDelegate"
    if app.count(anchor)!=1: raise ValueError("Unexpected controller end")
    app=app.replace(anchor,r'''
- (void)prepareEngine:(UIButton *)button {
    button.enabled=NO;
    self.status.text=@"Preparing guarded runtime startup test.";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSMutableDictionary *result=[prepareOriginalImage(self.environment.gameRoot) mutableCopy];
        NSURL *docs=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
        NSData *data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nil];
        NSURL *report=[docs URLByAppendingPathComponent:@"EngineRuntimeDiagnostics.json"];
        BOOL saved=docs&&data&&[data writeToURL:report options:NSDataWritingAtomic error:nil];
        // Preserve the original execution report before entering the independent GPU test.
        if(saved&&MEM&&[result[@"entry_preparation_passed"] boolValue]&&
           [result[@"protected_iat_post_entry_preserved"] boolValue]&&
           [result[@"metal_preflight"][@"gpu_buffer_roundtrip"] boolValue]){
            NSURL *graphicsURL=[docs URLByAppendingPathComponent:@"GraphicsDiagnostics.json"];
            NSDictionary *pending=@{@"version":@"0.10.0",@"state":@"running",
                @"original_game_renderer_verified":@NO,@"synthetic_bridge_test":@YES};
            NSData *journal=[NSJSONSerialization dataWithJSONObject:pending options:NSJSONWritingPrettyPrinted error:nil];
            if(journal&&[journal writeToURL:graphicsURL options:NSDataWritingAtomic error:nil]){
                unsigned frames=0,pixels=0;
                int rc=fnv_startup_graphics_probe(&frames,&pixels);
                NSDictionary *graphics=@{@"version":@"0.10.0",@"state":rc==0?@"passed":@"failed",
                    @"result":@(rc),@"completed_frames":@(frames),@"verified_pixels":@(pixels),
                    @"expected_frames":@3,@"synthetic_bridge_test":@YES,
                    @"original_game_renderer_verified":@NO};
                fnv_ios_boot_finish(rc);
                NSData *gdata=[NSJSONSerialization dataWithJSONObject:graphics options:NSJSONWritingPrettyPrinted error:nil];
                if(gdata)[gdata writeToURL:graphicsURL options:NSDataWritingAtomic error:nil];
                result[@"d3d9_metal_bridge"]=graphics;
                data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nil];
                saved=data&&[data writeToURL:report options:NSDataWritingAtomic error:nil];
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.text=[NSString stringWithFormat:@"PE mapped: %@\nThread: %@\nTLS: %@\nNative IAT: %@ (%@)\nRuntime calls: %@ / %@\nEntry stack: %@\nData VFS: %@ / %@\nEntry preparation: %@\nStartup imports: %@\nStop: %@\nMenu archive: %@\nD3D9 bridge: %@ (%@/3 frames)\n%@\n%@",
                [result[@"image_mapped"] boolValue]?@"YES":@"NO",
                [result[@"thread_prepared"] boolValue]?@"YES":@"NO",
                [result[@"tls_template_verified"] boolValue]?@"YES":@"NO",
                [result[@"nonsteam_iat_bound"] boolValue]?@"YES":@"NO",result[@"nonsteam_iat_bound_count"]?:@0,
                result[@"runtime_import_tests_successful"]?:@0,result[@"runtime_import_tests"]?:@0,
                [result[@"entry_stack_prepared"] boolValue]?@"YES":@"NO",
                result[@"runtime_resources_readable"]?:@0,result[@"runtime_resource_count"]?:@0,
                [result[@"entry_preparation_passed"] boolValue]?@"YES":@"INCOMPLETE",
                result[@"entry_imports_completed_count"]?:@0,
                result[@"entry_requested_export"]?:result[@"entry_stop_target"][@"name"]?:@"none / unresolved",
                [result[@"menu_resources"][@"index_valid"] boolValue]?([result[@"menu_resources"][@"mainmenu_entries"] unsignedIntValue]==1?([result[@"menu_resources"][@"swf_header_valid"] boolValue]?@"SWF header valid":@"startmenu found, payload unverified"):@"startmenu not confirmed"):@"index unverified",
                result[@"d3d9_metal_bridge"][@"state"]?:@"not tested",result[@"d3d9_metal_bridge"][@"completed_frames"]?:@0,
                result[@"error"]?:@"Game launch blocked",
                saved?@"EngineRuntimeDiagnostics.json saved":@"Diagnostic write failed"];
            if(!MEM)button.enabled=YES;
        });
    });
}
@end
@interface ProductionDelegate''')
    return app

def self_test():
    from boot_fixture import image
    original=image()
    p=startup_plan(PE32(original))
    assert p["entry"]==0x401000 and p["iat_slots"]==[(0x402050,"kernel32.dll","GetCurrentProcessId")]
    assert p["tls"]["callbacks"]==[] and p["authentication_import_count"]==0
    b=bytearray(original)
    # Synthetic TLS in the existing writable fixture section.
    struct.pack_into("<II",b,0x98+96+9*8,0x2100,24)
    struct.pack_into("<6I",b,1536+0x100,0x402140,0x402144,0x402148,0x402150,8,0)
    struct.pack_into("<II",b,1536+0x150,0x401100,0)
    p=startup_plan(PE32(bytes(b)))
    assert p["tls"]["size"]==4 and p["tls"]["zero"]==8 and p["tls"]["callbacks"]==[0x401100]
    assert "STARTUP_CALLBACK_COUNT 1u" in header(p)
    struct.pack_into("<I",b,1536+0x150,0x402100)
    try: startup_plan(PE32(bytes(b)))
    except ValueError: pass
    else: raise AssertionError("Non-executable TLS callback accepted")
    print("PASS: startup PE layout, IAT, TLS template and callback validation")

if __name__=="__main__":
    self_test()
