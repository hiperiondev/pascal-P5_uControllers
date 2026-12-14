program file_release(output);
{ The file objects of the local file variables of a routine are released when the routine returns: far more calls than
  the file table has entries. }
var
  i, total: integer;

function twice(n: integer): integer;
var
  f: text;
  c: char;
begin
  rewrite(f);
  write(f, 'x');
  reset(f);
  read(f, c);
  if c = 'x' then twice := n * 2 else twice := 0
end;

begin
  total := 0;
  for i := 1 to 10000 do
    total := total + twice(1);
  writeln(total)
end.
