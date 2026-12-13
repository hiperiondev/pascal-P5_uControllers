program rec_mutual(output);
const n = 1500;
function odd(k: integer): boolean; forward;
function even(k: integer): boolean;
begin
   if k = 0 then even := true else even := odd(k - 1)
end;
function odd;
begin
   if k = 0 then odd := false else odd := even(k - 1)
end;
begin
   writeln(even(n))
end.
