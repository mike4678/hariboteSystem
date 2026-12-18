import sys,struct,hashlib
p=r"E:\OSDev\myos\myos.img"
f=open(p,"rb")
f.seek(0); mbr=f.read(512)
# ???1?? LBA
lba=struct.unpack("<I",mbr[446+8:446+12])[0]
print("part1 lba",lba)
f.seek(lba*512); vbr=f.read(512)
bps=struct.unpack("<H",vbr[11:13])[0]
spc=vbr[13]
rsvd=struct.unpack("<H",vbr[14:16])[0]
nfat=vbr[16]
fatsz=struct.unpack("<I",vbr[36:40])[0]
root=struct.unpack("<I",vbr[44:48])[0]
print("bps",bps,"spc",spc,"rsvd",rsvd,"nfat",nfat,"fatsz",fatsz,"rootclus",root)
fat_off=lba*512+rsvd*512
data_off=fat_off+nfat*fatsz*512
def clus_off(c): return data_off+(c-2)*spc*512
# ????
c=root; ents=[]
while True:
    f.seek(clus_off(c)); d=f.read(spc*512)
    for i in range(0,len(d),32):
        e=d[i:i+32]
        if e[0]==0: break
        if e[0]==0xE5: continue
        if e[11]==0x0F: continue
        nm=e[0:11].decode("latin1").rstrip()
        sz=struct.unpack("<I",e[28:32])[0]
        cl=(struct.unpack("<H",e[20:22])[0]<<16)|struct.unpack("<H",e[26:28])[0]
        ents.append((nm,sz,cl))
    # next cluster
    f.seek(fat_off+c*4); nx=struct.unpack("<I",f.read(4))[0]
    if nx>=0x0FFFFFF8: break
    c=nx
for nm,sz,cl in ents: print("ENT",nm,sz,"clus",cl)
for nm,sz,cl in ents:
    if nm.startswith("HZK16"):
        f.seek(clus_off(cl)); data=f.read(sz)
        print("read",len(data),"md5",hashlib.md5(data).hexdigest())
        print("head",data[:8].hex())
        break
