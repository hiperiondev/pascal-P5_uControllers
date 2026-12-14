program read_real_overflow(output);
{ Reading a numeral that is beyond the range of the real type raises the overflow error of the real operations. }
var
    f: text;
    x: real;
begin
    rewrite(f);
    writeln(f, '1.5e3 1e-999 1e999');
    reset(f);
    read(f, x);
    writeln(x:1:1);
    read(f, x);
    writeln(x:1:1);
    read(f, x);
    writeln('not reached')
end.
