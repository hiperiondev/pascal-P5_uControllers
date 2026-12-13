program rec_param(output);
const n = 700;
var total: integer;
procedure add(k: integer);
begin
   total := total + k
end;
procedure walk(k: integer; procedure p(j: integer));
begin
   if k > 0 then begin
      p(k);
      walk(k - 1, p)
   end
end;
begin
   total := 0;
   walk(n, add);
   writeln(total)
end.
