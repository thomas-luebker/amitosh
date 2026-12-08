**
** Macintosh IIci-Emulator - Amiga File Disk Treiber
** =================================================
**
** © Copyright 1993-2001 Christian Bauer
**

		INCLUDE	"exec/types.i"
		INCLUDE	"exec/macros.i"
		INCLUDE	"dos/dos.i"
		INCLUDE	"dos/dostags.i"
		INCLUDE	"macros.i"
		INCLUDE	"macinclude.i"

		XDEF	InstallAFD
		XDEF	OpenFileDisks
		XDEF	CloseFileDisks
		XDEF	AFDRefNum
		XDEF	AFDWaitComplete

		XREF	SubtaskSet		;MacEmul.asm

		SECTION	"CODE",CODE


**
** Definitionen
**

ASYNCIO		= 1		;Asynchron?

AFDDrive	= 5		;Laufwerksnummer der ersten File-Disk
AFDRefNum	= -63		;Nummer des File-Disk-Treibers

; DriveStatus
 STRUCTURE	MyDrvSts,DSHD20_SIZEOF
	APTR	dsFileHandle	;FileHandle
	LONG	dsFilePos	;Seek-Position
 LABEL	MyDrvSts_SIZEOF


**
** Installation der File-Disk
**

; Treiber installieren
InstallAFD	move.l	a0,-(sp)
		lea	AFDHeader,a0
		moveq	#AFDRefNum,d0
		dc.w	$a43d		;DrvrInstallRsrvMem

; Zeiger auf Treiber holen
		move.l	$11c,a0		;UTableBase
		move.l	-(AFDRefNum+1)*4(a0),a0
		move.l	(a0),a2
		dc.w	$a029		;HLock

; Daten kopieren
		lea	AFDHeader,a0
		move.l	a0,(a2)
		move.w	(a0),dCtlFlags(a2)

; Treiber öffnen
		move.l	(sp)+,a0
		move.l	#AFDName,ioNamePtr(a0)
		dc.w	$a000		;Open
		rts


**
** File-Disks öffnen und FileTask anlegen
**

; FileDisk 1
OpenFileDisks	move.l	_DOSBase,a6

		tst.b	AFDFileName1		;Keine leeren Dateinamen zulassen
		beq	1$

		move.l	#AFDFileName1,d1	;Datei öffnen
		move.l	#MODE_OLDFILE,d2
		JSRLIB	Open
		move.l	d0,DriveStatus1+dsFileHandle
		beq	1$

		move.l	d0,d1
		move.l	#FIB,d2
		JSRLIB	ExamineFH		;Größe ermitteln
		tst.l	d0			;Gelungen?
		beq	3$
		move.l	fib_Size+FIB,d0		;Ja, Größe lesen
		lsr.l	#8,d0			;/512
		lsr.l	#1,d0
		swap	d0
		move.l	d0,DriveStatus1+dsDriveSize
		clr.l	DriveStatus1+dsFilePos
		bra	1$

3$		move.l	DriveStatus1+dsFileHandle,d1 ;Nein, Datei schließen
		JSRLIB	Close
		clr.l	DriveStatus1+dsFileHandle

; FileDisk 2
1$		tst.b	AFDFileName2
		beq	2$

		move.l	#AFDFileName2,d1	;Datei öffnen
		move.l	#MODE_OLDFILE,d2
		JSRLIB	Open
		move.l	d0,DriveStatus2+dsFileHandle
		beq	2$

		move.l	d0,d1
		move.l	#FIB,d2
		JSRLIB	ExamineFH		;Größe ermitteln
		tst.l	d0			;Gelungen?
		beq	4$
		move.l	fib_Size+FIB,d0		;Ja, Größe lesen
		lsr.l	#8,d0			;/512
		lsr.l	#1,d0
		swap	d0
		move.l	d0,DriveStatus2+dsDriveSize
		clr.l	DriveStatus2+dsFilePos
		bra	2$

