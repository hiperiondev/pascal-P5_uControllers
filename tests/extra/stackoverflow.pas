program stackoverflow(output);
{ The evaluation stack of the VM fills up before the call stack of the runtime does. }
function g(n: integer): integer;
begin
  if n = 0 then g := 0
  else g := 1 + 2 * (3 + 4 * (5 + 6 * (7 + 8 * (9 + 10 * (1 + 2 * (3 + 4 * (5 + g(n - 1)) mod 1000) mod 1000) mod 1000) mod 1000) mod 1000)) mod 1000
end;
begin
  writeln(g(1000));
  writeln(g(90000));
  writeln('unreachable')
end.
