program int32limits(output);
{ integer arithmetic is done in 32 bits: results up to maxint and down to -maxint are exact and the first result
  beyond them is a run-time error }
var a, b, c: integer;
begin
   a := maxint;
   b := -maxint;
   writeln(a, b);
   c := a + b;
   writeln(c);
   c := a div (-1);
   writeln(c);
   c := abs(b);
   writeln(c);
   c := 46340;
   c := sqr(c);
   writeln(c);
   c := 46340;
   c := c * 46340;
   writeln(c);
   c := maxint div 2;
   c := c * 2;
   writeln(c);
   c := maxint - 1;
   c := c + 1;
   writeln(c);
   c := 46341;
   c := sqr(c);
   writeln('not reached', c)
end.