4$		move.l	DriveStatus2+dsFileHandle,d1 ;Nein, Datei schließen
		JSRLIB	Close
		clr.l	DriveStatus2+dsFileHandle

; Signal einrichten
2$		move.l	_ExecBase(pc),a6
		moveq	#-1,d0
		JSRLIB	AllocSignal
		move.b	d0,FTReadySig
		moveq	#0,d1
		bset	d0,d1
		move.l	d1,FTReadySet

; Task starten
		move.l	_DOSBase,a6
		move.l	#ProcTags,d1
		JSRLIB	CreateNewProc
		move.l	d0,FileTaskProc
		beq	OFDError

; Auf Signal warten
		move.l	_ExecBase(pc),a6
		move.l	SubtaskSet,d0
		JSRLIB	Wait
		moveq	#0,d0		;Alles OK
		rts

OFDError	moveq	#-1,d0
		rts


**
** File-Disks schließen und FileTask beenden
**

; Task stoppen
CloseFileDisks	move.l	_ExecBase(pc),a6
		move.l	FileTask,d0
		beq	3$
		move.l	d0,a1
		move.l	FileQuitSet,d0
		JSRLIB	Signal
		move.l	SubtaskSet,d0
		JSRLIB	Wait

; Signal freigeben
3$		move.b	FTReadySig,d0
		JSRLIB	FreeSignal

; FileDisks schließen
		move.l	_DOSBase,a6
		move.l	DriveStatus1+dsFileHandle,d1
		beq	1$
		JSRLIB	Close

1$		move.l	DriveStatus2+dsFileHandle,d1
		beq	2$
		JSRLIB	Close
2$		rts


**
** File-Disk-Treiber
**

; Driver Header
AFDHeader	dc.w	$6f00		;Flags
		dc.w	0,0,0		;Delay, EMask, Menu
		dc.w	Open-AFDHeader
		dc.w	Prime-AFDHeader
		dc.w	Control-AFDHeader
		dc.w	Status-AFDHeader
		dc.w	Close-AFDHeader
AFDName		dc.b	14,".AmigaFileDisk"
		EVEN


*
* Open()-Routine
*

Open		movem.l	a0-a1,-(sp)

; Laufwerke installieren
		lea	DriveStatus1,a2
		tst.l	dsFileHandle(a2)
		beq	1$
		move.b	#8,dsDiskInPlace(a2)	;FixedDisk
		move.b	#1,dsInstalled(a2)
		move.w	#1,dsQType(a2)		;HD20
		move.w	#AFDDrive,dsDriveType(a2)
		move.w	#AFDDrive,d0
		swap	d0
		move.w	#AFDRefNum,d0
		lea	dsQLink(a2),a0
		dc.w	$a04e			;AddDrive

1$		lea	DriveStatus2,a2
		tst.l	dsFileHandle(a2)
		beq	2$
		move.b	#8,dsDiskInPlace(a2)	;FixedDisk
		move.b	#1,dsInstalled(a2)
		move.w	#1,dsQType(a2)		;HD20
		move.w	#AFDDrive+1,dsDriveType(a2)
		move.w	#AFDDrive+1,d0
		swap	d0
		move.w	#AFDRefNum,d0
		lea	dsQLink(a2),a0
		dc.w	$a04e			;AddDrive

2$		moveq	#0,d0
		movem.l	(sp)+,a0-a1
		rts


*
* Close()-Routine
*

Close		moveq	#-24,d0		;Close error
		rts


*
* Prime()-Routine
*

Prime		movem.l	a0-a1,-(sp)
		bsr	GetDrvStatus	;Laufwerk vorhanden?

; Auf FileTask warten
		bsr	AFDWaitComplete

; FileTask benachrichtigen
		move.l	a0,FileParmBlock
		move.l	a1,FileDCE

		move.l	a6,-(sp)
		move.l	_ExecBase(pc),a6
		move.l	FileTask,a1
		move.l	FileSignalSet,d0

	IFEQ	ASYNCIO
		bra	PrimeSync
	ENDC

	IFNE	ASYNCIO
		tst.l	ioCompletion(a0) ;Completion Routine vorhanden?
		bne	PrimeSync	;Ja, dann warten (die Routine könnte
					; einen weiteren IO-Vorgang starten
					; und die wird dann vom DiskTask
					; aus ausgeführt...)
	ENDC

