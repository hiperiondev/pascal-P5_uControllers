program withgoto(output);
{ leaving a with statement through a goto releases its record, so the record can be disposed afterwards }
label 1;
type p = ^r;
     r = record a: integer end;
var q: p;
begin
   new(q);
   q^.a := 7;
   with q^ do begin
      if a = 7 then goto 1;
      writeln('not reached')
   end;
1: dispose(q);
   writeln('disposed')
end.
