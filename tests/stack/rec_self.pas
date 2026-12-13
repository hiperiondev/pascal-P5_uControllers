program rec_self(output);
const n = 2000;
function f(k: integer): integer;
begin
   if k = 0 then f := 0 else f := k + f(k - 1)
end;
begin
   writeln(f(n))
end.