PrimeAsync	st.b	FileTaskAsync
		JSRLIB	Signal
		move.l	(sp)+,a6
		moveq	#1,d0		;Request noch nicht beendet
		bra	IOReturn

PrimeSync	clr.b	FileTaskAsync
		JSRLIB	Signal
		move.l	FTReadySet,d0
		EJSRLIB	Wait
		move.l	(sp)+,a6
		move.w	FileError,d0
		bra	IOReturn


*
* Control()-Routine
*

Control		movem.l	a0-a1,-(sp)

; Control-Code abfragen
; 65: Make Periodic Action
		cmp.w	#accRun,csCode(a0)
		bne	ControlNot65

		movem.l	a0-a1,-(sp)
		tst.l	DriveStatus1+dsFileHandle
		beq	1$
		moveq	#AFDDrive,d0	;Drive Number
		move.w	#7,a0		;diskEvent
		dc.w	$a02f		;PostEvent
1$		tst.l	DriveStatus2+dsFileHandle
		beq	2$
		moveq	#AFDDrive+1,d0	;Drive Number
		move.w	#7,a0		;diskEvent
		dc.w	$a02f		;PostEvent
2$		movem.l	(sp)+,a0-a1
		and.w	#$4fff,dCtlFlags(a1)	;NeedNoTime
		bra	IOReturnOK

ControlNot65	bsr	GetDrvStatus	;Laufwerk vorhanden?

; 1: KillIO
		cmp.w	#killCode,csCode(a0)
		bne	ControlNot1

		bsr	AFDWaitComplete

		moveq	#0,d0
		movem.l	(sp)+,a0-a1
		rts

; 5: Verify Disk in Place
ControlNot1	cmp.w	#5,csCode(a0)
		bne	ControlNot5

		bra	IOReturnOK	;Always in place

; 6: Format Disk
ControlNot5	cmp.w	#6,csCode(a0)
		bne	ControlNot6

		bra	IOReturnOK	;Hier wird nichts formatiert

; 21: Get Drive Icon
ControlNot6	cmp.w	#21,csCode(a0)
		bne	ControlNot21

		cmp.w	#AFDDrive,ioVRefNum(a0)
		bne	1$
		move.l	#DriveICON1,csParam(a0)
		bra	IOReturnOK
1$		move.l	#DriveICON2,csParam(a0)
		bra	IOReturnOK

; 22: Get Disk Icon
ControlNot21	cmp.w	#22,csCode(a0)
		bne	ControlNot22

		move.l	#DiskICON,csParam(a0)
		bra	IOReturnOK

; 23: Get Drive Info
ControlNot22	cmp.w	#23,csCode(a0)
		bne	ControlNot23

		move.l	#$0401,csParam(a0) ;Unspecified fixed drive
		bra	IOReturnOK

; Unbekannter Control-Code
ControlNot23	bra	IOControlImpl


*
* Status()-Routine
*

Status		movem.l	a0-a1,-(sp)
		bsr	GetDrvStatus	;Laufwerk vorhanden?

; Status-Code abfragen
; 6: Get Drive Geometry
		cmp.w	#6,csCode(a0)
		bne	StatusNot6

		tst.w	csParam(a0)
		ble	IOParamErr

		move.w	#1,csParam(a0)	;Anzahl Formate
		move.l	csParam+2(a0),a0
		move.l	dsDriveSize(a2),d0
		swap	d0
		move.l	d0,(a0)+
		move.l	#$40000000,(a0)+
		bra	IOReturnOK

; 8: Get Drive Status
StatusNot6	cmp.w	#8,csCode(a0)
		bne	StatusNot8

		lea	csParam(a0),a0
		moveq	#10,d0
1$		move.w	(a2)+,(a0)+
		dbra	d0,1$
		bra	IOReturnOK

