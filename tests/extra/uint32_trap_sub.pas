program uint32trapsub(output);
{ the difference of two uint32 values is never negative: a smaller minuend is an arithmetic overflow }
var a, b: uint32;
begin
  a := 5;
  b := 7;
  writeln(b - a);
  writeln(a - b);
  writeln('not reached')
end.
