program goto_pending_frame(output);
{ A goto out of a function that is called in an argument list gives back the frame that the outer call had reserved. }
label 9;
var
    i, r: integer;

function f(a, b, c: integer): integer;
var
    pad: array[1..50] of integer;
begin
    pad[1] := a;
    f := pad[1] + b + c
end;

function g(n: integer): integer;
begin
    if n >= 0 then
        goto 9;
    g := n
end;

begin
    i := 0;
    r := 0;
9:
    i := i + 1;
    if i < 1000000 then
        r := f(1, 2, g(i));
    writeln('done ', i, ' ', r)
end.