StatusNot8	bra	IOStatusImpl


*
* Prüft, ob das angegebene Laufwerk angeschlossen ist,
* (IOParam in a0) und holt das DrvSts nach a2.
* Erzeugt IOError, wenn Laufwerk nicht vorhanden.
* Darf a0 und a1 nicht verändern!
*

GetDrvStatus	move.w	ioVRefNum(a0),d0
		beq	GetDrvNoDrv
		bsr	GetDrvA2
		tst.b	dsInstalled(a2)
		beq	GetDrvNoDrv
		rts

; Holt das DrvSts von Laufwerk d0 nach a2
GetDrvA2	cmp.w	#AFDDrive,d0
		bne	1$
		lea	DriveStatus1,a2
		rts
1$		cmp.w	#AFDDrive+1,d0
		bne	GetDrvNoDrv
		lea	DriveStatus2,a2
		rts

GetDrvNoDrv	move.l	(sp)+,d0	;RTS löschen
		bra	IONoDrive


*
* Rückkehr aus Treiberroutine
*

IOParamErr	moveq	#-50,d0		;Parameter Error
		bra	IOReturn
IONoDrive	moveq	#-56,d0		;No Such Drive
		bra	IOReturn
IOControlImpl	moveq	#-17,d0		;Unimplemented control
		bra	IOReturn
IOStatusImpl	moveq	#-18,d0		;Unimplemented status
		bra	IOReturn

IOReturnOK	moveq	#0,d0		;Alles OK

IOReturn	movem.l	(sp)+,a0-a1	;ParamBlock und DCE wiederherstellen

		tst.w	d0
		beq	1$
		move.w	d0,DskErr

1$		btst	#noQueueBit-8,ioTrap(a0) ;Immediate call mit RTS beenden
		beq	Queued

NotQueued	tst.w	d0
		ble	ImmedRTS
		clr.w	d0		;Request noch nicht beendet
ImmedRTS	move.w	d0,ioResult(a0)
		rts

Queued		tst.w	d0
		ble	IODone
		clr.w	d0		;Request noch nicht beendet
		rts
IODone		move.l	JIODone,a0
		jmp	(a0)


; Wenn der FileTask beschäftigt ist, auf Beendigung warten
AFDWaitComplete	tst.b	FileTaskAsync
		beq	WaitDidIt
		movem.l	d0-d1/a0-a1/a6,-(sp)
		move	sr,-(sp)
		move.w	#$2000,sr
		move.l	_ExecBase(pc),a6
		move.l	FTReadySet,d0
		EJSRLIB	Wait
		move	(sp)+,sr
		movem.l	(sp)+,d0-d1/a0-a1/a6
		clr.b	FileTaskAsync
WaitDidIt	rts


**
** Subtask für File-Handling
**

; Task ermitteln
FileTaskMain	move.l	_ExecBase(pc),a6
		sub.l	a1,a1
		JSRLIB	FindTask
		move.l	d0,FileTask

; Signale zur Kommunikation anfordern
		moveq	#-1,d0
		JSRLIB	AllocSignal
		move.b	d0,FileSignalSig
		moveq	#0,d1
		bset	d0,d1
		move.l	d1,FileSignalSet

		moveq	#-1,d0
		JSRLIB	AllocSignal
		move.b	d0,FileQuitSig
		moveq	#0,d1
		bset	d0,d1
		move.l	d1,FileQuitSet

		clr.w	FileError

; Dem Emulator Bescheid sagen
		move.l	MyTask,a1
		move.l	SubtaskSet,d0
		JSRLIB	Signal

; Hauptschleife: Auf Signal warten
FTMainLoop	move.l	_ExecBase(pc),a6
		move.l	FileSignalSet,d0
		or.l	FileQuitSet,d0
		JSRLIB	Wait
		move.l	d0,TheSignals

FTSigLoop	move.l	TheSignals,d0
		move.l	d0,d1
		and.l	FileSignalSet,d1
		beq	1$
		eor.l	d1,TheSignals
		bra	FTDoIO

