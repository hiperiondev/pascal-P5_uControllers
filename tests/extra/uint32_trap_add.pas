program uint32trapadd(output);
{ a uint32 sum above 4294967295 is an arithmetic overflow }
var a: uint32;
begin
  a := 4294967295;
  writeln(a - 1 + 1);
  a := a + 1;
  writeln('not reached', a)
end.
