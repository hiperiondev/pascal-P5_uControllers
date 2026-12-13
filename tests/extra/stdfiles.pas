program stdfiles(input, output, prr);
{ input and output passed as var parameters, and the predeclared file prr bound to the host file }
procedure say(var f: text; n: integer);
begin
   writeln(f, 'n=', n:1)
end;
begin
   say(output, 42);
   rewrite(prr);
   say(prr, 7)
end.