1$		move.l	d0,d1
		and.l	FileQuitSet,d1
		beq	FTMainLoop
		eor.l	d1,TheSignals
		bra	FTQuit

; Signal eingetroffen, IO-Daten holen, Laufwerk setzen
FTDoIO		move.l	FileParmBlock,a0
		move.w	ioVRefNum(a0),d0	;DriveNumber
		bsr	GetDrvA2		;DriveSts nach a2

		move.l	FileParmBlock,a0
		move.l	FileDCE,a1

		move.l	dCtlPosition(a1),d2	;d2: Startbyte
		bmi	FTIOOutOfRange		;Negativ: Fehler

		move.l	ioBuffer(a0),a3		;a3: Zieladresse
		move.l	ioReqCount(a0),d4	;d4: Anzahl Bytes

; Seeken
		move.l	_DOSBase,a6
		move.l	dsFileHandle(a2),d1	;d2 enthält das Startbyte
		cmp.l	dsFilePos(a2),d2
		beq	FTSeeked
		moveq	#OFFSET_BEGINNING,d3
		JSRLIB	Seek
		cmp.l	#-1,d0
		beq	FTSeekErr

; Schreiben oder Lesen?
FTSeeked	move.l	FileParmBlock,a0
		cmp.b	#aWrCmd,ioTrap+1(a0)
		beq	FTWrite

; Lesen
FTRead		move.l	dsFileHandle(a2),d1
		move.l	a3,d2			;Buffer
		move.l	d4,d3			;Länge
		JSRLIB	Read
		move.l	d0,d3			;Actual retten
		cmp.l	d4,d3			;Soviele wie requested?
		beq	FTIODoneOK
		moveq	#-19,d0			;Read Error
		bra	FTIODone

FTSeekErr	moveq	#-80,d0			;Seek Error
		moveq	#0,d3			;Actual=0
		bra	FTIODone

; Schreiben
FTWrite		move.l	dsFileHandle(a2),d1
		move.l	a3,d2			;Buffer
		move.l	d4,d3			;Länge
		JSRLIB	Write
		move.l	d0,d3			;Actual retten
		cmp.l	d4,d3			;Soviele wie requested?
		beq	FTIODoneOK
		moveq	#-20,d0			;Write Error
		bra	FTIODone

; IO-Vorgang beenden, Emulator benachrichtigen
FTIOOutOfRange	moveq	#-50,d0			;Param Error
		moveq	#0,d3			;Kein Transfer
		bra	FTIODone

FTIODoneOK	moveq	#0,d0			;Alles klar

FTIODone	move.w	d0,FileError
		move.w	d0,DskErr

		move.l	FileParmBlock,a0	;Zähler erhöhen
		move.l	FileDCE,a1
		move.l	d3,ioActCount(a0)
		add.l	d3,dCtlPosition(a1)
		move.l	dCtlPosition(a1),dsFilePos(a2)

		move.l	_ExecBase(pc),a6
		move.l	FileDCE,a2
		move.w	FileError,d2

		move.l	MyTask,a1
		move.l	FTReadySet,d0
		JSRLIB	Signal

		tst.b	FileTaskAsync
		beq	FTSigLoop

		lea	FTJumpIODone,a5
		JSRLIB	Supervisor
		bra	FTSigLoop

FTJumpIODone	move.w	d2,d0		;FileError
		move.l	a2,a1		;FileDCE
		move.l	JIODone,a0
		jsr	(a0)
		and.w	#$f8ff,sr
		rte

; FileTask beenden
FTQuit		move.l	_ExecBase(pc),a6

		move.b	FileSignalSig,d0
		JSRLIB	FreeSignal
		move.b	FileQuitSig,d0
		JSRLIB	FreeSignal

		JSRLIB	Forbid
		move.l	MyTask,a1
		move.l	SubtaskSet,d0
		JSRLIB	Signal
		moveq	#0,d0
		rts


**
** Konstanten
**

; Strings
FileTaskName	dc.b	"ShapeShifter FileTask",0
		CNOP	0,4

