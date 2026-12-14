program real_overflow_line(output);
{ A real overflow is reported on the line of the statement that overflows, whatever the optimization level. }
var
    x: real;
    i: integer;
begin
    i := 1;
    i := i + 1;
    x := 3.0e38 * 3.0e38;
    writeln(x)
end.
