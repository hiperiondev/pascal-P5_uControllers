program files_local(output);
{ File variables of routines: the entries of the table of file objects are taken again after the routine returns, so the
  table needs one entry for the file variables of the active routines (here: main 1, `outer` 2, `inner` 1), not one for
  every call. }
var
  m: text;
  i, total: integer;

function inner(n: integer): integer;
var
  g: text;
  c: char;
begin
  rewrite(g);
  write(g, 'y');
  reset(g);
  read(g, c);
  if c = 'y' then inner := n else inner := 0
end;

function outer(n: integer): integer;
var
  a: text;
  b: file of integer;
  k: integer;
begin
  rewrite(a);
  write(a, 'x');
  rewrite(b);
  write(b, n);
  reset(b);
  read(b, k);
  outer := k + inner(1)
end;

begin
  rewrite(m);
  total := 0;
  for i := 1 to 3000 do
    total := total + outer(i);
  writeln(total)
end.
