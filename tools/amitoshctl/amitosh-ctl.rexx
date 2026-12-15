/* amitosh-ctl.rexx - script a running Amitosh from the Amiga itself (rx amitosh-ctl.rexx ...)

   Same verbs as tools/amitoshctl/amitoshctl.py:
     rx amitosh-ctl.rexx STATUS
     rx amitosh-ctl.rexx MEDIA | INFO | BENCH | QUIT | EXIT
     rx amitosh-ctl.rexx MOUNT <path> [floppy|cd|hd|auto] [ro|rw]      (quote paths with spaces)
     rx amitosh-ctl.rexx EJECT <handle|path> [FORCE]
     rx amitosh-ctl.rexx REMOTE <verb> [args]     remote control, e.g.
         REMOTE DIAG RAM:Amitosh-Diag    REMOTE SHOT RAM:mac.png    REMOTE PS    REMOTE KEY cmd+q
         REMOTE REPORT    (Send report: SYS:Amitosh-Report.lha)
       (verbs of the host in capitals, docs/MACAGENT.md; quote arguments with spaces.
       All but STATUS, DIAG and REPORT need the pref "remote true".)
   No arguments: lists the mounted images and keeps the window open for 8 s (Workbench / dock).
   Called from another ARexx program with a leading QUIET word it prints nothing and
   RETURNs one result line:  OK ... | ERROR code (detail) | UNCONFIRMED ... | TIMEOUT why
   Exit codes (rx): 0 ok, 5 mounted but no volume appeared, 10 host error, 20 timeout / usage.

   Protocol: docs/MACAGENT.md.  The verb is appended to RAM:Amitosh-Mac.cmd, the answer is read
   from RAM:Amitosh-Mac.log from the offset the log had before.  NOT VERIFIED ON AN AMIGA:
   written without an ARexx interpreter at hand, see docs/AMITOSHCTL.md. */

OPTIONS RESULTS
LOG = 'RAM:Amitosh-Mac.log'
CMD = 'RAM:Amitosh-Mac.cmd'
TMP = 'RAM:Amitosh-Mac.cmd.tmp'
OFF = 0
QUIET = 0

PARSE ARG args
args = STRIP(args)
UPPER args
PARSE VAR args first .
IF first = 'QUIET' THEN DO
   QUIET = 1
   PARSE ARG . args           /* keep the original case of the path */
   args = STRIP(args)
END
PARSE VAR args verb rest
rest = STRIP(rest)
UPPER verb
nowait = 0
IF verb = '' THEN DO
   verb = 'MEDIA'
   nowait = 1
END

SELECT
   WHEN verb = 'STATUS' THEN res = do_status()
   WHEN verb = 'REMOTE' THEN res = do_remote(rest)
   WHEN verb = 'MEDIA' THEN res = do_media()
   WHEN verb = 'INFO' THEN res = do_simple('INFO', 'BENCH hostinfo', 15)
   WHEN verb = 'BENCH' | verb = 'RUNBENCH' THEN res = do_simple('RUNBENCH', 'BENCH done', 900)
   WHEN verb = 'QUIT' | verb = 'EXIT' THEN res = do_fire(verb)
   WHEN verb = 'MOUNT' THEN res = do_mount(rest)
   WHEN verb = 'EJECT' THEN res = do_eject(rest)
   OTHERWISE res = 'ERROR usage (unknown verb' verb')'
END

PARSE VAR res status .
IF status = 'OK' THEN code = 0
ELSE IF status = 'UNCONFIRMED' THEN code = 5
ELSE IF status = 'ERROR' THEN code = 10
ELSE code = 20
IF QUIET THEN RETURN res
SAY res
IF nowait THEN CALL DELAY(400)
EXIT code


/* ---------- verbs ---------- */

