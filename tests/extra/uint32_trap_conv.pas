program uint32trapconv(output);
{ a uint32 value converts to integer only up to maxint, and an integer to uint32 only from 0 }
var a: uint32; i: integer;
begin
  a := 2147483647;
  i := a;
  writeln(i);
  a := 2147483648;
  i := a;
  writeln('not reached', i)
end.
