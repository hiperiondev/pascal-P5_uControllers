program heap_file_components(output);
{ The file components of a dynamic variable work and their file objects are given back by dispose. }
type
    rec = record
        f: text;
        n: integer
    end;
    trec = record
        g: file of integer;
        k: integer
    end;
var
    p, q: ^rec;
    t: ^trec;
    i, v, bad: integer;
begin
    bad := 0;
    for i := 1 to 3000 do
    begin
        new(p);
        new(q);
        new(t);
        rewrite(p^.f);
        writeln(p^.f, 'hello ', i);
        rewrite(q^.f);
        writeln(q^.f, 'x');
        rewrite(t^.g);
        t^.g^ := i;
        put(t^.g);
        reset(p^.f);
        readln(p^.f);
        reset(t^.g);
        v := t^.g^;
        if v <> i then
            bad := bad + 1;
        dispose(p);
        dispose(q);
        dispose(t)
    end;
    new(p);
    rewrite(p^.f);
    writeln(p^.f, 7);
    reset(p^.f);
    read(p^.f, i);
    writeln(i, ' ', bad)
end.