do_mount: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   PARSE ARG rest
   CALL split_path rest            /* sets PTH and OPTS */
   path = PTH
   opts = OPTS
   IF path = '' THEN RETURN 'ERROR usage (mount needs a path)'
   line = 'MOUNT' quoted(path) opts
   IF ~begin(line) THEN RETURN 'TIMEOUT cannot write' CMD
   DO FOREVER
      s = waitres('RESULT MOUNT ok|RESULT MOUNT error', 45)
      IF s = '' THEN RETURN timeout_why(line)
      IF pos('path=', s) > 0 & right(s, length('path='path)) ~= 'path='path THEN ITERATE   /* someone else's */
      IF pos('RESULT MOUNT error', s) > 0 THEN RETURN err_text(s)
      LEAVE
   END
   PARSE VAR s . 'handle=' h .
   PARSE VAR s . 'kind=' kind .
   DO FOREVER
      s = waitres('RESULT MOUNTED handle='h' |RESULT MOUNT unconfirmed handle='h' |RESULT EJECTED handle='h' ', 45)
      IF s = '' THEN RETURN 'TIMEOUT mounted but no confirmation within 45 s (handle' h')'
      IF pos('RESULT MOUNTED', s) > 0 THEN DO
         PARSE VAR s . 'vol="' vol '" vref=' vref .
         RETURN 'OK handle='h 'kind='kind 'volume="'vol'" vref='vref
      END
      IF pos('unconfirmed', s) > 0 THEN RETURN 'UNCONFIRMED handle='h 'no volume appeared:' s
      RETURN 'ERROR ejected (the guest ejected handle' h 'again)'
   END
   RETURN 'ERROR internal'

do_eject: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   PARSE ARG rest
   force = ''
   IF right(translate(rest), 6) = ' FORCE' THEN DO
      force = ' force'
      rest = STRIP(left(rest, length(rest) - 6))
   END
   IF rest = '' THEN RETURN 'ERROR usage (eject needs a handle or path)'
   IF datatype(rest, 'W') THEN t = rest
   ELSE t = quoted(strip(rest, 'B', '"'))
   line = 'EJECT' t || force
   IF ~begin(line) THEN RETURN 'TIMEOUT cannot write' CMD
   s = waitres('RESULT EJECT ok|RESULT EJECT error', 30)
   IF s = '' THEN RETURN timeout_why(line)
   IF pos('error', s) > 0 THEN RETURN err_text(s)
   PARSE VAR s . 'handle=' h .
   RETURN 'OK handle='h

do_media: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   IF ~begin('MEDIA') THEN RETURN 'TIMEOUT cannot write' CMD
   s = waitres('RESULT MEDIA count=', 15)
   IF s = '' THEN DO
      /* the host folds an answer identical to the previous one; the log keeps the old text */
      RETURN 'TIMEOUT' timeout_why('MEDIA')
   END
   PARSE VAR s . 'count=' n .
   out = n 'image(s) mounted'
   DO i = 1 TO n
      s = waitres('RESULT MEDIA handle=', 5)
      IF s = '' THEN LEAVE
      PARSE VAR s 'RESULT MEDIA' row
      out = out || '0a'x || ' ' strip(row)
   END
   RETURN 'OK' out

do_simple: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   PARSE ARG verb, tag, tmo
   IF ~begin(verb) THEN RETURN 'TIMEOUT cannot write' CMD
   out = ''
   DO FOREVER
      s = waitres('BENCH ', tmo)
      IF s = '' THEN RETURN timeout_why(verb)
      out = out || '0a'x || s
      IF pos(tag, s) > 0 THEN LEAVE
   END
   RETURN 'OK' strip(out, 'L', '0a'x)

do_fire: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   PARSE ARG verb
   IF ~begin(verb) THEN RETURN 'TIMEOUT cannot write' CMD
   DO i = 1 TO 30
      IF ~exists(CMD) THEN RETURN 'OK' verb 'taken by the Mac'
      CALL DELAY(25)
   END
   RETURN timeout_why(verb)

do_status: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   a = 'no log (Amitosh not running or agent pref off)'
   IF exists(LOG) THEN a = 'log' LOG 'present'
   b = 'no pending command'
   IF exists(CMD) THEN b = 'command pending in' CMD
   RETURN 'OK' a'; 'b

/* one request line, one reply file (status line, then data) */
do_remote: PROCEDURE
   PARSE ARG line
   IF line = '' THEN RETURN 'ERROR usage (remote needs a verb)'
   id = TIME('S') * 1000 + RANDOM(0, 999, TIME('S'))
   reply = 'RAM:Amitosh-Reply.' || id
   tmp = 'RAM:Amitosh-Host.cmd.' || id
   IF ~OPEN('hc', tmp, 'W') THEN RETURN 'TIMEOUT cannot write' tmp
   CALL WRITELN('hc', id line)
   CALL CLOSE('hc')
   IF EXISTS('RAM:Amitosh-Host.cmd') THEN ADDRESS COMMAND 'Delete "RAM:Amitosh-Host.cmd" QUIET'
   ADDRESS COMMAND 'Rename FROM "'tmp'" TO "RAM:Amitosh-Host.cmd"'
   DO tick = 1 TO 1200                      /* 10 minutes: a large GET or PUT */
      IF EXISTS(reply) THEN LEAVE
      IF tick > 20 & EXISTS('RAM:Amitosh-Host.cmd') THEN RETURN 'TIMEOUT not taken: Amitosh not running or agent false'
      CALL DELAY(25)
   END
   IF ~OPEN('rp', reply, 'R') THEN RETURN 'TIMEOUT no reply'
   head = READLN('rp')
   out = head
   DO WHILE ~EOF('rp')
      s = READLN('rp')
      IF EOF('rp') & s = '' THEN LEAVE
      out = out || '0a'x || s
   END
   CALL CLOSE('rp')
   ADDRESS COMMAND 'Delete "'reply'" QUIET'
   IF left(head, 2) = 'OK' THEN RETURN out
   RETURN 'ERROR' SUBSTR(out, 5)

