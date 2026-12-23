OBJS_BOOTPACK = bootpack.obj naskfunc.obj alloca.obj hankaku.obj graphic.obj dsctbl.obj \
		int.obj fifo.obj keyboard.obj mouse.obj memory.obj sheet.obj timer.obj \
		mtask.obj window.obj console.obj file.obj ata.obj atapi.obj blkdev.obj ahci.obj iso.obj u2g.obj tek.obj ui.obj pe.obj ntfs.obj cn.obj \
		sys.obj part.obj ui2.obj lang.obj net.obj gdi.obj menu.obj reg.obj sound.obj installer.obj netapp.obj netcheck.obj cnfont.obj font.obj user.obj svc.obj sched.obj gp.obj tm2.obj recycle.obj wallpaper.obj search.obj log.obj jpeg.obj viewer.obj dbg.obj ntp.obj assoc.obj pkg.obj pnp.obj usb.obj ime.obj ime_tab.obj dispset.obj drv.obj pci.obj drvreg.obj video.obj about.obj uiscroll.obj uilib.obj uilib2.obj uilib3.obj uilib4.obj spd.obj crypt.obj ntlm.obj smb2.obj dwm.obj note.obj calc.obj winmine.obj logview.obj cdrom.obj filedlg.obj exc.obj smp.obj smp_blob.obj cpustat.obj pg.obj

TOOLPATH = ../../z_tools/
INCPATH  = ../../z_tools/haribote/

MAKE     = $(TOOLPATH)make.exe -r
NASK     = $(TOOLPATH)nask.exe
CC1      = $(TOOLPATH)cc1.exe -I$(INCPATH) -Os -Wall -quiet
GAS2NASK = $(TOOLPATH)gas2nask.exe -a
OBJ2BIM  = $(TOOLPATH)obj2bim.exe
MAKEFONT = $(TOOLPATH)makefont.exe
BIN2OBJ  = $(TOOLPATH)bin2obj.exe
BIM2HRB  = $(TOOLPATH)bim2hrb.exe
RULEFILE = ../haribote.rul
EDIMG    = $(TOOLPATH)edimg.exe
IMGTOL   = $(TOOLPATH)imgtol.com
GOLIB    = $(TOOLPATH)golib00.exe 
COPY     = copy
DEL      = del

# ?f?t?H???g????

default :
	$(MAKE) mbr.bin
	$(MAKE) ipl32.bin
	$(MAKE) SystemKernel.exe

# ?t?@?C???????K??

mbr.bin : mbr.nas Makefile
	$(NASK) mbr.nas mbr.bin mbr.lst

ipl32.bin : ipl32.nas Makefile
	$(NASK) ipl32.nas ipl32.bin ipl32.lst

asmhead.bin : asmhead.nas Makefile
	$(NASK) asmhead.nas asmhead.bin asmhead.lst

hankaku.bin : hankaku.txt Makefile
	$(MAKEFONT) hankaku.txt hankaku.bin

hankaku.obj : hankaku.bin Makefile
	$(BIN2OBJ) hankaku.bin hankaku.obj _hankaku


smp.bin : smp_tramp.nas Makefile
	$(NASK) smp_tramp.nas smp.bin smp.lst

smp_blob.obj : smp.bin Makefile
	$(BIN2OBJ) smp.bin smp_blob.obj _smpblob

bootpack.bim : $(OBJS_BOOTPACK) Makefile
	$(OBJ2BIM) @$(RULEFILE) out:bootpack.bim stack:3136k map:bootpack.map \
		$(OBJS_BOOTPACK)
# 3MB+64KB=3136KB

bootpack.hrb : bootpack.bim Makefile
	$(BIM2HRB) bootpack.bim bootpack.hrb 0

SystemKernel.exe : asmhead.bin bootpack.hrb Makefile
	copy /B asmhead.bin+bootpack.hrb SystemKernel.exe

# ???K??

%.gas : %.c bootpack.h Makefile
	$(CC1) -o $*.gas $*.c

# 依赖 dwm_proto.h 的模块：显式声明，改协议头会重编
dwm.gas : dwm.c bootpack.h dwm_proto.h Makefile
	$(CC1) -o dwm.gas dwm.c
graphic.gas : graphic.c bootpack.h dwm_proto.h Makefile
	$(CC1) -o graphic.gas graphic.c
gdi.gas : gdi.c bootpack.h dwm_proto.h Makefile
	$(CC1) -o gdi.gas gdi.c
cn.gas : cn.c bootpack.h cnfont.h dwm_proto.h Makefile
	$(CC1) -o cn.gas cn.c

%.nas : %.gas Makefile
	$(GAS2NASK) $*.gas $*.nas

%.obj : %.nas Makefile
	$(NASK) $*.nas $*.obj $*.lst

# ?R?}???h

clean :
	-$(DEL) asmhead.bin
	-$(DEL) hankaku.bin
	-$(DEL) *.lst
	-$(DEL) *.obj
	-$(DEL) *.map
	-$(DEL) *.bim
	-$(DEL) *.hrb

src_only :
	$(MAKE) clean
	-$(DEL) mbr.bin
	-$(DEL) ipl32.bin
	-$(DEL) SystemKernel.exe

