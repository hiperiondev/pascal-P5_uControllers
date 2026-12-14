program uint32trapneg(output);
{ a negative integer does not convert to uint32 }
var a: uint32; i: integer;
begin
  i := 0;
  a := i;
  writeln(a);
  i := i - 1;
  a := i;
  writeln('not reached', a)
end.
