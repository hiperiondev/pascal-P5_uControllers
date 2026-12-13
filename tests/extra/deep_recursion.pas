program deeprecursion(output);
{ the run-time stack holds a recursion of fifty thousand activations }
function depth(n: integer): integer;
begin
   if n = 0 then depth := 0 else depth := depth(n - 1) + 1
end;
begin
   writeln(depth(50000))
end.
