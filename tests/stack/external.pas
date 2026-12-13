program external(output);
{ The arguments of external routines wait on the VM stack while other calls are evaluated. }
var
  s: integer;

{$include 'demo.inc'}

function deep(n: integer): integer;
begin
  deep := 1 + twice(2 + twice(n + twice(4 + twice(5))))
end;

begin
  s := 1 + twice(2 + twice(3 + twice(4 + deep(1))));
  writeln(s: 1)
end.
