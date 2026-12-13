program external_trap(output);
{ A run-time error raised by a host function is reported at the line of the call in this file,
  not at a line of the include file. }
var
  x: integer;

{$include 'demo.inc'}

begin
  x := twice(4);
  writeln('x=', x: 1);
  fail;
  writeln('not reached')
end.
