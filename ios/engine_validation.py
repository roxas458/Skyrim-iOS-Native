#!/usr/bin/env python3
"""Read-only local dependency and identity checks. No execution or modification."""
import hashlib
import pathlib
import stat
import struct
from pe_metadata import PE32

LOCAL_DLLS=("binkw32.dll","d3dx9_42.dll","x3daudio1_7.dll","steam_api.dll")
MAX_PE=128*1024*1024

def root_inventory(folder):
    if folder.is_symlink() or not folder.is_dir():
        raise ValueError("Select a real local installation folder")
    files={}
    duplicates=set()
    for path in folder.iterdir():
        name=path.name.casefold()
        if name in ("tesv.exe",)+LOCAL_DLLS:
            if name in files: duplicates.add(name)
            else: files[name]=path
    return files,duplicates

def read_pe(path):
    info=path.lstat()
    if not stat.S_ISREG(info.st_mode) or not 1024<=info.st_size<=MAX_PE:
        raise ValueError("Expected bounded regular PE file")
    with path.open("rb") as stream:
        data=stream.read(MAX_PE+1)
    if len(data)!=info.st_size or len(data)>MAX_PE:
        raise ValueError("File changed during review")
    return data,PE32(data)

def dependency_check(folder,imports):
    files,duplicates=root_inventory(folder)
    required=[name for name in LOCAL_DLLS if name in imports]
    items={}
    for name in required:
        path=files.get(name)
        if name in duplicates:
            items[name]={"state":"duplicate_name"}
            continue
        if path is None:
            items[name]={"state":"missing"}
            continue
        try:
            data,pe=read_pe(path)
            if not pe.characteristics&0x2000:
                raise ValueError("PE header does not mark file as a DLL")
            version=pe.version()
            items[name]={"state":"pe32_x86_dll","bytes":len(data),
                "sha256":hashlib.sha256(data).hexdigest(),
                "fixed_file_version":version["file"] if version else None}
        except (OSError,ValueError,struct.error) as error:
            items[name]={"state":"invalid","reason":str(error)}
    return {"required_local_dlls":required,"files":items,
            "local_dll_headers_passed":all(x["state"]=="pe32_x86_dll" for x in items.values()),
            "native_dll_execution_verified":False,
            "steam_authentication_verified":False}

def reference_compare(folder,reference,required,exe_sha):
    # The reference is supplied by the user from a verified original installation.
    # This proves byte equality only, not ownership or publisher authenticity.
    if folder.resolve()==reference.resolve():
        raise ValueError("Reference must be a separate original installation")
    candidate,dups=root_inventory(folder)
    original,original_dups=root_inventory(reference)
    result={}
    for name in ("tesv.exe",*required):
        a,b=candidate.get(name),original.get(name)
        if name in dups or name in original_dups:
            result[name]="duplicate_name"
        elif not a or not b:
            result[name]="missing"
        else:
            try:
                if a.samefile(b):raise ValueError("Reference points at the same file")
                ad,_=read_pe(a);bd,_=read_pe(b)
                ah=hashlib.sha256(ad).hexdigest()
                bh=hashlib.sha256(bd).hexdigest()
                if name=="tesv.exe" and ah!=exe_sha:
                    result[name]="candidate_changed"
                else:
                    result[name]="identical" if ah==bh else "different"
            except (OSError,ValueError,struct.error):
                result[name]="unreadable_or_same_file"
    return {"files":result,"all_match":all(v=="identical" for v in result.values()),
            "publisher_authenticity_verified":False,"authentication_verified":False}