/* ---------- plumbing ---------- */

/* mark the log end, then queue the line */
begin: PROCEDURE EXPOSE LOG CMD TMP OFF
   PARSE ARG line
   OFF = 0
   IF OPEN('lg', LOG, 'R') THEN DO
      OFF = SEEK('lg', 0, 'E')
      CALL CLOSE('lg')
   END
   IF EXISTS(CMD) THEN DO                 /* append; the leading blank line is skipped by the host */
      IF ~OPEN('cf', CMD, 'A') THEN RETURN 0
      CALL WRITELN('cf', '')
      CALL WRITELN('cf', line)
      CALL CLOSE('cf')
      RETURN 1
   END
   IF ~OPEN('tf', TMP, 'W') THEN RETURN 0 /* absent: write a temp file, rename it into place */
   CALL WRITELN('tf', line)
   CALL CLOSE('tf')
   ADDRESS COMMAND 'Rename FROM "'TMP'" TO "'CMD'"'
   RETURN (rc = 0)

/* wait up to tmo seconds for a new log line containing one of the |-separated patterns */
waitres: PROCEDURE EXPOSE LOG CMD TMP OFF L. OFF_AFTER.
   PARSE ARG pats, tmo
   DO tick = 1 TO tmo * 2
      CALL fetch
      DO i = 1 TO L.0
         DO w = 1 TO 4
            p = word_at(pats, w)
            IF p ~= '' & POS(p, L.i) > 0 THEN DO
               /* consume up to and including this line */
               OFF = OFF_AFTER.i
               RETURN L.i
            END
         END
      END
      CALL DELAY(25)
   END
   RETURN ''

/* read the new complete lines into L. and OFF_AFTER. (the offset after each) */
fetch: PROCEDURE EXPOSE LOG OFF L. OFF_AFTER.
   L.0 = 0
   IF ~OPEN('lg', LOG, 'R') THEN RETURN
   e = SEEK('lg', 0, 'E')
   IF e < OFF THEN OFF = 0               /* Amitosh restarted: the log was recreated */
   CALL SEEK('lg', OFF, 'B')
   DO WHILE ~EOF('lg')
      s = READLN('lg')
      IF EOF('lg') & s = '' THEN LEAVE
      n = L.0 + 1
      L.n = s
      OFF_AFTER.n = SEEK('lg', 0, 'C')
      L.0 = n
   END
   CALL CLOSE('lg')
   RETURN

word_at: PROCEDURE
   PARSE ARG list, n
   DO i = 1 TO n - 1
      PARSE VAR list . '|' list
   END
   PARSE VAR list p '|' .
   RETURN p

timeout_why: PROCEDURE EXPOSE CMD LOG
   PARSE ARG line
   IF EXISTS(CMD) THEN RETURN 'TIMEOUT the command is still in' CMD': the Mac is not polling (Amitosh Control not running, busy in a benchmark, or Amitosh not started)'
   IF ~EXISTS(LOG) THEN RETURN 'TIMEOUT consumed but there is no' LOG': host agent off (pref agent) or Amitosh not running'
   RETURN 'TIMEOUT the command was consumed but no matching result line appeared'

err_text: PROCEDURE
   PARSE ARG s
   PARSE VAR s . 'error ' code rest
   RETURN 'ERROR' code strip(rest)

quoted: PROCEDURE
   PARSE ARG p
   IF pos(' ', p) > 0 | datatype(p, 'W') THEN RETURN '"'p'"'
   RETURN p

/* split "path with spaces" opts   or   path opts   into PTH and OPTS */
split_path: PROCEDURE EXPOSE PTH OPTS
   PARSE ARG r
   r = STRIP(r)
   OPTS = ''
   IF left(r, 1) = '"' THEN PARSE VAR r '"' PTH '"' OPTS
   ELSE PARSE VAR r PTH OPTS
   OPTS = STRIP(OPTS)
   RETURN
