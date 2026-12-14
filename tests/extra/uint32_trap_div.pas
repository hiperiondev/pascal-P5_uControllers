program uint32trapdiv(output);
{ division and remainder by zero are run-time errors for uint32 too }
var a, z: uint32;
begin
  a := 4000000000;
  z := 3;
  writeln(a div z, a mod z);
  z := 0;
  writeln(a div z);
  writeln('not reached')
end.
