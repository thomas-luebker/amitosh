/* amitosh-mount.rexx - ARexx-callable helper: mount an image into the running Amitosh Mac.

   Shell / Workbench:   rx amitosh-mount.rexx "Share:Mac/Disc 4.iso" cd
   From another ARexx program or a program's ARexx hook (keep this file and amitosh-ctl.rexx in REXX:):
        OPTIONS RESULTS
        r = amitosh-mount('Share:Mac/Disc 4.iso', 'cd rw')
        -> 'OK handle=1 kind=cd volume="Disc 4" vref=-6' | 'ERROR busy (...)' |
           'UNCONFIRMED handle=1 ...' | 'TIMEOUT ...'
   Eject again:  rx amitosh-ctl.rexx EJECT <handle>
   Not verified on an Amiga, see docs/AMITOSHCTL.md. */
OPTIONS RESULTS
PARSE SOURCE . how .
IF ARG() >= 2 THEN DO
   path = STRIP(ARG(1), 'B', '"')
   opts = ARG(2)
END
ELSE DO
   a = STRIP(ARG(1))
   IF left(a, 1) = '"' THEN PARSE VAR a '"' path '"' opts
   ELSE PARSE VAR a path opts
END
path = STRIP(path)
IF path = '' THEN DO
   IF how = 'COMMAND' THEN DO
      SAY 'usage: rx amitosh-mount.rexx "path" [floppy|cd|hd|auto] [ro|rw]'
      EXIT 20
   END
   RETURN 'ERROR usage (no path)'
END
CALL 'amitosh-ctl.rexx' 'QUIET MOUNT "'path'"' STRIP(opts)
res = RESULT
IF how ~= 'COMMAND' THEN RETURN res
SAY res
PARSE VAR res st .
IF st = 'OK' THEN EXIT 0
IF st = 'UNCONFIRMED' THEN EXIT 5
IF st = 'ERROR' THEN EXIT 10
EXIT 20
