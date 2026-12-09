"""Read bounded PE32 metadata without loading or modifying the executable."""
import struct

EXPECTED_VERSION = "1.9.32.0.8"
# VS_FIXEDFILEINFO contains four numeric fields, unlike textual file
# version strings that may include an extra build component.
EXPECTED_FIXED_VERSION = "1.9.32.0"

class PE32:
    def __init__(self,data):
        self.data=data
        if len(data)<64 or data[:2]!=b"MZ":
            raise ValueError("Not a PE executable")
        pe=self.u32(0x3c)
        if pe<64 or pe+24>len(data) or data[pe:pe+4]!=b"PE\0\0":
            raise ValueError("Invalid PE header")
        machine,count,optsz=self.u16(pe+4),self.u16(pe+6),self.u16(pe+20)
        self.characteristics=self.u16(pe+22)
        opt=pe+24
        if machine!=0x14c or optsz<96 or not 1<=count<=96:
            raise ValueError("Expected 32-bit x86 PE")
        if opt+optsz+count*40>len(data) or self.u16(opt)!=0x10b:
            raise ValueError("Invalid or truncated PE32 optional header")
        self.entry=self.u32(opt+16)
        self.base=self.u32(opt+28)
        self.size_image=self.u32(opt+56)
        self.headers=self.u32(opt+60)
        if not self.size_image or not 0<self.headers<=len(data):
            raise ValueError("Invalid image or header size")
        self.dirs=[]
        n=min(self.u32(opt+92),16)
        if 96+n*8>optsz:
            raise ValueError("Truncated PE data directories")
        for i in range(n):
            self.dirs.append(struct.unpack_from("<II",data,opt+96+i*8))
        self.sections=[]
        for i in range(count):
            o=opt+optsz+i*40
            name=data[o:o+8].split(b"\0",1)[0].decode("ascii","replace")
            vs,va,rs,rp=struct.unpack_from("<4I",data,o+8)
            flags=self.u32(o+36)
            extent=max(vs,rs)
            if extent and (va>=self.size_image or extent>self.size_image-va):
                raise ValueError("Invalid section virtual bounds")
            if rs and (rp>len(data) or rs>len(data)-rp):
                raise ValueError("Invalid section file bounds")
            self.sections.append((name,va,extent,rp,rs,flags))
        intervals=sorted((va,va+extent) for _,va,extent,_,_,_ in self.sections if extent)
        if any(a[1]>b[0] for a,b in zip(intervals,intervals[1:])):
            raise ValueError("Overlapping PE virtual sections")
    def u16(self,o): return struct.unpack_from("<H",self.data,o)[0]
    def u32(self,o): return struct.unpack_from("<I",self.data,o)[0]
    def directory(self,i): return self.dirs[i] if i<len(self.dirs) else (0,0)
    def mapped(self,rva,size):
        if rva<0 or size<0 or rva+size>self.size_image:
            raise ValueError("RVA outside image")
        if rva<self.headers and size<=self.headers-rva:
            return rva
        for _,va,extent,rp,rs,_ in self.sections:
            if va<=rva<va+extent and size<=rs-(rva-va):
                return rp+(rva-va)
        raise ValueError("RVA has no file backing")
    def string(self,rva):
        out=bytearray()
        for i in range(260):
            b=self.data[self.mapped(rva+i,1)]
            if not b:
                if not out: raise ValueError("Empty import name")
                return out.decode("ascii")
            if b<32 or b>126: raise ValueError("Invalid import name")
            out.append(b)
        raise ValueError("Import name exceeds limit")
    def imports(self):
        rva,size=self.directory(1)
        if not rva and not size: return []
        if not rva or size<20 or size>1024*1024:
            raise ValueError("Invalid import directory size")
        dlls=set()
        for i in range(min(size//20,4096)):
            o=self.mapped(rva+i*20,20)
            fields=struct.unpack_from("<5I",self.data,o)
            if not any(fields): return sorted(dlls)
            if not fields[3]: raise ValueError("Missing import name")
            dlls.add(self.string(fields[3]).casefold())
        raise ValueError("Import directory has no bounded terminator")
    def version(self):
        root,size=self.directory(2)
        if not root and not size: return None
        if not root or size<16 or size>64*1024*1024:
            raise ValueError("Invalid resource directory")
        def resource(rel,n):
            if rel<0 or rel+n>size:
                raise ValueError("Resource offset out of bounds")
            return self.mapped(root+rel,n)
        def entries(rel):
            o=resource(rel,16)
            count=self.u16(o+12)+self.u16(o+14)
            if count>4096: raise ValueError("Too many resource entries")
            o=resource(rel+16,count*8)
            return [struct.unpack_from("<II",self.data,o+i*8) for i in range(count)]
        versions=[]
        for name,ptr in entries(0):
            if name!=16: continue
            if not ptr&0x80000000: raise ValueError("Malformed version resource type")
            for _,child in entries(ptr&0x7fffffff):
                if not child&0x80000000: raise ValueError("Malformed version resource name")
                for _,leaf in entries(child&0x7fffffff):
                    if leaf&0x80000000: raise ValueError("Malformed version resource language")
                    o=resource(leaf,16)
                    rva,n=struct.unpack_from("<II",self.data,o)
                    if n<92 or n>1024*1024: raise ValueError("Invalid version resource length")
                    off=self.mapped(rva,n)
                    block=self.data[off:off+n]
                    length,value_len,kind=struct.unpack_from("<HHH",block)
                    key="VS_VERSION_INFO\0".encode("utf-16le")
                    if length>n or length<92 or value_len<52 or kind!=0 or block[6:6+len(key)]!=key:
                        raise ValueError("Invalid VS_VERSION_INFO")
                    pos=(6+len(key)+3)&~3
                    if pos+52>length or pos+value_len>length: raise ValueError("Truncated fixed version info")
                    signature,_,ms,ls,pms,pls=struct.unpack_from("<6I",block,pos)
                    if signature!=0xfeef04bd: raise ValueError("Invalid fixed version signature")
                    def fmt(a,b): return ".".join(str(x) for x in (a>>16,a&65535,b>>16,b&65535))
                    versions.append((fmt(ms,ls),fmt(pms,pls)))
        if not versions: return None
        if len(set(versions))!=1: raise ValueError("Conflicting version resources")
        return {"file":versions[0][0],"product":versions[0][1]}
