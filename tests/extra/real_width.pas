program realwidth(output);
{ the precision of a real follows the width chosen when the program is compiled: 32 bits by default, 64 bits with
  --real64 }
var x, y: real;
begin
   x := 16777216.0;
   y := x + 1.0;
   writeln(y:1:1);
   writeln(y = x);
   x := 0.1;
   writeln(x:1:10);
   writeln(trunc(2147483520.0));
   writeln(round(1.0e9 + 0.25))
end.
