Linux/TOWNSの動作確認リストです。

codeはコードの調整が終ったか(-は疑似デバイス(PPPなど)など機種に依存しない部分ででとくに編集の必要が無いもの)(xは今バージョンでは書き換えを断念しオリジナルのままほってあるところ)
cmp.はコンパイル可能か
execは動くか
moduleはモジュールになるか

					code	cmp.	exec	module
数値演算プロセッサーエミュレーション	-	o		x
MTRR (Memory Type Range Register)	-	o		x
Kernel module loader			-	o		x
a.out					o	o		o
Parallel port support				o		o
PC-style hardware				o		o
Support foreign hardware			o		x
MEMORY WAIT					o		x
CYRIX CACHE CONTROL				o		x
AMD CACHE CONTROL				x		x
Auto-probe for parallel devices			o		o
FLOPPY					o	o	o	o
LOOPBACK				-	o		o
Network block device			-	o		o
MD					-	o		x
linear					-	o		o
RAID0					-	o		o
RAID1					-	o		o
RAID4/5					-	o		o
Boot support (linear, striped)		?	o		o
RAMDISK					-	o		o
INITRD					-	o		x
ICCARD					o	o		o
Parallel port IDE device support	?	o		o
Parallel port IDE disks			?	o		o
Parallel port ATAPI CD-ROMs		?	o		o
Parallel port ATAPI disks		?	o		o
Parallel port ATAPI tapes		?	o		o
Parallel port generic ATAPI devices	?	o		o
ATEN EH-100 protocol			?	o		o
MicroSolutions backpack protocol	?	o		o
DataStor Commuter protocol		?	o		o
DataStor EP-2000 protocol		?	o		o
FIT TD-2000 protocol			?	o		o
FIT TD-3000 protocol			?	o		o
Shuttle EPAT/EPEZ protocol		?	o		o
Shuttle EPIA protocol			?	o		o
FreeCom power protocol			?	o		o
KingByte KBIC-951A/971A protocols	?	o		o
KT PHd protocol				?	o		o
OnSpec 90c20 protocol			?	o		o
OnSpec 90c26 protocol			?	o		o
SCSI					o	o	o	o
SCSI HD					o	o	o	o
SCSI TAPE				-	o		o
SCSI CD					o	o	o	o
SCSI greneric				-	o		o
ZIP Parallel SCSI				o		o
ZIP Plus drive SCSI support			o		o
FM SCSI					o	o	o	x
DUMMY					-	o		o
EQL					-	o		o
ETHERTAP				-	o		o
FM50L186/7				o	o		x
RATOC REX-3586				o	o		o
					自動module組み込みは不可
Fujitsu FM50L188/9			o	o		o
Appletalk-IP driver support		-	o		o
IP to Appletalk-IP Encapsulation	-	o		x
Appletalk-IP to IP Decapsulation	-	o		x
PLIP						o		o
PPP					-	o	o	o
SLIP					-	o		o
STRIP(AX25)				-	o		o
Traffic Shaper				-	o		o
LAPB over Ethernet driver		-	o		o
X.25 async driver			-	o		o
KISS(AX25)				-	o		o
6PACK(AX25)				-	o		o
BPQ(AX25)				-	o		o
BAYCOM ser12 fullduplex driver (AX25)	?	o		o
BAYCOM ser12 halfduplex driver (AX25)	?	o		o
BAYCOM picpar and par96 driver (AX25)	?	o		o
BAYCOM epp driver (AX25)		?	o		o
TOWNS-CD				o	o	x	o
Virtual terminal			o	o	o	x
Console					o	o	o	x
serial					o	o	o	o
console on serial				o		x
Unix98 PTY support(要glibc2.1)		-	o		x
Parallel printer support		-	o		o
Support IEEE1284 status readback	-	o		x
Software Watchdog			-	o		o
Real Time Clock				o	o		x
/dev/nvram support				o		o
pad port support			o	o	o	o
TOWNS mouse				o	o	o	o
TOWNS pad				o	o	o	o
TOWNS rmc					x		o
Keyboard					o	o	x
Keyboad Extention				o		x
FMR-Mouse					x		o
TOWNS FB (旧バージョン、独自仕様)	o	o		o
TOWNS Kanji ROM				o	o		o
MINIX					-	o		o
ext2					o	o	o	o
ISO 9660				-	o	o	o
Microsoft Joliet			-	o	o	x
FAT					o	o	o	o
MS-DOS					-	o		o
UMSDOS					-	o		o
VFAT					-	o	o	o
PROC					-	o		x
NFS client				-	o		o
NFS server				-	o		o
Coda filesystem				-	o		o
SMBFS					-	o		o
NetWare FS				-	o		o
HPFS					-	o		o
NTFS read				-	o		o
NTFS write				-	o		x
SYSV					-	o		o
Amiga FFS				-	o		o
Mac FS					-	o		o
ROM FS					-	o		o
Auto mount				-	o		o
AMIGA PARTITION					o		x
UFS					-	o		o
BSD disklabel					o	x	x
SUN disklabel					o		x
Solaris (x86) partition				o	x	x
ADFS filesystem				-	o		o
QNX filesystem read			-	o		o
QNX filesystem write			-	o		x
Mac partition					o		x
NLS code page(全部まとめて)		-	o		o
VGA text console			o	o	o	x
KANJI support in console		o	o	o	x
TOWNS FB (新バージョン、他機種互換)	o	o	o	x
TOWNS Sound				o	o	o	o
