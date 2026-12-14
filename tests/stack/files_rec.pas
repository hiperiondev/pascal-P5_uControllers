program files_rec(output);
{ A recursive routine with a file variable holds one entry of the table of file objects for each active call. }
function depth(n: integer): integer;
var
  f: text;
  c: char;
begin
  rewrite(f);
  write(f, 'z');
  reset(f);
  read(f, c);
  if n = 0 then depth := 0 else depth := 1 + depth(n - 1)
end;
begin
  writeln(depth(200));
  writeln(depth(10))
end.