; Disketten-Icon
DiskICON	dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$7FFFFFFE
		dc.l	$80000001,$80000001,$80000001,$80000001
		dc.l	$80000001,$8C000001,$80000001,$80000001
		dc.l	$7FFFFFFE,$00000000,$00000000,$00000000

		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$00000000
		dc.l	$00000000,$00000000,$00000000,$7FFFFFFE
		dc.l	$FFFFFFFF,$FFFFFFFF,$FFFFFFFF,$FFFFFFFF
		dc.l	$FFFFFFFF,$FFFFFFFF,$FFFFFFFF,$FFFFFFFF
		dc.l	$7FFFFFFE,$00000000,$00000000,$00000000

		dc.w	0

; Laufwerks-Icons
DriveICON1	dc.l	$1FFFFC00,$10000600,$10000500,$10000480
		dc.l	$10040440,$10080420,$111007F0,$10A00010
		dc.l	$10400010,$10000010,$10000010,$10000010
		dc.l	$10000010,$10010010,$10030010,$10010010
		dc.l	$10010010,$10010010,$10038010,$10000010
		dc.l	$10000010,$10FFFC10,$11000210,$11000210
		dc.l	$11400210,$11000210,$10FFFC10,$10000010
		dc.l	$10000010,$10000010,$10000010,$1FFFFFF0

		dc.l	$1FFFFC00,$1FFFFE00,$1FFFFF00,$1FFFFF80
		dc.l	$1FFFFFC0,$1FFFFFE0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0

		dc.b	16,"Amiga FileDisk 1"
		EVEN

DriveICON2	dc.l	$1FFFFC00,$10000600,$10000500,$10000480
		dc.l	$10040440,$10080420,$111007F0,$10A00010
		dc.l	$10400010,$10000010,$10000010,$10000010
		dc.l	$10000010,$10030010,$10048010,$10008010
		dc.l	$10010010,$10020010,$10078010,$10000010
		dc.l	$10000010,$10FFFC10,$11000210,$11000210
		dc.l	$11400210,$11000210,$10FFFC10,$10000010
		dc.l	$10000010,$10000010,$10000010,$1FFFFFF0

		dc.l	$1FFFFC00,$1FFFFE00,$1FFFFF00,$1FFFFF80
		dc.l	$1FFFFFC0,$1FFFFFE0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0
		dc.l	$1FFFFFF0,$1FFFFFF0,$1FFFFFF0,$1FFFFFF0

		dc.b	16,"Amiga FileDisk 2"

		CNOP	0,4
ProcTags	dc.l	NP_Entry,FileTaskMain
		dc.l	NP_Name,FileTaskName
		dc.l	NP_Priority,1
		dc.l	0,0

**
** Nicht initialisierte Daten
**

		SECTION	"BSS",BSS
FIB		ds.b	260		;FileInfoBlock für ExamineFH()

DriveStatus1	ds.b	MyDrvSts_SIZEOF	;DriveStatus für FileDisk 1 (HD20)
DriveStatus2	ds.b	MyDrvSts_SIZEOF	;DriveStatus für FileDisk 2 (HD20)

FileTaskProc	ds.l	1	;ProcID des FileTask
FileTask	ds.l	1	;Zeiger auf Task des Prozesses

TheSignals	ds.l	1	;Empfangene Signale

FileParmBlock	ds.l	1	;DiskIO-ParamBlock für FileTask
FileDCE		ds.l	1	;DriverControlEntry für FileTask
FileError	ds.w	1	;Fehlercode des FileTask

FileSignalSet	ds.l	1	;Signal: FileTask soll Daten lesen/schreiben
FileQuitSet	ds.l	1	;Signal: FileTask soll sich beenden
FTReadySet	ds.l	1	;Signal: FileTask fertig
FileSignalSig	ds.b	1
FileQuitSig	ds.b	1
FTReadySig	ds.b	1

FileTaskAsync	ds.b	1	;#0: Der FileTask bearbeitet gerade etwas asynchron

		END
