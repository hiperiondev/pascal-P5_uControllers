program trunc_minint_trap(output);
{ The integer range is -maxint..maxint, so the real -2147483648.0 does not convert to an integer. }
var
  x: real;
begin
  x := -2147483647.0;
  writeln(trunc(x - 1.0));
  writeln('not reached')
end.
